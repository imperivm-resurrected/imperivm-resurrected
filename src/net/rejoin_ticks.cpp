// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include "MinHook.h"
#include "hooks/hookcount.h"
#include "core/config.h"
#include "core/log.h"
#include "core/perfstats.h"
#include "net/leagueclient.h"
#include "net/netdrop.h"
#include "net/nettune.h"
#include "game/cheats.h"
#include "net/steamnet.h"
#include "net/transportstart.h"
#include "net/turntiming.h"
#include "addr/engine.h"
#include "addr/net.h"
#include "addr/world.h"

#include "net/rejoin_internal.h"
#include "core/uiport.h"

using namespace rejoin_impl;

namespace rejoin_impl {
namespace {
// Only the first turns, while the mask still has the others in it: the coordinated ones do not go by these times.
void NoteTurnArrivals(char *t)
{
	const char *gate = *reinterpret_cast<char *const *>(t + 0x50);
	if (!gate) return;
	const uint8_t peers = *reinterpret_cast<const uint8_t *>(gate + 0x108);
	const int tick = *reinterpret_cast<const int *>(t + 0x54);
	const uint32_t start = *reinterpret_cast<const uint32_t *>(t + 0x60);
	const uint32_t now = GetTickCount();
	for (int i = 0; tick > 0 && i < 8; ++i) {
		char *record = Record(t, i, tick);
		if (!(peers & (1u << i)) || !*reinterpret_cast<char *const *>(record + 0x14)) continue;
		uint32_t &arrival = *reinterpret_cast<uint32_t *>(record + 0x1c);
		arrival = NetTurnArrival(start, now, arrival);
	}
}

void *__fastcall AdvanceTickInner(void *tp)
{
	char *t = static_cast<char *>(tp);
	if (g_session.freezeTick >= 0 && *reinterpret_cast<int *>(t + 0x54) == g_session.freezeTick) {
		if (!g_session.frozen) LogD("rejoin", "game stopped at tick %d", g_session.freezeTick);
		g_session.frozen = true;
		*reinterpret_cast<int *>(t + 0x20) = 0;
		return nullptr;
	}
	if (*reinterpret_cast<int *>(t + 0x54) == 0) return transportstart::AdvanceFirst(tp, g_orig.advance);
	NoteTurnArrivals(t);
	return g_orig.advance(tp);
}
}
}

namespace rejoin_impl {
void *__fastcall HookAdvanceTick(void *tp)
{
	if (!TurnBeforeAdvance(static_cast<char *>(tp))) {
		*reinterpret_cast<int *>(static_cast<char *>(tp) + 0x20) = 0;
		return nullptr;
	}
	void *r = AdvanceTickInner(tp);
	TurnAfterAdvance(static_cast<char *>(tp));
	NetTuneAfterAdvance(tp);
	LeagueSyncAfterAdvance(tp);
	return r;
}

}

namespace rejoin_impl {
void WriteDesyncFiles(unsigned tick)
{
	if (WriteMoves(static_cast<int>(tick) - kMovesTicksWritten)) {
		LogI("match", "object moves of the last %d ticks in %s (send the problem report of every player)", kMovesTicksWritten, kMovesFile);
	}
	if (GetConfig().rejoinTrace) WriteAiHistory();
}

void __stdcall HookDesync(unsigned tick, unsigned hash, unsigned compared)
{
	perf::NoteEvent(perf::kEventDesync);
	// Before the game's own report: it shows a box that holds the game thread until the player closes it.
	DesyncReport(tick, hash, compared);
	LeagueMatchDesync();
	WriteDesyncFiles(tick);
	g_orig.desync(tick, hash, compared);
}

void __fastcall HookMsgExecute(void *cmd)
{
	const char *s = static_cast<const char *>(cmd) + 0xc;
	const unsigned size = *reinterpret_cast<const unsigned *>(s + 0x14);
	const unsigned cap = *reinterpret_cast<const unsigned *>(s + 0x18);
	const char *text = cap < 0x10 ? s + 4 : *reinterpret_cast<const char *const *>(s + 4);
	if (text && size > 4 && size < 32 && memcmp(text, kMagicPrefix, 4) == 0) {
		const int slot = atoi(std::string(text + 4, size - 4).c_str());
		// Every computer runs this on the same tick, whatever its role in the return, and so does a spectator of the broadcast: the AI that
		// played for them goes here.
		NetDropAiRelease(slot);
		if (reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)()) return;
		char *t = Transport();
		if (!t) return;
		if (g_session.role == kNoRole && g_session.ignoreFreezeUntil && static_cast<int>(GetTickCount() - g_session.ignoreFreezeUntil) < 0) {
			g_session.ignoreFreezeUntil = 0;
			LogW("rejoin", "stop order for slot %d from an already cancelled return; not stopping", slot);
			return;
		}
		g_session.freezeTick = *reinterpret_cast<int *>(t + 0x54);
		g_session.frozen = false;
		RaiseQuitTimeouts();
		if (g_session.role == kNoRole) {
			g_session.role = kOther;
			g_session.host = RoomOwner();
			g_session.slot = slot;
			// Longer than the host's whole wait after the stop (30 s to stop, 60 s to save, 120 s for the player to be ready): giving up
			// first would ignore the host's go, and this game alone would leave the returning player out of its turns.
			g_session.deadline = GetTickCount() + 300000;
			UiToast("A player is rejoining the game: it pauses for a few seconds while they join.");
		}
		LogD("rejoin", "stop order received (slot %d); stopping at tick %d", slot, g_session.freezeTick);
		return;
	}
	if (text && size == 5 && memcmp(text, kAgainPrefix, 4) == 0) {
		NetDropAiAgain(text[4] - '0');
		return;
	}
	if (text && size > 7 && CheatsHandleCommand(cmd, text, size)) return;
	if (text && LeagueVoteCommand(cmd, text, size)) return;
	if (text && NetDropGoneCommand(cmd, text, size)) return;
	g_orig.msgExec(cmd);
}

