// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/pathsearch.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <vector>

#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "core/tilesearch.h"
#include "core/waymap.h"
#include "core/workers.h"
#include "game/gamehook.h"
#include "hooks/orderqueue.h"

// CVXTilePathfinder::BuildTilePath 0041ba00 cleans every tile any of the last sixteen searches met (CSectorTable::ResetNodes), searches and
// walks back from the tile it is given through each one's parent, reading only where each is. So the search is made here and it is given
// tiles of ours, and the game's table stays empty, with nothing to clean.
//
// With an army the search itself is what costs: a thousand units ordered together make a thousand. So the ways are WayMap's, which the units
// of an order share; they are others, and the rooms are marked with them (hooks/movemark.h). The replay of a match of an
// earlier version searches as the game did (TileSearch): the first of those and some of the later ones are made the game's way too, and
// were a path another, the game's is taken and all the next ones are its own.
namespace {
const unsigned kFirstChecks = 300, kCheckEvery = 256;
const DWORD kReportMs = 30000;

template <class T> T &At(void *p, size_t offset) { return *reinterpret_cast<T *>(static_cast<char *>(p) + offset); }

// A tile as the game's search leaves it.
struct Node {
	int x, y;
	uint32_t h, g;
	Node *parent;
};

// The map's closed tiles, a bit each (+0x60), how big it is (+0x68, +0x6c, in units; a tile is 16) and how many dwords a row takes (+0x70).
const size_t kMapClosed = 0x60, kMapWidth = 0x68, kMapHeight = 0x6c, kMapClosedRow = 0x70;
const size_t kFinderSide = 0xc;
// The game keeps what is left of a way in 16 bits with sign (CVXSPath::GetRemainingLength 0040b890), 2047 tiles of 16: with a longer one
// less than nothing is left, and its units look for a way again and again within a tick. The game's own search gave up long before; so a
// longer way is given up to here, as one that does not arrive, and the unit looks for the rest from there.
const int kLongestWay = 1700;

struct Goals {
	int left, top, right, bottom, cornerX, cornerY;
	struct Cell {
		int x, y, rest[6];
	} cells[1];
};
const int kGoalColumn = 0x84;

struct Ending {
	int result = 2;
	int x = 0, y = 0;
};

typedef void(__fastcall *ResetNodes_t)(void *table);
typedef Node *(__fastcall *Search_t)(void *self, void *edx, int x, int y, int *found);
ResetNodes_t g_origReset = nullptr;
Search_t g_origSearch = nullptr;
typedef int(__fastcall *Find_t)(void *self, void *edx, unsigned *start, int near1, int near2, int unit, int path, int smooth);
typedef void(__fastcall *Gate_t)(void *gate);
typedef void(__cdecl *Rebuild_t)(unsigned *rect);
Find_t g_origFind = nullptr;
Gate_t g_origGateBack = nullptr, g_origGateOpen = nullptr;
Rebuild_t g_origRebuild = nullptr;

TileSearch g_search;
WayMap g_ways;
// The map they are of.
const void *g_waysMap = nullptr;
// What is known of a map is made at once by several threads. Never ended: the game does not unload the DLL before it ends.
const int kHelpers = 7;
Workers &g_wayWorkers = *new Workers(kHelpers);
// All that changes its closed tiles within a tick is hooked; else they are compared for each search.
bool g_waysTold = false;
// The tile of the start of the way being looked for, when the game has opened it only for that.
bool g_startClosed = false;
int g_startX = 0, g_startY = 0;
std::vector<WayMap::Tile> g_goals, g_way;
std::vector<Node> g_path;
bool g_on = false;
// The game's table has tiles of a search of its own.
bool g_tableUsed = false;
unsigned g_searches = 0, g_theirs = 0;
// Of the shared ways: those cut for being too long, and those whose last point, as the game has made them, is not where they end.
unsigned g_cut = 0, g_astray = 0;
// The last one found goes to its goal.
bool g_arrives = false;
// A way the game has made (CVXSPath): its points.
const size_t kPathPoints = 0x28, kPathPointsEnd = 0x2c;
// In all: the searches, and the whole of the ways (the straight one tried first, the search, its smoothing).
double g_ms = 0, g_findMs = 0;

double Ms()
{
	static const double perMs = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f.QuadPart / 1000.0;
	}();
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart / perMs;
}

