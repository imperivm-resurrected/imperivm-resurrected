// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/orderstats.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "addr/script.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/pathsearch.h"

namespace {
// The orders followed, what counts as having left, and when it is looked at, in ms of the game.
const size_t kManyUnits = 50;
const int kLeftPx = 32;
const unsigned kMoments[] = {100, 250, 500, 1000, 2000, 4000, 8000, 16000, 30000};
// From this moment on, what the units are doing is logged too.
const unsigned kStatesFrom = 1000;

template <class T> T &At(void *p, size_t offset) { return *reinterpret_cast<T *>(static_cast<char *>(p) + offset); }

// The command's player, the head of the list of handles of its selection, and an object's place.
const size_t kCmdPlayer = 4, kPlayerSelectionHead = 0x264 + 0x18, kNodeHandle = 8, kObjX = 0x24, kObjY = 0x28;
// CVXPathCoop: how long its unit has waited for the way to clear, by stages.
const size_t kCoopWait = 0x10;
// A unit: its clock, what moves it (3 while it walks), its route, the holder it is in and the name of its command.
const size_t kObjClock = 0x18, kUnitState = 0x130, kUnitPath = 0x148, kUnitHolder = 0x154, kCommandText = 0x110, kCommandSize = 0x120, kCommandRoom = 0x124;
const int kWalking = 3, kCommandScript = 0x4ba74bd;
// What the interpreter reads as the script having failed.
const int kScriptFails = 2;

struct Unit {
	uint16_t handle;
	void *object;
	int x, y;
};

struct Order {
	std::vector<Unit> units;
	size_t next = 0;
	unsigned began = 0, searches = 0;
	DWORD real = 0;
	double took = 0;
	unsigned steps = 0, waits[3] = {}, rounds = 0;
	std::string text;
	// Units that went into a building, and moves asked for and given up.
	unsigned entered = 0, moves = 0, failed = 0;
};
Order g_order;
unsigned g_now = 0;

typedef void(__fastcall *Execute_t)(void *command);
typedef int(__fastcall *Advance_t)(void *path, void *edx, int *where, unsigned *time);
typedef void(__fastcall *Evade_t)(void *query);
Execute_t g_origExecute = nullptr;
Advance_t g_origAdvance = nullptr;
Evade_t g_origEvade = nullptr;
typedef int(__fastcall *Enter_t)(void *unit, void *edx, int holder, int force);
typedef int(__cdecl *Goto_t)(char **stack);
typedef void *(__fastcall *FindThread_t)(void *self, void *edx, int id);
Enter_t g_origEnter = nullptr;
Goto_t g_origGoto = nullptr;

void *ObjectOf(uint16_t handle) { return reinterpret_cast<void **>(addr::kHandleTable)[handle]; }

void Finish()
{
	if (g_order.units.empty()) return;
	LogD("game", "order: %u units, given in %.1f ms, %u paths searched; gone%s; %u steps, %u waits of 50, %u of 75, %u of 100, %u ways round",
		static_cast<unsigned>(g_order.units.size()), g_order.took, PathSearches() - g_order.searches, g_order.text.c_str(), g_order.steps, g_order.waits[0],
		g_order.waits[1], g_order.waits[2], g_order.rounds);
	g_order = Order();
}

// What the units of the order are doing now.
void LogStates(unsigned at)
{
	unsigned inside = 0, walking = 0, routed = 0, idle = 0, noScript = 0, asleep = 0, late = 0;
	std::map<std::string, unsigned> in, out;
	for (const Unit &u : g_order.units) {
		if (ObjectOf(u.handle) != u.object) continue;
		const bool held = At<uint16_t>(u.object, kUnitHolder) != 0xffff;
		if (held) inside++;
		else if (!At<void *>(u.object, kUnitPath)) idle++;
		else if (At<int>(u.object, kUnitState) == kWalking) walking++;
		else routed++;
		const size_t size = At<unsigned>(u.object, kCommandSize);
		const char *name = At<unsigned>(u.object, kCommandRoom) < 16 ? &At<char>(u.object, kCommandText) : At<const char *>(u.object, kCommandText);
		(held ? in : out)[size && size < 64 && name ? std::string(name, size) : std::string("-")]++;
		void *script = reinterpret_cast<FindThread_t>(addr::kFindThread)(u.object, nullptr, kCommandScript);
		if (!script) {
			noScript++;
			continue;
		}
		const unsigned due = At<unsigned>(script, 4), now = *At<unsigned *>(u.object, kObjClock);
		if (due == 0xffffffff) asleep++;
		else if (due > now + 2500) late++;
	}
	std::string names;
	for (const auto *list : {&in, &out}) {
		names += list == &in ? "; inside:" : "; outside:";
		for (const auto &n : *list) names += " " + n.first + " " + std::to_string(n.second);
	}
	LogD("game", "order: at %u ms %u inside, %u walking, %u with a route and still, %u without one%s; %u without a script, %u with it stopped, %u with it far off; "
		"%u went in; %u moves, %u given up", at, inside, walking, routed, idle, names.c_str(), noScript,
		asleep, late, g_order.entered, g_order.moves, g_order.failed);
}

void __fastcall HookExecute(void *command)
{
	std::vector<Unit> units;
	char *player = At<char *>(command, kCmdPlayer);
	if (player) {
		void **head = At<void **>(player, kPlayerSelectionHead);
		for (void **n = static_cast<void **>(*head); n != head; n = static_cast<void **>(*n)) {
			const uint16_t handle = At<uint16_t>(n, kNodeHandle);
			void *object = ObjectOf(handle);
			if (object) units.push_back({handle, object, At<int>(object, kObjX), At<int>(object, kObjY)});
		}
	}
	const unsigned searches = PathSearches();
	LARGE_INTEGER hz, from, to;
	QueryPerformanceFrequency(&hz);
	QueryPerformanceCounter(&from);
	g_origExecute(command);
	QueryPerformanceCounter(&to);
	if (units.size() < kManyUnits) return;
	Finish();
	g_order.units.swap(units);
	g_order.began = g_now;
	g_order.real = GetTickCount();
	g_order.searches = searches;
	g_order.took = (to.QuadPart - from.QuadPart) * 1000.0 / hz.QuadPart;
	LogStates(0);
}

int __fastcall HookAdvance(void *path, void *edx, int *where, unsigned *time)
{
	const int went = g_origAdvance(path, edx, where, time);
	if (!went || g_order.units.empty()) return went;
	g_order.steps++;
	switch (At<int>(path, kCoopWait)) {
	case 50: g_order.waits[0]++; break;
	case 75: g_order.waits[1]++; break;
	case 100: g_order.waits[2]++; break;
	default: break;
	}
	return went;
}

int __fastcall HookEnter(void *unit, void *edx, int holder, int force)
{
	if (!g_order.units.empty()) g_order.entered++;
	return g_origEnter(unit, edx, holder, force);
}

int __cdecl HookGoto(char **stack)
{
	const int result = g_origGoto(stack);
	if (!g_order.units.empty()) {
		g_order.moves++;
		if (result == kScriptFails) g_order.failed++;
	}
	return result;
}

void __fastcall HookEvade(void *query)
{
	if (!g_order.units.empty()) g_order.rounds++;
	g_origEvade(query);
}
}

