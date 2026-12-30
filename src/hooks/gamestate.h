// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <optional>
#include <string>

bool GameIsMultiplayer();

// The rules of the match a replay is of, which its simulation must repeat. Without freeAttach the setting of the match itself decides.
struct ReplayRules {
	std::optional<bool> freeAttach;
	// hooks/movestart.h's MoveStartKeepsRepeated.
	bool keepsRepeated = false;
	// hooks/orderqueue.h's OrderQueueShort.
	bool shortQueue = false;
};
// Those of the replay being played; none of its own when there is no replay.
ReplayRules GameReplayRules();
// Those of the replay the mod is about to ask for at this path, instead of what is written next to it.
void GameStageReplayRules(const std::string &vfsPath, const ReplayRules &rules);
// How many replays have been loaded, to tell when one that was asked for is.
unsigned GameReplayLoads();
void *GameLoadReplayWithRules(const char *vfsPath, void *(__cdecl *load)(const char *));