void __fastcall HookReset(void *table)
{
	if (!g_tableUsed && g_on) return;
	g_origReset(table);
	g_tableUsed = false;
}

int GoalAt(const Goals &goals, int x, int y, Ending &ending)
{
	if (x < goals.left || x > goals.right || y < goals.top || y > goals.bottom) return 0;
	const Goals::Cell &c = goals.cells[(x - goals.cornerX) * kGoalColumn + (y - goals.cornerY)];
	if (c.x < 0) return 0;
	ending = {0, c.x, c.y};
	return 1;
}

WayMap::Closed ClosedOf(char *map)
{
	WayMap::Closed closed;
	closed.bits = At<uint32_t *>(map, kMapClosed);
	closed.row = At<int>(map, kMapClosedRow);
	closed.width = std::min(At<int>(map, kMapWidth) >> 4, closed.row * 32);
	closed.height = At<int>(map, kMapHeight) >> 4;
	return closed;
}

void WaysOf(const void *map)
{
	if (map == g_waysMap) return;
	g_ways.Forget();
	g_waysMap = map;
	g_ways.Changed();
}

// The way in g_way, as the units of an order share them. False when the start is out of the map.
bool SearchShared(int x, int y, Ending &ending, bool &found)
{
	char *map = *reinterpret_cast<char **>(addr::kMap);
	uint32_t *bits = At<uint32_t *>(map, kMapClosed);
	const WayMap::Closed closed = ClosedOf(map);
	if (x < 0 || y < 0 || x >= closed.width || y >= closed.height) return false;
	WaysOf(map);
	if (!g_waysTold) g_ways.Changed();
	const Goals &goals = *reinterpret_cast<const Goals *>(addr::kPathGoals);
	g_way.assign(1, {x, y});
	found = GoalAt(goals, x, y, ending) != 0;
	if (found) return true;
	if (!*reinterpret_cast<const int *>(addr::kPathGoalCount)) {
		ending.result = 1;
		return true;
	}
	g_goals.clear();
	const int *const *list = reinterpret_cast<const int *const *>(addr::kPathGoalList);
	for (int i = 0, n = *reinterpret_cast<const int *>(addr::kPathGoalListCount); i < n; i++) {
		const WayMap::Tile t = {list[i][0] >> 4, list[i][1] >> 4};
		Ending there;
		if (list[i][0] >= 0 && GoalAt(goals, t.x, t.y, there)) g_goals.push_back(t);
	}
	const int *goal = reinterpret_cast<const int *>(addr::kPathGoalPoint);
	// The game opens the tile a unit stands on for its search; closed as it was, the map is the same one for all of them.
	uint32_t &there = bits[static_cast<size_t>(y) * closed.row + (x >> 5)];
	const uint32_t bit = g_startClosed && x == g_startX && y == g_startY ? 1u << (x & 31) : 0;
	there |= bit;
	WaySearch::End end;
	Ending passed;
	const bool left = g_ways.Run({x, y}, {goal[0] >> 4, goal[1] >> 4}, g_goals, closed, [&](int tx, int ty) { return GoalAt(goals, tx, ty, passed); }, end);
	there &= ~bit;
	// Shut in, it stays where it is.
	if (!left) return true;
	g_way = g_ways.Path();
	// The point of the goal is told by the tile the way ends at: the units go on from there to it in a straight line.
	const bool cut = WayMap::Cut(g_way, kLongestWay);
	g_cut += cut;
	found = !cut && GoalAt(goals, g_way.front().x, g_way.front().y, ending) != 0;
	g_arrives = found;
	return true;
}

