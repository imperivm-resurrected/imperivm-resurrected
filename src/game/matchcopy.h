// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>

// A copy of the match being played or watched, taken between two ticks. Loaded, it is watched as a replay and goes on tick by tick as the match
// it was taken from: a save of the game with what the saves leave out.
struct MatchCopy {
	uint32_t tick = 0;
	uint32_t buckets = 0;
	std::string game;
	// ExactState, packed.
	std::string state;
	// The variables of the mods and the history of the match, as the saves keep them next to them.
	std::string variables, history;
};

bool MatchCopyTake(MatchCopy &out);

std::string MatchCopyPack(const MatchCopy &copy);
bool MatchCopyUnpack(const std::string &data, MatchCopy &out);

// Writes the copy at `vfsPath` for the game to load it: a replay asked for at that path loads the copy instead.
bool MatchCopyStage(const std::string &vfsPath, const std::string &diskPath, const MatchCopy &copy);
// Loads what was staged at this path, if anything was: false when it is no copy. `error` as LoadReplayFile returns it.
bool MatchCopyLoad(const char *vfsPath, void *&error);
