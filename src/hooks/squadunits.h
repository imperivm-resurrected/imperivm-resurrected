// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

// A squad (TVXSquad) keeps the handles of its units in a std::deque<ushort>: blocks of 8, in a ring of block pointers. Its worth for the AI is
// the sum of theirs.
inline constexpr unsigned kSquadEval = 0x1c, kSquadBlocks = 0x44, kSquadBlockCount = 0x48, kSquadFirst = 0x4c, kSquadCount = 0x50;
inline constexpr unsigned kSquadBlockUnits = 8;

// Calls fn(handle) for each unit until it says false.
template <class Fn>
void ForEachSquadUnit(const char *squad, Fn fn)
{
	const uint16_t *const *blocks = *reinterpret_cast<const uint16_t *const *const *>(squad + kSquadBlocks);
	const unsigned size = *reinterpret_cast<const unsigned *>(squad + kSquadBlockCount);
	const unsigned first = *reinterpret_cast<const unsigned *>(squad + kSquadFirst), count = *reinterpret_cast<const unsigned *>(squad + kSquadCount);
	if (!blocks || !size) return;
	for (unsigned i = first; i != first + count; i++) {
		unsigned block = i / kSquadBlockUnits;
		if (block >= size) block -= size;
		if (!fn(blocks[block][i % kSquadBlockUnits])) return;
	}
}

// The units of a squad that are gone (their handle leads to nothing) and the ones still there.
struct SquadRoll {
	std::vector<uint16_t> missing, present;
};

// False, and nothing written, when they are all there: every squad is asked on each step of the game.
inline bool SquadMissingUnits(const char *squad, const char *const *handles, SquadRoll &roll)
{
	bool missing = false;
	ForEachSquadUnit(squad, [&](uint16_t handle) { return !(missing = !handles[handle]); });
	if (!missing) return false;
	roll = SquadRoll();
	ForEachSquadUnit(squad, [&](uint16_t handle) {
		(handles[handle] ? roll.present : roll.missing).push_back(handle);
		return true;
	});
	return true;
}