// As the game did. False when it would leave the map.
bool SearchAsGame(int x, int y, Ending &ending, bool &found)
{
	char *map = *reinterpret_cast<char **>(addr::kMap);
	void *finder = *reinterpret_cast<void **>(addr::kPathfinderNow);
	const uint32_t *closed = At<const uint32_t *>(map, kMapClosed);
	const int row = At<int>(map, kMapClosedRow);
	const Goals &goals = *reinterpret_cast<const Goals *>(addr::kPathGoals);
	const bool any = *reinterpret_cast<const int *>(addr::kPathGoalCount) != 0;
	const int *goal = reinterpret_cast<const int *>(addr::kPathGoalPoint);
	const auto end = g_search.Run({x, y}, {goal[0] >> 4, goal[1] >> 4}, At<int>(finder, kFinderSide),
		[closed, row](int tx, int ty) { return (closed[ty * row + (tx >> 5)] >> (tx & 31) & 1) != 0; },
		[&](int tx, int ty) {
			if (GoalAt(goals, tx, ty, ending)) return 1;
			if (any) return 0;
			ending.result = 1;
			return -1;
		});
	if (end == TileSearch::End::kOutside) return false;
	found = end == TileSearch::End::kFound;
	return true;
}

void Report()
{
	static DWORD since = 0;
	static unsigned searches = 0;
	static WayMap::Made made;
	static double ms = 0, findMs = 0;
	const DWORD now = GetTickCount();
	if (!since) since = now;
	if (now - since < kReportMs) return;
	const WayMap::Made total = g_ways.Total();
	LogD("game", "paths: %u searched in %.0f s, %.1f ms of them and %.1f ms the whole ways; the map gone through %u times, %u ways between its parts and %u stretches of them; in all %u too long, %u that end astray and %u made the game's way",
		g_searches - searches, (now - since) / 1000.0, g_ms - ms, g_findMs - findMs, total.states - made.states, total.trunks - made.trunks, total.stretches - made.stretches, g_cut, g_astray, g_theirs);
	since = now;
	searches = g_searches;
	made = total;
	ms = g_ms;
	findMs = g_findMs;
}

// The way found, as the game's search leaves it; what follows reads only where each tile is and its parent.
template <class Tile> Node *Hand(const std::vector<Tile> &path)
{
	g_path.resize(path.size());
	for (size_t i = 0; i < path.size(); i++) g_path[i] = {path[i].x, path[i].y, 0, 0, i + 1 < path.size() ? &g_path[i + 1] : nullptr};
	return g_path.data();
}

bool SamePath(const Node *theirs)
{
	const std::vector<TileSearch::Tile> &path = g_search.Path();
	size_t i = 0;
	for (; theirs && i < path.size(); theirs = theirs->parent, i++)
		if (theirs->x != path[i].x || theirs->y != path[i].y) return false;
	return !theirs && i == path.size();
}

Node *__fastcall HookSearch(void *self, void *edx, int x, int y, int *found)
{
	int *result = reinterpret_cast<int *>(addr::kPathResult), *point = reinterpret_cast<int *>(addr::kPathFoundPoint);
	Ending ending;
	bool got = false;
	const double start = Ms();
	const bool fast = OrderQueueShort() && SearchShared(x, y, ending, got);
	const bool ours = fast || (g_on && !g_tableUsed && SearchAsGame(x, y, ending, got));
	const unsigned n = g_searches++;
	g_ms += Ms() - start;
	Report();
	const bool check = ours && !fast && (n < kFirstChecks || n % kCheckEvery == 0);
	if (!ours || check) {
		g_theirs++;
		g_tableUsed = true;
		Node *theirs = g_origSearch(self, edx, x, y, found);
		if (check && (got != (*found != 0) || ending.result != *result || (got && (ending.x != point[0] || ending.y != point[1])) || !SamePath(theirs))) {
			g_on = false;
			LogE("game", "paths: search %u from %d,%d is not the game's; the game's own from now on", n, x, y);
		}
		return theirs;
	}
	*result = ending.result;
	if (got) {
		point[0] = ending.x;
		point[1] = ending.y;
	}
	*found = got ? 1 : 0;
	return fast ? Hand(g_way) : Hand(g_search.Path());
}

