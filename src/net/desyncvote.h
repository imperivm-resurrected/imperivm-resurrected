// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>

#include "net/turnqueue.h"

namespace turns {
// Whose copy of the match everybody loads when the players' games are no longer the same.
inline constexpr unsigned kMaxRepairs = 3;
inline constexpr uint32_t kRepairEveryMs = 60000;

struct DesyncBallot {
	// Who played when it was noticed, and of whom the state of that turn is known, whether or not they are still in.
	unsigned players = 0, voted = 0;
	// For each of them, the lowest seat with the same state.
	std::array<unsigned, kSeats> same{};
	unsigned owner = kSeats;
	// Nobody may be given a match that most of its players did not have.
	bool league = false;
	// The repairs so far, and the game's clock now and at the last one.
	unsigned repairs = 0;
	uint32_t clock = 0, repairedAt = 0;
};

inline unsigned SeatCount(unsigned mask)
{
	unsigned n = 0;
	for (; mask; mask &= mask - 1) ++n;
	return n;
}

inline unsigned LowestSeat(unsigned mask)
{
	unsigned seat = 0;
	while (seat < kSeats && !(mask & (1u << seat))) ++seat;
	return seat;
}

struct DesyncOutcome {
	// 0: the match closes, and why.
	unsigned group = 0;
	const char *why = "";
};

inline DesyncOutcome DesyncCount(const DesyncBallot &b)
{
	if (b.repairs >= kMaxRepairs) return {0, "too many repairs in this match"};
	if (b.repairs && b.clock < b.repairedAt + uint64_t{kRepairEveryMs}) return {0, "the last repair was too recent"};
	std::array<unsigned, kSeats> groups{};
	for (unsigned i = 0; i < kSeats; ++i) {
		if ((b.voted & (1u << i)) && b.same[i] < kSeats) groups[b.same[i]] |= 1u << i;
	}
	const unsigned owner = b.owner < kSeats ? 1u << b.owner : 0;
	unsigned best = 0;
	for (const unsigned g : groups) {
		const unsigned n = SeatCount(g), most = SeatCount(best);
		if (n > most || (n && n == most && (g & owner))) best = g;
	}
	if (!best) return {0, "nobody said how their game was"};
	if (b.league && SeatCount(best) * 2 <= SeatCount(b.players)) return {0, "no copy that most of the players have"};
	return {best, ""};
}

// Who gives their copy, of those who have the one chosen, are still in and have not failed; kSeats when nobody is left.
inline unsigned DesyncDonor(unsigned group, unsigned here, unsigned failed, unsigned owner)
{
	const unsigned able = group & here & ~failed;
	return owner < kSeats && (able & (1u << owner)) ? owner : LowestSeat(able);
}
}
