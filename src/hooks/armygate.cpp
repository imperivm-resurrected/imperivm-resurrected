// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "hooks/armygate.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "hooks/hookcount.h"
#include "hooks/orderqueue.h"

// It changes the simulation, and every decision comes from its own state: the rooms are marked with it (movemark.h).

namespace {
template <class T> T &At(void *p, size_t offset) { return *reinterpret_cast<T *>(static_cast<char *>(p) + offset); }

// An object's handle, its player and, of a unit, the name of its command, its holder and its hero.
const size_t kObjHandle = 8, kObjPlayer = 0x70, kCommandText = 0x110, kCommandRoom = 0x124, kUnitHolder = 0x154, kUnitHero = 0x170;
// A player: its place among them, whether the computer plays it and, for each of the others, the bits of what they are to each other.
const size_t kPlayerIndex = 8, kPlayerSides = 0x24, kPlayerAi = 0x88;
// A holder's settlement, a building's settlement and the settlement's main building.
const size_t kHolderSettlement = 0xc, kBuildingSettlement = 0x148, kSettlementBuilding = 0x8c;
// A gate: how broken it is, whether it is told to be open, how open it is and whether it has seen enemies near.
const size_t kGateDamage = 0x204, kGateOpens = 0x208, kGateOpening = 0x20c, kGateEnemies = 0x210;
const int kGateBroken = 3, kGatePassable = 0x15;
// CVXPathRetry: its size, the formation it is of, its flags, its kind of goal, the gates of its way and its unit.
const size_t kRetrySize = 0x48, kRetryForm = 0xc, kRetryFlags = 0x20, kRetryKind = 0x28, kRetryGates = 0x2c, kRetryUnit = 0x3c;
const int kGoalOfForm = 2;
// Of one whose unit marches in formation, the last gate that shut before it; of the formation, that gate and who leads it.
const size_t kPathGateSeen = 0x18, kFormGate = 0x90, kFormLeader = 8;
// Its flags: looks for the way as if every gate could be passed, and gave up the goal for a place near it.
const uint32_t kThroughGates = 0x100, kNearGoal = 0x48;
const size_t kSPathSize = 0x44;
// Virtual functions, as places in the table.
const size_t kSlotDelete = 0, kSlotPathSpeed = 0x1c / 4, kSlotPathStatus = 0x20 / 4, kSlotUnblock = 0xc / 4, kSlotBlock = 0x10 / 4, kSlotPosition = 0x3c / 4,
	kSlotAddCommand = 0xbc / 4, kSlotCancelCommands = 0xc0 / 4;
const int kWholePath = 0;
const int kCommandOnObject = 2;

// The game's std::vector, with its unused first word.
struct GateOnWay {
	void *gate;
	int left;
};
struct GateList {
	int unused;
	GateOnWay *first, *last, *room;
};
struct GateTable {
	int unused;
	void **first, **last, **room;
};
static_assert(sizeof(GateList) == 16, "the game's vector");

typedef int(__fastcall *RunPathfinder_t)(void *retry, void *edx, int *goal, int range, int least, int *from, int radius, int width, void *unit, void **path, GateList *gates,
	int flies);
RunPathfinder_t g_origRun = nullptr;
typedef int(__fastcall *GateShut_t)(void *path, void *edx);
GateShut_t g_origGateShut = nullptr;

template <class R, class... Args> R Virtual(void *object, size_t slot, Args... args)
{
	return reinterpret_cast<R(__thiscall *)(void *, Args...)>((*static_cast<void ***>(object))[slot])(object, args...);
}

void *ObjectOf(uint16_t handle) { return reinterpret_cast<void **>(addr::kHandleTable)[handle]; }

bool SameSide(void *gate, void *unit) { return (At<uint32_t>(At<void *>(gate, kObjPlayer), kPlayerSides + 4 * At<int>(At<void *>(unit, kObjPlayer), kPlayerIndex)) & 1) != 0; }

const char *CommandOf(void *object) { return At<uint32_t>(object, kCommandRoom) < 16 ? &At<char>(object, kCommandText) : At<const char *>(object, kCommandText); }

// What the game's own walkers look at: one that opens by itself when they come is not shut.
bool ShutTo(void *gate, void *unit)
{
	if (!SameSide(gate, unit) || At<int>(gate, kGateDamage) == kGateBroken || At<int>(gate, kGateOpening) >= kGatePassable || At<int>(gate, kGateOpens) == 1) return false;
	return At<int>(gate, kGateEnemies) != 0 || *CommandOf(gate) == 'c';
}

bool CrossesShut(const GateList &gates, void *unit)
{
	return std::any_of(gates.first, gates.last, [unit](const GateOnWay &g) { return g.gate && ShutTo(g.gate, unit); });
}

void FreeGates(GateList &gates)
{
	if (gates.first) reinterpret_cast<void(__cdecl *)(void *)>(addr::kGameFree)(gates.first);
	gates = {};
}

bool GoesToItsHero(void *unit)
{
	const char *command = CommandOf(unit);
	return !strcmp(command, "enter") || !strcmp(command, "approach_hero") || !strcmp(command, "attach");
}

// The gates that the way around must not take, or none when no other gate of the stronghold can be passed: without one there is no way
// around, and looking for it would go over the whole map.
std::vector<void *> GatesToAvoid(const GateList &way, void *unit)
{
	const GateOnWay *shut = std::find_if(way.first, way.last, [unit](const GateOnWay &g) { return g.gate && ShutTo(g.gate, unit); });
	if (shut == way.last) return {};
	const uint16_t settlement = At<uint16_t>(shut->gate, kBuildingSettlement);
	const GateTable *all = reinterpret_cast<GateTable *(__fastcall *)(void *, void *)>(addr::kMapGates)(*reinterpret_cast<void **>(addr::kMap), nullptr);
	std::vector<void *> avoid;
	bool other = false;
	for (void **gate = all->first; gate != all->last; gate++) {
		if (!*gate) continue;
		if (ShutTo(*gate, unit)) avoid.push_back(*gate);
		else if (At<uint16_t>(*gate, kBuildingSettlement) == settlement && SameSide(*gate, unit)) other = true;
	}
	if (!other) avoid.clear();
	return avoid;
}

// CVXPathRetry::RunPathfinder: the game's way and, when a gate of theirs shuts it to a unit that goes to its hero, the one by another gate.
int __fastcall HookRunPathfinder(void *retry, void *edx, int *goal, int range, int least, int *from, int radius, int width, void *unit, void **path, GateList *gates, int flies)
{
	const int found = g_origRun(retry, edx, goal, range, least, from, radius, width, unit, path, gates, flies);
	uint32_t &flags = At<uint32_t>(retry, kRetryFlags);
	void *walker = At<void *>(retry, kRetryUnit);
	if (!found || !walker || gates->first == gates->last || (flags & (kThroughGates | kNearGoal)) || At<void *>(retry, kRetryForm) || At<int>(retry, kRetryKind) == kGoalOfForm)
		return found;
	if (!GoesToItsHero(walker) || !CrossesShut(*gates, walker) || !OrderQueueShort()) return found;
	const std::vector<void *> avoid = GatesToAvoid(*gates, walker);
	if (avoid.empty()) return found;

	void *room = reinterpret_cast<void *(__cdecl *)(size_t)>(addr::kOperatorNew)(kSPathSize);
	void *around = reinterpret_cast<void *(__thiscall *)(void *, int, int)>(addr::kSPathInit)(room, Virtual<int>(*path, kSlotPathSpeed), 1);
	GateList crossed = {};
	void *finder = *reinterpret_cast<void **>(addr::kPathfinder);
	const uint32_t before = flags;
	for (void *gate : avoid) Virtual<void>(finder, kSlotBlock, gate);
	flags |= kThroughGates | kNearGoal;
	const int other = g_origRun(retry, edx, goal, range, least, from, radius, width, unit, &around, &crossed, flies);
	flags = before;
	for (void *gate : avoid) Virtual<void>(finder, kSlotUnblock, gate);
	if (other && Virtual<int>(around, kSlotPathStatus) == kWholePath && !CrossesShut(crossed, walker)) {
		std::swap(*path, around);
		std::swap(*gates, crossed);
	}
	if (around) Virtual<void>(around, kSlotDelete, 1);
	FreeGates(crossed);
	return found;
}

// CVXPath's own look, as its unit marches in formation, at the gate that has shut: with the unit on one side and the one who leads on the
// other, the game cancels its orders and takes it from its hero. Here it goes to the hero instead.
int __fastcall HookGateShut(void *path, void *edx)
{
	void *form = At<void *>(path, kRetryForm), *unit = At<void *>(path, kRetryUnit);
	uint16_t &seen = At<uint16_t>(path, kPathGateSeen);
	const uint16_t gate = At<uint16_t>(form, kFormGate);
	void *building = ObjectOf(gate), *hero = ObjectOf(At<uint16_t>(unit, kUnitHero));
	if (seen == gate || !building || !hero || At<int>(At<void *>(unit, kObjPlayer), kPlayerAi) != 0 || !OrderQueueShort()) return g_origGateShut(path, edx);
	seen = gate;
	const auto outside = reinterpret_cast<int(__thiscall *)(void *, void *)>(addr::kBuildingLeavesOutside);
	if (outside(building, At<void *>(form, kFormLeader)) == outside(building, unit)) return 0;
	Virtual<void>(unit, kSlotCancelCommands, 1);
	void *command = reinterpret_cast<void *(__cdecl *)(void *, const char *, int, int, int)>(addr::kCreateCommandByName)(unit, "approach_hero", kCommandOnObject,
		At<uint16_t>(hero, kObjHandle), 0);
	if (!command) return 1;
	Virtual<int>(unit, kSlotAddCommand, command, 0);
	reinterpret_cast<void(__thiscall *)(void *, unsigned)>(addr::kCancelCommand)(unit, 0u);
	return 1;
}
}

