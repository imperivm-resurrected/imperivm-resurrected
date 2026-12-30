// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/pathholes.h"

#include <windows.h>

#include <cstdint>

#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "core/regiongrid.h"
#include "game/gamehook.h"

// The ways of the game go from one area of the map to the next (CVXSmartPathfinder::FindPath 004138d0), and the areas are found once, as the
// map is made. Ground that was shut then and opened later is in none: the game took the number that says so for an area, and read, and wrote,
// far out of its list of them. That closed the game, on every computer of the match and again each time it was loaded. A way that starts
// or ends on such ground is looked for over the tiles, as the game does with those near.
namespace {
template <class T> T &At(void *p, size_t offset) { return *reinterpret_cast<T *>(static_cast<char *>(p) + offset); }

const size_t kFinderGraph = 8;
// The finder of ways over the tiles is the first of the graph; +0x18 of it is how it straightens them, 0 for the units.
const size_t kGraphTiles = 0, kTilesStraight = 0x18;
const size_t kGraphBlocks = 0x3c, kGraphBlocksRow = 0x4c, kGraphMixed = 0x64, kGraphMixedEnd = 0x68, kGraphAreas = 0x74, kGraphAreasEnd = 0x78;
const int kMixedSize = 32, kAreaSize = 0x2c;
// The map's closed tiles, a bit each, and how many dwords a row takes.
const size_t kMapClosed = 0x60, kMapClosedRow = 0x70;

typedef int(__fastcall *RegionAt_t)(void *graph, void *edx, int x, int y);
typedef int(__fastcall *Find_t)(void *self, void *edx, unsigned *start, int near1, int near2, int unit, int path, int smooth);
typedef int(__cdecl *Step_t)(unsigned *point, int dx, int dy);
typedef void(__fastcall *Recast_t)(void *sampler);
RegionAt_t g_origRegion = nullptr;
Find_t g_origFind = nullptr;
unsigned g_holes = 0;

RegionGrid GridOf(void *graph)
{
	RegionGrid grid;
	grid.blocks = At<const uint32_t *>(graph, kGraphBlocks);
	grid.row = At<int>(graph, kGraphBlocksRow);
	grid.mixed = At<const uint16_t(*)[16]>(graph, kGraphMixed);
	grid.mixedCount = grid.mixed ? (At<int>(graph, kGraphMixedEnd) - At<int>(graph, kGraphMixed)) / kMixedSize : 0;
	grid.regions = At<int>(graph, kGraphAreas) ? (At<int>(graph, kGraphAreasEnd) - At<int>(graph, kGraphAreas)) / kAreaSize : 0;
	return grid;
}

int __fastcall HookRegion(void *graph, void *edx, int x, int y)
{
	return GridOf(graph).At(x, y) == RegionGrid::kNone ? RegionGrid::kNone : g_origRegion(graph, edx, x, y);
}

bool Shut(unsigned x, unsigned y)
{
	char *map = *reinterpret_cast<char **>(addr::kMap);
	const uint32_t *bits = At<const uint32_t *>(map, kMapClosed);
	return (bits[(y >> 4) * At<int>(map, kMapClosedRow) + (x >> 9)] >> (x >> 4 & 31) & 1) != 0;
}

// Where the game starts to look from: with the unit on a shut tile, an open one by it. False when there is none, and it does not look.
bool StartOf(const unsigned *start, unsigned *from)
{
	static const int kSteps[][2] = {{0, 16}, {0, -16}, {16, 0}, {-16, 0}, {0, 32}, {0, -32}, {32, 0}, {-32, 0}, {16, 16}, {-16, -16}, {16, -16}, {-16, 16}};
	from[0] = start[0];
	from[1] = start[1];
	if (!Shut(from[0], from[1])) return true;
	for (const auto &step : kSteps)
		if (reinterpret_cast<Step_t>(addr::kTryStepPoint)(from, step[0], step[1])) return true;
	return false;
}

// Whether the way starts or ends where the map has no area; it is said where.
bool HoleIn(void *graph, const unsigned *start, int *where)
{
	unsigned from[2];
	if (!StartOf(start, from)) return false;
	const RegionGrid grid = GridOf(graph);
	const auto hole = [&](int x, int y) {
		if (grid.At(x, y) != RegionGrid::kNone) return false;
		where[0] = x;
		where[1] = y;
		return true;
	};
	if (hole(static_cast<int>(from[0]), static_cast<int>(from[1]))) return true;
	reinterpret_cast<Recast_t>(addr::kPathGoalsRecast)(reinterpret_cast<void *>(addr::kPathGoals));
	const int *first = *reinterpret_cast<const int *const *>(addr::kPathGoalPoints), *last = *reinterpret_cast<const int *const *>(addr::kPathGoalPointsEnd);
	if (first && first != last) {
		for (const int *p = first; p != last; p += 2)
			if (hole(p[0], p[1])) return true;
		return false;
	}
	// With no goal to stand on, the game goes towards the nearest point to them, and looks at its area only when it is open.
	const int *closest = reinterpret_cast<const int *>(addr::kPathGoalNearest);
	char *map = *reinterpret_cast<char **>(addr::kMap);
	if ((closest[0] >> 4) < 2 || (closest[1] >> 4) < 2 || closest[0] > At<int>(map, 0xbc) || closest[1] > At<int>(map, 0xc0)) return false;
	return !Shut(static_cast<unsigned>(closest[0]), static_cast<unsigned>(closest[1])) && hole(closest[0], closest[1]);
}

int __fastcall HookFind(void *self, void *edx, unsigned *start, int near1, int near2, int unit, int path, int smooth)
{
	void *graph = At<void *>(self, kFinderGraph);
	int where[2] = {};
	if (smooth || !HoleIn(graph, start, where)) return g_origFind(self, edx, start, near1, near2, unit, path, smooth);
	if (!g_holes++) LogI("game", "paths: %d,%d is in no area of the map; looked for over the tiles instead of closing the game", where[0], where[1]);
	void *tiles = At<void *>(graph, kGraphTiles);
	At<int>(tiles, kTilesStraight) = 0;
	const Find_t find = At<Find_t *>(tiles, 0)[2];
	return find(tiles, nullptr, start, near1, near2, unit, path, 0);
}
}

void InstallPathHoles(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kPathRegionAt, &HookRegion, &g_origRegion) || !HookFunction(addr::kPathFindSmart, &HookFind, &g_origFind)) {
		LogE("game", "paths: the ground without an area could not be hooked");
	}
}