int __fastcall HookFind(void *self, void *edx, unsigned *start, int near1, int near2, int unit, int path, int smooth)
{
	const char *map = *reinterpret_cast<char *const *>(addr::kMap);
	g_startX = static_cast<int>(start[0] >> 4);
	g_startY = static_cast<int>(start[1] >> 4);
	const uint32_t *bits = *reinterpret_cast<const uint32_t *const *>(map + kMapClosed);
	g_startClosed = (bits[static_cast<size_t>(g_startY) * *reinterpret_cast<const int *>(map + kMapClosedRow) + (g_startX >> 5)] >> (g_startX & 31) & 1) != 0;
	g_arrives = false;
	const double at = Ms();
	const int r = g_origFind(self, edx, start, near1, near2, unit, path, smooth);
	g_findMs += Ms() - at;
	g_startClosed = false;
	const int *first = *reinterpret_cast<int *const *>(path + kPathPoints), *last = *reinterpret_cast<int *const *>(path + kPathPointsEnd);
	if (g_arrives && last - first >= 2 && (std::abs((last[-2] >> 4) - g_way.front().x) > 1 || std::abs((last[-1] >> 4) - g_way.front().y) > 1) && !g_astray++) {
		LogE("game", "paths: one from %d,%d ends at %d,%d and not at the tile %d,%d it was found to", g_startX, g_startY, last[-2] >> 4, last[-1] >> 4, g_way.front().x, g_way.front().y);
	}
	return r;
}

// What changes the closed tiles within a tick: a gate, opened for good or while a way through it is looked for, and a part of the map made
// again.
void __fastcall HookGateBack(void *gate)
{
	g_origGateBack(gate);
	g_ways.Changed();
}

void __fastcall HookGateOpen(void *gate)
{
	g_origGateOpen(gate);
	g_ways.Changed();
}

void __cdecl HookRebuild(unsigned *rect)
{
	g_origRebuild(rect);
	g_ways.Changed();
}
}

void PathTick()
{
	g_ways.Changed();
	char *map = *reinterpret_cast<char **>(addr::kMap);
	if (!map || map == g_waysMap || !OrderQueueShort() || !At<uint32_t *>(map, kMapClosed)) return;
	const double at = Ms();
	WaysOf(map);
	g_ways.Prepare(ClosedOf(map));
	LogD("game", "paths: the map gone through before the first one, in %.1f ms", Ms() - at);
}

double PathSearchMs() { return g_ms; }

double PathWholeMs() { return g_findMs; }

unsigned PathSearches() { return g_searches; }

void InstallPathSearch(bool knownExe)
{
	if (!knownExe) return;
	g_ways.SetShare([](int parts, const std::function<void(int)> &part) { g_wayWorkers.Run(parts, [&](int i) { part(i); }); });
	if (!HookFunction(addr::kPathResetNodes, &HookReset, &g_origReset) || !HookFunction(addr::kPathSearch, &HookSearch, &g_origSearch)) {
		LogE("game", "paths: could not hook the game's search; it stays as it is");
		return;
	}
	g_on = true;
	g_waysTold = HookFunction(addr::kPathFind, &HookFind, &g_origFind) && HookFunction(addr::kGateTilesBack, &HookGateBack, &g_origGateBack) &&
		HookFunction(addr::kGateTilesOpen, &HookGateOpen, &g_origGateOpen) && HookFunction(addr::kRebuildPassability, &HookRebuild, &g_origRebuild);
	if (!g_waysTold) LogE("game", "paths: could not hook what changes the closed tiles; the map is compared for each search");
	LogI("game", "paths: searched by the mod");
}
