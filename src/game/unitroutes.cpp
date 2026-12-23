// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/unitroutes.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <tuple>
#include <unordered_map>

#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/campaignclasses.h"
#include "game/diplomacyrules.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/supplyroutes.h"
#include "game/worldfog.h"
#include "hooks/selectionguard.h"

namespace {
// The effective selection of CSelectionManager: a list of handles.
const ptrdiff_t kSelection = 0xf0, kListHead = 0x18, kListSize = 0x1c, kNodeHandle = 8;
// CVXMapObj and CVXUnit: position, flags, owner, sight, queue of orders (a deque of blocks of 4), path, holder it is in and hero.
const ptrdiff_t kObjPos = 0x24, kObjFlags = 0x2c, kObjOwner = 0x70, kObjSight = 0xd0, kUnitPath = 0x148, kUnitHolder = 0x154, kUnitHero = 0x170;
const ptrdiff_t kOrderBlocks = 0x8c, kOrderBlockCount = 0x90, kOrderFirst = 0x94, kOrderCount = 0x98;
const unsigned kFlagUnit = 0x400000, kFlagBuilding = 0x800000, kFlagHero = 0x1000000;
// An order's point, or the handle of its object, and its name, a std::string.
const ptrdiff_t kOrderTarget = 0x4c, kOrderName = 0x34, kOrderNameLength = 0x44, kOrderNameRoom = 0x48;
// Its description (CCmdDesc, null for the orders of a script) and in it a map of what it may be given for: its size and its head, whose first
// node has the least key, a class or null for the ground.
const ptrdiff_t kOrderDesc = 0x2c, kDescTargetsHead = 0x19c, kDescTargets = 0x1a0, kNodeKey = 0xc;
const char kTurnOrder[] = "hero_set_final_party_orientation";
// CVXPathRetry: the path it wraps, its formation, the handle of the object it goes to and what it goes to.
const ptrdiff_t kPathInner = 8, kPathForm = 0xc, kPathObject = 0x18, kPathKind = 0x28;
const int kToObject = 1, kInFormation = 2;
// CVXSPath: the point it goes to now and its points.
const ptrdiff_t kPathNext = 0xc, kPathBegin = 0x28, kPathEnd = 0x2c;
// CVXFormObj: its hero, its path and whether that one is good. Its units only have the way to their place in its next step.
const ptrdiff_t kFormHero = 8, kFormPath = 0x84, kFormPathGood = 0x88, kHeroForm = 0x2b0;
// Where it is to look at the end of its next move, and of the one it is on (which takes the former, 005f2cc0): (0, 0) when nobody said.
const ptrdiff_t kFormNextLook = 0x54, kFormLook = 0x5c;
// The point of an order to turn is the direction from here.
const int kTurnOrigin = 1024;

const int kWorldLimit = 4000000;
const unsigned kMostSelected = 8192, kMostOrders = 32;
const ptrdiff_t kMostPoints = 20000;
const size_t kMostRoutes = 24, kMostSamples = 160;
// Units not sent with the same click go together if they end this close. A route shorter than the second says nothing.
const int kSameEnd = 600, kShortest = 100;
// Units that go together have one route while there is no gap of two of these cells between them.
const int kStartCell = 1200;
// The land's height is followed this often along a route.
const int kSampleEvery = 96;

struct Spot {
	int x = 0, y = 0;
};

// The end of an order: its place in the way and where the army looks there.
struct Stop {
	size_t at = 0;
	Spot look;
};

struct Mover {
	uint16_t handle = 0;
	char *unit = nullptr, *path = nullptr;
	Spot at, end;
	int group = -1;
};

// Where an order goes: its point, or its object.
struct Aim {
	uint16_t object = 0xffff;
	int x = 0, y = 0;
	bool operator==(const Aim &o) const { return object == o.object && x == o.x && y == o.y; }
};

// The last order each unit was given with others, and the click it came from. The game gives every unit of a click its own point, as far from
// the others as the units are, so where they go does not tell that they go together.
struct Given {
	Aim own, click;
};
std::unordered_map<uint16_t, Given> g_given;
const void *g_givenMap = nullptr;
bool g_givenFailed = false;

// The units the groups were drawn for last, so the route does not jump from one unit to another.
std::vector<uint16_t> g_leaders;

char *ObjectOf(uint16_t handle) { return handle == 0xffff ? nullptr : reinterpret_cast<char **>(addr::kHandleTable)[handle]; }

double Apart(const Spot &a, const Spot &b) { return std::hypot(static_cast<double>(a.x) - b.x, static_cast<double>(a.y) - b.y); }

bool Within(const Spot &a, const Spot &b, double reach)
{
	const double dx = static_cast<double>(a.x) - b.x, dy = static_cast<double>(a.y) - b.y;
	return dx * dx + dy * dy < reach * reach;
}

bool InWorld(const Spot &s) { return s.x >= 0 && s.y >= 0 && s.x < kWorldLimit && s.y < kWorldLimit; }

// Whether it stands on the land. Inside a building, or on a ship, its position is out of the map, which would show by its top left corner.
bool OnLand(const char *unit)
{
	const Spot at = Field<Spot>(unit, kObjPos);
	return Field<uint16_t>(unit, kUnitHolder) == 0xffff && InWorld(at) && (at.x || at.y);
}

// Whose orders the local player gives, as the game's shared control says.
bool Commands(const char *object, int viewer)
{
	const char *owner = Field<const char *>(object, kObjOwner);
	if (!owner) return false;
	return Field<int>(owner, layout::kPlayerId) == viewer || (Field<unsigned>(owner, layout::kPlayerDiplomacy + viewer * 4) & diplomacy::kControl);
}

// The points of the path under its wrappers, or null.
const char *PointsOf(const char *path)
{
	for (int depth = 0; path && depth < 4; depth++) {
		const uintptr_t table = Field<uintptr_t>(path, 0);
		if (table == addr::kPathPointsVtable) {
			const ptrdiff_t n = (Field<const char *>(path, kPathEnd) - Field<const char *>(path, kPathBegin)) / 8;
			return Field<const char *>(path, kPathBegin) && n > 0 && n <= kMostPoints ? path : nullptr;
		}
		if (table != addr::kPathRetryVtable && table != addr::kPathCoopVtable) return nullptr;
		path = Field<const char *>(path, kPathInner);
	}
	return nullptr;
}

char *FormationOf(const char *path)
{
	if (!path || Field<uintptr_t>(path, 0) != addr::kPathRetryVtable || Field<int>(path, kPathKind) != kInFormation) return nullptr;
	return Field<char *>(path, kPathForm);
}

Spot EndOf(const char *points) { return Field<Spot>(Field<const char *>(points, kPathEnd), -8); }

// A unit after another one that it no longer sees would show where that one is.
bool GivesAway(const char *unit, const char *path, int viewer)
{
	if (!path || Field<uintptr_t>(path, 0) != addr::kPathRetryVtable || Field<int>(path, kPathKind) != kToObject) return false;
	const char *target = ObjectOf(Field<uint16_t>(path, kPathObject));
	if (!target || !(Field<unsigned>(target, kObjFlags) & kFlagUnit) || Commands(target, viewer)) return false;
	return Apart(Field<Spot>(unit, kObjPos), Field<Spot>(target, kObjPos)) > Field<int>(unit, kObjSight);
}

// The order `i` of the unit's queue, or null.
const char *OrderOf(const char *unit, unsigned i)
{
	const char *const *blocks = Field<const char *const *>(unit, kOrderBlocks);
	const unsigned room = Field<unsigned>(unit, kOrderBlockCount), at = Field<unsigned>(unit, kOrderFirst) + i;
	if (!blocks || !room || i >= Field<unsigned>(unit, kOrderCount)) return nullptr;
	const char *block = blocks[(at >> 2) % room];
	return block ? Field<const char *>(block, (at & 3) * 4) : nullptr;
}

bool Named(const char *order, const char *name)
{
	const size_t length = std::strlen(name);
	if (Field<unsigned>(order, kOrderNameLength) != length) return false;
	const char *own = Field<unsigned>(order, kOrderNameRoom) < 16 ? order + kOrderName : Field<const char *>(order, kOrderName);
	return own && !std::memcmp(own, name, length);
}

// The way to look at the end of a move comes in the queue as one more order, with a direction for point.
bool Turns(const char *order) { return Field<uintptr_t>(order, 0) == addr::kCmdPointVtable && Named(order, kTurnOrder); }

// Orders done where the unit is. The player gives them no point, but the game moves the one they come with as far as the unit is from the
// middle of its group and puts it inside the map (004e81f0): a place by its top left corner.
bool Stays(const char *order)
{
	for (const char *name : {"stand_position", "stand_ground", "transport_request"}) {
		if (Named(order, name)) return true;
	}
	return false;
}

bool Walks(const char *order)
{
	for (const char *name : {"move", "advance", "patrol", "retreat", "sneak", "moveinfight"}) {
		if (Named(order, name)) return true;
	}
	return false;
}

// The player gives it for a place of the land. The rest (a spell, a change of formation) come with a point that says nothing.
bool ForLand(const char *order)
{
	const char *desc = Field<const char *>(order, kOrderDesc);
	if (!desc || Walks(order)) return true;
	const char *head = Field<unsigned>(desc, kDescTargets) ? Field<const char *>(desc, kDescTargetsHead) : nullptr;
	const char *first = head ? Field<const char *>(head, 0) : nullptr;
	return first && first != head && !Field<const void *>(first, kNodeKey);
}

// The point an order goes to.
bool PointOf(const char *order, Spot &to)
{
	if (Field<uintptr_t>(order, 0) != addr::kCmdPointVtable || Named(order, kTurnOrder) || Stays(order) || !ForLand(order)) return false;
	to = Field<Spot>(order, kOrderTarget);
	return InWorld(to);
}

// Where the last order of the unit goes, if it goes anywhere.
bool LastAim(const char *unit, Aim &aim)
{
	for (unsigned i = std::min(Field<unsigned>(unit, kOrderCount), kMostOrders); i-- > 0;) {
		const char *order = OrderOf(unit, i);
		Spot to;
		if (!order) continue;
		if (PointOf(order, to)) {
			aim = Aim();
			aim.x = to.x;
			aim.y = to.y;
			return true;
		}
		if (Field<uintptr_t>(order, 0) == addr::kCmdObjectVtable) {
			aim = Aim();
			aim.object = Field<uint16_t>(order, kOrderTarget);
			return true;
		}
	}
	return false;
}

// With nothing of its own to do, a soldier goes where its hero goes.
bool FollowsHero(const char *unit)
{
	const char *now = OrderOf(unit, 0);
	return !now || Named(now, "form_move") || Named(now, "idle");
}

// From the unit, along its path, and then straight to what it was ordered to do after. The stops are the ends of the orders. Between an
// order and the next the unit has no path (`points` is null): it has arrived, or has not set out yet if the point is far. An order to turn comes
// before the move it is for. `form` is the formation whose path `points` is, or null.
void Follow(const char *unit, const char *form, const char *points, int viewer, std::vector<Spot> &way, std::vector<Stop> &stops)
{
	Spot look;
	const auto stop = [&] {
		Stop s;
		s.at = way.size() - 1;
		s.look = look;
		stops.push_back(s);
	};
	way.push_back(Field<Spot>(unit, kObjPos));
	if (points) {
		const char *begin = Field<const char *>(points, kPathBegin);
		const int count = static_cast<int>((Field<const char *>(points, kPathEnd) - begin) / 8);
		for (int i = std::max(1, Field<int>(points, kPathNext)); i < count; i++) {
			const Spot s = Field<Spot>(begin, i * 8);
			if (InWorld(s)) way.push_back(s);
		}
		if (form) look = Field<Spot>(form, kFormLook);
		stop();
	}
	const char *led = Field<unsigned>(unit, kObjFlags) & kFlagHero ? Field<const char *>(unit, kHeroForm) : nullptr;
	look = led ? Field<Spot>(led, kFormNextLook) : Spot();
	const unsigned orders = std::min(Field<unsigned>(unit, kOrderCount), kMostOrders);
	for (unsigned i = points ? 1 : 0; i < orders; i++) {
		const char *order = OrderOf(unit, i);
		if (!order) continue;
		if (Turns(order)) {
			look = Field<Spot>(order, kOrderTarget);
			look.x -= kTurnOrigin;
			look.y -= kTurnOrigin;
			continue;
		}
		const struct Spend {
			Spot &look;
			~Spend() { look = Spot(); }
		} spend = {look};
		Spot to;
		if (PointOf(order, to)) {
			if (!i && (!Walks(order) || Within(to, way.back(), kSameEnd))) continue;
		}
		else if (i && Field<uintptr_t>(order, 0) == addr::kCmdObjectVtable) {
			const char *target = ObjectOf(Field<uint16_t>(order, kOrderTarget));
			if (!target || !((Field<unsigned>(target, kObjFlags) & kFlagBuilding) || Commands(target, viewer))) continue;
			if ((Field<unsigned>(target, kObjFlags) & kFlagUnit) && !OnLand(target)) continue;
			to = Field<Spot>(target, kObjPos);
		}
		else continue;
		if (!InWorld(to) || Apart(to, way.back()) < kShortest) continue;
		way.push_back(to);
		stop();
	}
}

bool Explored(const WorldFogGrid *grid, int x, int y)
{
	if (!grid || grid->cell <= 0) return true;
	const int col = static_cast<int>(std::floor((x - grid->x0) / grid->cell)), row = static_cast<int>(std::floor((y - grid->y0) / grid->cell));
	return col >= 0 && row >= 0 && col < grid->cols && row < grid->rows && grid->explored[static_cast<size_t>(row) * grid->cols + col] != 0;
}

void AddRoute(char *map, const char *unit, const char *form, const char *points, int viewer, const WorldFogGrid *grid, std::vector<UnitRoute> &routes)
{
	std::vector<Spot> way;
	std::vector<Stop> stops;
	Follow(unit, form, points, viewer, way, stops);
	// In land not explored the path ends where a unit can stand, which would tell what is there: the point that was clicked instead.
	const char *now = OrderOf(unit, 0);
	Spot clicked;
	if (points && now && PointOf(now, clicked)) {
		Spot &end = way[stops[0].at];
		int x = 0, y = 0;
		MapProject(map, end.x, end.y, x, y);
		if (stops[0].at > 0 && !Explored(grid, x, y)) end = clicked;
	}
	double length = 0;
	for (size_t i = 1; i < way.size(); i++) length += Apart(way[i - 1], way[i]);
	if (length < kShortest) return;
	const double every = std::max<double>(kSampleEvery, length / kMostSamples);
	UnitRoute route;
	const auto add = [&](const Spot &s, const Stop *stop, bool always) {
		UnitRoutePoint p;
		int x = 0, y = 0;
		MapProject(map, s.x, s.y, x, y);
		if (!always && !Explored(grid, x, y)) return;
		p.x = static_cast<float>(x);
		p.y = static_cast<float>(y);
		p.stop = stop != nullptr;
		if (stop && (stop->look.x || stop->look.y)) {
			// As the map is seen: its depth shortened.
			const float lx = static_cast<float>(stop->look.x), ly = stop->look.y * 181 / 256.0f, length = std::hypot(lx, ly);
			p.lookX = lx / length;
			p.lookY = ly / length;
		}
		route.push_back(p);
	};
	add(way[0], nullptr, true);
	for (size_t i = 1; i < way.size(); i++) {
		const auto found = std::find_if(stops.begin(), stops.end(), [i](const Stop &s) { return s.at == i; });
		const Stop *stop = found != stops.end() ? &*found : nullptr;
		const int steps = static_cast<int>(std::ceil(Apart(way[i - 1], way[i]) / every));
		for (int k = 1; k < steps; k++) {
			const double t = static_cast<double>(k) / steps;
			Spot s;
			s.x = static_cast<int>(way[i - 1].x + (way[i].x - way[i - 1].x) * t);
			s.y = static_cast<int>(way[i - 1].y + (way[i].y - way[i - 1].y) * t);
			add(s, nullptr, false);
		}
		add(way[i], stop, stop != nullptr);
	}
	routes.push_back(std::move(route));
}

std::vector<uint16_t> Selected()
{
	std::vector<uint16_t> handles;
	const char *manager = *reinterpret_cast<const char **>(addr::kSelectionManager);
	if (!manager) return handles;
	const char *selection = manager + kSelection, *head = Field<const char *>(selection, kListHead);
	const unsigned count = std::min(Field<unsigned>(selection, kListSize), kMostSelected);
	if (!head || !count) return handles;
	handles.reserve(count);
	const char *node = Field<const char *>(head, 0);
	for (unsigned i = 0; i < count && node && node != head; i++, node = Field<const char *>(node, 0)) handles.push_back(Field<uint16_t>(node, kNodeHandle));
	return handles;
}

typedef void(__cdecl *GiveOrder_t)(const char *list, void *command, const int *point, const uint16_t *object, unsigned replace, int extra, int player);
GiveOrder_t g_origGiveOrder = nullptr;

// The list: a deque of handles, 8 to a block.
const ptrdiff_t kListBlocks = 0xc, kListBlockCount = 0x10, kListFirst = 0x14, kListCount = 0x18;

void NoteGiven(const char *list, const int *point, uint16_t object)
{
	const void *map = *reinterpret_cast<void **>(addr::kMap);
	if (map != g_givenMap) g_given.clear();
	g_givenMap = map;
	Given given;
	given.click.object = object;
	if (object == 0xffff) {
		given.click.x = point[0];
		given.click.y = point[1];
	}
	const uint16_t *const *blocks = Field<const uint16_t *const *>(list, kListBlocks);
	const unsigned room = Field<unsigned>(list, kListBlockCount), first = Field<unsigned>(list, kListFirst);
	const unsigned count = std::min(Field<unsigned>(list, kListCount), kMostSelected);
	if (!blocks || !room) return;
	for (unsigned i = 0; i < count; i++) {
		const uint16_t *block = blocks[((first + i) >> 3) % room];
		const uint16_t handle = block ? block[(first + i) & 7] : 0xffff;
		const char *unit = ObjectOf(handle);
		if (!unit || !(Field<unsigned>(unit, kObjFlags) & kFlagUnit)) continue;
		// To stay at the end of its way changes nothing of who it goes with.
		const unsigned orders = Field<unsigned>(unit, kOrderCount);
		const char *last = orders ? OrderOf(unit, orders - 1) : nullptr;
		if (last && Stays(last)) continue;
		if (LastAim(unit, given.own)) g_given[handle] = given;
	}
}

bool NoteGivenSafely(const char *list, const int *point, uint16_t object)
{
	__try {
		NoteGiven(list, point, object);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void __cdecl HookGiveOrder(const char *list, void *command, const int *point, const uint16_t *object, unsigned replace, int extra, int player)
{
	const uint16_t aimed = object ? *object : 0xffff;
	CampaignGroupOrder(list, command);
	g_origGiveOrder(list, command, point, object, replace, extra, player);
	if (g_givenFailed || !list || !point || NoteGivenSafely(list, point, aimed)) return;
	g_givenFailed = true;
	LogE("game", "routes: ERROR noting which units an order is for; they are told apart by where they end");
}

// Puts together the units sent with the same click, and the others by where they end.
void GroupByAim(std::vector<Mover> &movers)
{
	std::map<std::tuple<int, int, int>, int> clicks;
	std::vector<std::pair<Spot, int>> ends;
	int groups = 0;
	for (Mover &m : movers) {
		Aim aim;
		const auto given = g_given.find(m.handle);
		if (given != g_given.end() && LastAim(m.unit, aim) && aim == given->second.own) {
			const Aim &click = given->second.click;
			const auto added = clicks.emplace(std::make_tuple(static_cast<int>(click.object), click.x, click.y), groups);
			if (added.second) groups++;
			m.group = added.first->second;
			continue;
		}
		for (const auto &e : ends) {
			if (!Within(m.end, e.first, kSameEnd)) continue;
			m.group = e.second;
			break;
		}
		if (m.group >= 0) continue;
		m.group = groups++;
		if (ends.size() < kMostSamples) ends.emplace_back(m.end, m.group);
	}
}

// Parts each group where its units are far from one another. How many groups there are then.
int PartByStart(std::vector<Mover> &movers)
{
	typedef std::tuple<int, int, int> Cell;
	const auto cellOf = [](const Mover &m) { return Cell(m.group, m.at.x / kStartCell, m.at.y / kStartCell); };
	std::map<Cell, int> cells;
	for (const Mover &m : movers) cells.emplace(cellOf(m), -1);
	int groups = 0;
	std::vector<Cell> next;
	for (auto &c : cells) {
		if (c.second >= 0) continue;
		c.second = groups;
		next.push_back(c.first);
		while (!next.empty()) {
			const Cell at = next.back();
			next.pop_back();
			for (int dy = -2; dy <= 2; dy++) {
				for (int dx = -2; dx <= 2; dx++) {
					const auto beside = cells.find(Cell(std::get<0>(at), std::get<1>(at) + dx, std::get<2>(at) + dy));
					if (beside == cells.end() || beside->second >= 0) continue;
					beside->second = groups;
					next.push_back(beside->first);
				}
			}
		}
		groups++;
	}
	for (Mover &m : movers) m.group = cells[cellOf(m)];
	return groups;
}

// The unit in the middle of each group, or the one its route was drawn for last.
std::vector<const Mover *> LeadersOf(std::vector<Mover> &movers)
{
	struct Group {
		double x = 0, y = 0;
		int n = 0;
		const Mover *leader = nullptr;
		bool kept = false;
	};
	GroupByAim(movers);
	std::vector<Group> groups(PartByStart(movers));
	for (const Mover &m : movers) {
		Group &g = groups[m.group];
		g.x += m.at.x;
		g.y += m.at.y;
		g.n++;
	}
	for (const Mover &m : movers) {
		Group &g = groups[m.group];
		if (g.kept) continue;
		g.kept = std::find(g_leaders.begin(), g_leaders.end(), m.handle) != g_leaders.end();
		const auto off = [&g](const Mover &o) {
			const double dx = o.at.x - g.x / g.n, dy = o.at.y - g.y / g.n;
			return dx * dx + dy * dy;
		};
		if (g.kept || !g.leader || off(m) < off(*g.leader)) g.leader = &m;
	}
	std::vector<const Mover *> leaders;
	for (const Group &g : groups) leaders.push_back(g.leader);
	return leaders;
}
}

void InstallUnitRoutes(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kGiveOrder, &HookGiveOrder, &g_origGiveOrder)) LogE("game", "routes: ERROR watching the orders given; units are told apart by where they end");
}