void OrderStatsAt(unsigned gameMs)
{
	g_now = gameMs;
	if (g_order.units.empty()) return;
	if (gameMs < g_order.began) {
		g_order = Order();
		return;
	}
	if (gameMs - g_order.began < kMoments[g_order.next]) return;
	unsigned left = 0, there = 0;
	for (const Unit &u : g_order.units) {
		if (ObjectOf(u.handle) != u.object) continue;
		there++;
		const int dx = At<int>(u.object, kObjX) - u.x, dy = At<int>(u.object, kObjY) - u.y;
		if (dx * dx + dy * dy >= kLeftPx * kLeftPx) left++;
	}
	char text[64];
	sprintf_s(text, " %u%% at %u ms (%u real)", there ? left * 100 / there : 0, gameMs - g_order.began, GetTickCount() - g_order.real);
	if (g_order.next) g_order.text += ",";
	g_order.text += text;
	if (kMoments[g_order.next] >= kStatesFrom) LogStates(gameMs - g_order.began);
	if (++g_order.next == _countof(kMoments)) Finish();
}

void InstallOrderStats(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kDefaultOrderExecute, &HookExecute, &g_origExecute) || !HookFunction(addr::kPathCoopAdvance, &HookAdvance, &g_origAdvance) ||
		!HookFunction(addr::kPathCoopEvade, &HookEvade, &g_origEvade) ||
		!HookFunction(addr::kUnitEnterHolder, &HookEnter, &g_origEnter) || !HookFunction(addr::kScriptUnitGoto, &HookGoto, &g_origGoto))
		LogW("game", "order: the game's orders could not be followed");
}
