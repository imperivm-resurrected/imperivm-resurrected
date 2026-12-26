// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/matchtick.h"

#include <cstddef>
#include <cstdint>

#include "addr/net.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/pathsearch.h"
#include "hooks/gamestate.h"

namespace {
const size_t kTimerTick = 0x20;
const size_t kCmdPump = 0x1054, kReplayPlayed = 0x44e4, kBucketsBegin = 0x44f0, kBucketsEnd = 0x44f4;
const size_t kBucketSize = 0xf8, kBucketTick = 0xf0;
const uint32_t kNoOrders = 0xffffffff;

template <class T> T &At(void *p, size_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }

uint8_t *Replay()
{
	return reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)() ? *reinterpret_cast<uint8_t **>(addr::kGame) : nullptr;
}

bool OrdersAt(uint8_t *game, uint32_t tick)
{
	uint8_t *begin = At<uint8_t *>(game, kBucketsBegin);
	const uint32_t played = At<uint32_t>(game, kReplayPlayed);
	const uint32_t count = begin ? static_cast<uint32_t>((At<uint8_t *>(game, kBucketsEnd) - begin) / kBucketSize) : 0;
	return played < count && At<uint32_t>(begin, played * kBucketSize + kBucketTick) == tick;
}

void PlayOrders(uint8_t *game, uint32_t tick)
{
	const uint32_t &played = At<uint32_t>(game, kReplayPlayed);
	while (OrdersAt(game, tick)) {
		const uint32_t before = played;
		reinterpret_cast<void(__fastcall *)(void *)>(addr::kPlaybackRecordedTick)(game + kCmdPump);
		if (played == before) break;
	}
}

int People()
{
	char *settings = *reinterpret_cast<char **>(addr::kGameSettings);
	int people = 0;
	for (int i = 0; settings && i < 8; i++) {
		char *player = settings + 0x9c + i * 0xc0;
		if (At<int>(player, 0x14) == 1 && At<int>(player, 0x10) == 0) people++;
	}
	return people;
}

typedef int(__cdecl *ScriptFn_t)(uint8_t **stack);
ScriptFn_t g_origIsMultiplayer = nullptr;

// The scripts of a mod may play otherwise with several people. The game answers with the players connected now: none in the replay of the
// match, which went its own way.
int __cdecl HookIsMultiplayer(uint8_t **stack)
{
	const int r = g_origIsMultiplayer(stack);
	if ((Replay() || GameIsMultiplayer()) && People() > 1) (*stack)[-1] = 1;
	return r;
}
}

void RunMatchTick(RunTicksFn run, void *timer)
{
	const uint32_t &tick = At<uint32_t>(timer, kTimerTick);
	PathTick();
	uint8_t *game = Replay();
	if (!game) {
		run(timer, nullptr, tick + 1);
		return;
	}
	uint32_t &played = At<uint32_t>(game, kReplayPlayed);
	// Those left of a copy taken between the tick and its orders.
	PlayOrders(game, tick);
	const uint32_t next = played;
	played = kNoOrders;
	run(timer, nullptr, tick + 1);
	played = next;
	PlayOrders(game, tick);
}

void RunMatchTicks(RunTicksFn run, void *timer, unsigned target)
{
	const uint32_t &tick = At<uint32_t>(timer, kTimerTick);
	while (tick < target) {
		const uint32_t before = tick;
		RunMatchTick(run, timer);
		if (tick == before) break;
	}
}

void InstallMatchTick(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kScriptFnIsMultiplayer, &HookIsMultiplayer, &g_origIsMultiplayer)) {
		LogE("game", "replays: the scripts take them for a match of one person");
	}
}