bool GateParts(void *unit, void *hero)
{
	if (!unit || !hero || At<uint16_t>(unit, kUnitHolder) != 0xffff || !OrderQueueShort()) return false;
	void *target = hero;
	if (void *holder = ObjectOf(At<uint16_t>(hero, kUnitHolder))) {
		void *settlement = ObjectOf(At<uint16_t>(holder, kHolderSettlement));
		target = settlement ? ObjectOf(At<uint16_t>(settlement, kSettlementBuilding)) : nullptr;
	}
	if (!target) return false;
	int at[2];
	const int *place = Virtual<int *>(target, kSlotPosition, &at[0]);
	const int x = place[0], y = place[1];
	// As CVXBuilding does to know on which side of its gates a unit is.
	void *room = reinterpret_cast<void *(__cdecl *)(size_t)>(addr::kOperatorNew)(kRetrySize);
	void *retry = reinterpret_cast<void *(__thiscall *)(void *, void *, int)>(addr::kPathRetryInit)(room, unit, 1);
	At<uint32_t>(retry, kRetryFlags) |= kThroughGates;
	reinterpret_cast<int(__thiscall *)(void *, int, int, int, int, int, int, int)>(addr::kPathSetGoalPoint)(retry, 0, x, y, 0, 0, 0, 0);
	const bool parts = CrossesShut(At<GateList>(retry, kRetryGates), unit);
	Virtual<void>(retry, kSlotDelete, 1);
	return parts;
}

bool InstallArmyGate()
{
	void *run = reinterpret_cast<void *>(addr::kPathRunPathfinder), *shut = reinterpret_cast<void *>(addr::kPathGateShut);
	if (HookCreate(run, reinterpret_cast<void *>(&HookRunPathfinder), reinterpret_cast<void **>(&g_origRun)) != MH_OK || HookEnable(run) != MH_OK ||
		HookCreate(shut, reinterpret_cast<void *>(&HookGateShut), reinterpret_cast<void **>(&g_origGateShut)) != MH_OK || HookEnable(shut) != MH_OK) {
		LogE("game", "armies: could not hook the ways of the units; a shut gate takes the units from their hero, as in the game");
		return false;
	}
	LogI("game", "armies: a shut gate no longer takes the units from their hero");
	return true;
}
