// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "hooks/orderqueue.h"

#include <windows.h>

#include <cstring>

#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "hooks/codepatch.h"
#include "hooks/gamestate.h"
#include "hooks/hookcount.h"
#include "hooks/movestart.h"

// Everything here is decided by the simulation's own state (its clock, the handles, how many are inside), the same in every computer.
// It changes the simulation, so the rooms are marked with it (movemark.h).

namespace {
template <class T> T &At(void *p, size_t offset) { return *reinterpret_cast<T *>(static_cast<char *>(p) + offset); }

// CVXGame: when the last order of the queue starts, which the saves keep, and the simulation's clock.
const size_t kGameLastOrder = 0x250, kGameClock = 0x1258;
// A command's object, an object's handle and clock, and the holder a unit is in.
const size_t kCommandObject = 0x24, kObjHandle = 8, kObjClock = 0x18, kUnitHolder = 0x154;
// A holder's settlement and units; of the settlement, when the last one left and how often one may.
const size_t kHolderSettlement = 0xc, kHolderUnits = 0x14, kSettlementLastLeft = 0x9c, kSettlementEvery = 0xa0;

typedef uint32_t(__fastcall *ExitHolder_t)(void *unit, void *edx, int *to);
ExitHolder_t g_origExit = nullptr;

void *ObjectOf(uint16_t handle) { return reinterpret_cast<void **>(addr::kHandleTable)[handle]; }

// In place of what each kind of command does to find its script's delay.
uint32_t __cdecl CommandWait(void *command)
{
	void *game = *reinterpret_cast<void **>(addr::kGame);
	uint32_t &last = At<uint32_t>(game, kGameLastOrder);
	const uint32_t now = At<uint32_t>(game, kGameClock);
	if (OrderQueueShort()) return OrderWait(last, now, At<uint16_t>(At<void *>(command, kCommandObject), kObjHandle));
	last = last + kOrderStep > now ? last + kOrderStep : now;
	return last - now;
}

// CVXUnit::ExitHolder: 0 when the unit has left the building, or the ms until it may try again.
uint32_t __fastcall HookExitHolder(void *unit, void *edx, int *to)
{
	void *holder = ObjectOf(At<uint16_t>(unit, kUnitHolder));
	void *settlement = holder ? ObjectOf(At<uint16_t>(holder, kHolderSettlement)) : nullptr;
	if (!settlement || At<uint32_t>(holder, kHolderUnits) <= kDoorCalm || !OrderQueueShort()) return g_origExit(unit, edx, to);
	uint32_t &every = At<uint32_t>(settlement, kSettlementEvery);
	const uint32_t usual = every, now = *At<uint32_t *>(unit, kObjClock), inside = At<uint32_t>(holder, kHolderUnits), pace = DoorEvery(usual, inside);
	const uint32_t opens = At<uint32_t>(settlement, kSettlementLastLeft) + pace;
	if (now < opens) return DoorRetry(opens - now, pace, inside, At<uint16_t>(unit, kObjHandle));
	every = 0;
	const uint32_t wait = g_origExit(unit, edx, to);
	every = usual;
	return wait;
}

// The six kinds of command find the delay with the same code: with ecx the command, it leaves it in eax and edx and esi are free.
const uintptr_t kWaits[] = {addr::kCommandVoidWait, addr::kCommandPointWait, addr::kCommandObjectWait, addr::kCommandItemObjectWait,
	addr::kCommandItemPointWait, addr::kCommandListPointWait};
const uint8_t kWaitCode[] = {0xa1, 0xf4, 0x6f, 0x99, 0x00, 0x8b, 0x90, 0x50, 0x02, 0x00, 0x00, 0x8b, 0xb0, 0x58, 0x12, 0x00, 0x00, 0x83, 0xc2, 0x08,
	0x3b, 0xd6, 0x77, 0x02, 0x8b, 0xd6, 0x89, 0x90, 0x50, 0x02, 0x00, 0x00, 0x8b, 0x15, 0xf4, 0x6f, 0x99, 0x00, 0x8b, 0x82, 0x50, 0x02, 0x00, 0x00,
	0x2b, 0x82, 0x58, 0x12, 0x00, 0x00};

void WaitPatch(uint8_t (&out)[sizeof(kWaitCode)], uintptr_t site)
{
	memset(out, 0x90, sizeof(out));
	out[0] = 0x51; // push ecx, kept
	out[1] = 0x51; // push ecx, the argument
	CallBytes(out + 2, site + 2, reinterpret_cast<uintptr_t>(&CommandWait));
	out[7] = 0x59; // pop ecx, the argument
	out[8] = 0x59; // pop ecx
	out[9] = 0xeb; // jmp to the end
	out[10] = static_cast<uint8_t>(sizeof(out) - 11);
}
}

bool OrderQueueShort()
{
	if (!MoveStartActive()) return false;
	if (reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)()) return GameReplayRules().shortQueue;
	return true;
}

bool InstallOrderQueue()
{
	void *exit = reinterpret_cast<void *>(addr::kUnitExitHolder);
	if (HookCreate(exit, reinterpret_cast<void *>(&HookExitHolder), reinterpret_cast<void **>(&g_origExit)) != MH_OK || HookEnable(exit) != MH_OK) {
		LogE("game", "orders: could not hook the way out of the buildings; the orders keep the game's queue");
		return false;
	}
	for (const uintptr_t site : kWaits) {
		uint8_t patch[sizeof(kWaitCode)];
		WaitPatch(patch, site);
		// The code put in so far does as the game's while this is not active.
		if (!PatchCode(site, kWaitCode, patch, sizeof(patch))) {
			LogE("game", "orders: the code at %08x is not the expected one; the orders keep the game's queue", static_cast<unsigned>(site));
			return false;
		}
	}
	LogI("game", "orders: the units start together and leave a full building faster");
	return true;
}