void __fastcall HookSetPosition(void *self, void *edx, uint32_t *pt, int a, int b)
{
	if (self && *reinterpret_cast<uint16_t *>(static_cast<char *>(self) + 8) < kFirstLocalHandle) NoteLocalTimerTouch("moved a shared object", _ReturnAddress());
	const uint32_t before = PositionsHash();
	g_orig.setPosition(self, edx, pt, a, b);
	if (!KeepLocalOutOfPositionsHash(self, before)) MovePush('M', self, before, _ReturnAddress());
}

void __fastcall HookRemoveFromMap(void *self)
{
	if (self && *reinterpret_cast<uint16_t *>(static_cast<char *>(self) + 8) < kFirstLocalHandle) NoteLocalTimerTouch("took a shared object off the map", _ReturnAddress());
	const uint32_t before = PositionsHash();
	g_orig.removeFromMap(self);
	if (!KeepLocalOutOfPositionsHash(self, before)) MovePush('R', self, before, _ReturnAddress());
}

}

namespace rejoin_impl {
namespace {
unsigned g_tileLineSteps = 0;
unsigned g_tileLineCuts = 0;
thread_local unsigned g_smoothDepth = 0;
thread_local unsigned g_smoothCalls = 0;
const unsigned kSmoothBudget = 400000;
const DWORD kSmoothAbort = 0xE0494D31;
}
}

namespace rejoin_impl {
void __cdecl HookSmoothPath(int path, void *out, int flag)
{
	if (++g_smoothDepth == 1) g_smoothCalls = 0;
	__try {
		g_orig.smoothPath(path, out, flag);
	}
	__except (GetExceptionCode() == kSmoothAbort ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
		static int cuts = 0;
		if (cuts++ < 5) LogW("game", "paths: smoothing of a path stopped after %u tile lines (the game would have hung)", kSmoothBudget);
	}
	g_smoothDepth--;
}

void __cdecl HookTraceTileLine(int x1, int y1, int x2, int y2, void *visitor)
{
	if (g_smoothDepth && ++g_smoothCalls > kSmoothBudget) RaiseException(kSmoothAbort, EXCEPTION_NONCONTINUABLE, 0, nullptr);
	g_tileLineSteps = 0;
	g_orig.traceTileLine(x1, y1, x2, y2, visitor);
}

int __fastcall HookTileLineVisit(void *self, void *edx, int x, int y)
{
	if (++g_tileLineSteps > 20000) {
		if (g_tileLineSteps == 20001 && g_tileLineCuts++ < 5) LogD("game", "paths: tile line of more than 20000 steps cut (the game would have hung)");
		*reinterpret_cast<int *>(static_cast<char *>(self) + 8) = y;
		*reinterpret_cast<int *>(static_cast<char *>(self) + 4) = x;
		*reinterpret_cast<int *>(self) = 0;
		return 0;
	}
	return g_orig.tileLineVisit(self, edx, x, y);
}

bool HookAt(uintptr_t addr, void *detour, void **orig)
{
	return HookCreate(reinterpret_cast<void *>(addr), detour, orig) == MH_OK && HookEnable(reinterpret_cast<void *>(addr)) == MH_OK;
}
}