void ReadUnitRoutes(std::vector<UnitRoute> &routes)
{
	routes.clear();
	char *map = *reinterpret_cast<char **>(addr::kMap);
	const char *game = *reinterpret_cast<const char **>(addr::kGame);
	const char *local = map && game ? layout::LocalPlayer(game) : nullptr;
	const int viewer = local ? Field<int>(local, layout::kPlayerId) : -1;
	if (viewer < 0 || viewer >= layout::kPlayerCount) return;
	std::vector<uint16_t> handles = Selected();
	if (handles.empty()) {
		g_leaders.clear();
		return;
	}
	std::vector<uint16_t> sorted = handles;
	std::sort(sorted.begin(), sorted.end());
	const std::shared_ptr<const WorldFogGrid> grid = WorldFogExplored();
	std::vector<const char *> formations;
	std::vector<Mover> movers;
	for (const uint16_t handle : handles) {
		char *unit = SelectionMapObject(handle);
		if (!unit || !(Field<unsigned>(unit, kObjFlags) & kFlagUnit) || !OnLand(unit) || !Commands(unit, viewer)) continue;
		// The hero speaks for its army.
		const uint16_t hero = Field<uint16_t>(unit, kUnitHero);
		const char *leader = hero != handle ? ObjectOf(hero) : nullptr;
		if (leader && std::binary_search(sorted.begin(), sorted.end(), hero)) continue;
		char *path = Field<char *>(unit, kUnitPath);
		const char *form = FormationOf(path);
		if (!path && leader && FollowsHero(unit)) form = Field<const char *>(leader, kHeroForm);
		if (form) {
			if (std::find(formations.begin(), formations.end(), form) != formations.end()) continue;
			formations.push_back(form);
			// Its path is no longer good once its last step is given.
			const char *first = Field<const char *>(form, kFormHero), *way = Field<const char *>(form, kFormPath);
			const char *points = Field<int>(form, kFormPathGood) ? PointsOf(way) : nullptr;
			if (first && OnLand(first) && routes.size() < kMostRoutes && !GivesAway(first, way, viewer)) AddRoute(map, first, form, points, viewer, grid.get(), routes);
			continue;
		}
		const char *points = PointsOf(path);
		if ((path && !points) || GivesAway(unit, path, viewer)) continue;
		Mover m;
		m.handle = handle;
		m.unit = unit;
		m.path = path;
		m.at = Field<Spot>(unit, kObjPos);
		if (points) m.end = EndOf(points);
		else {
			std::vector<Spot> way;
			std::vector<Stop> stops;
			Follow(unit, nullptr, nullptr, viewer, way, stops);
			if (stops.empty()) continue;
			m.end = way[stops[0].at];
		}
		if (InWorld(m.end)) movers.push_back(m);
	}
	const std::vector<const Mover *> leaders = LeadersOf(movers);
	g_leaders.clear();
	for (const Mover *m : leaders) {
		g_leaders.push_back(m->handle);
		if (routes.size() < kMostRoutes) AddRoute(map, m->unit, nullptr, PointsOf(m->path), viewer, grid.get(), routes);
	}
}
