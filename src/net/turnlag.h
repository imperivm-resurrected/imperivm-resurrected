// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <vector>

#include "net/turnqueue.h"

namespace turns {
// How far behind the match each player's computer runs, from when its word of having run each turn gets here: with the coordinated turns
// nobody waits for a slow one, so nothing else shows it.
class LagBoard {
public:
	void Start(unsigned tick, unsigned local);
	// The next turn each player has to run, as far as this computer knows, of those in the mask.
	void Note(const std::array<unsigned, kSeats> &next, unsigned mask, uint64_t now);
	// The most in the last seconds, in ms; -1 before the player's first turn.
	int Behind(unsigned seat, uint64_t now) const;

	static constexpr uint64_t kPeakMs = 3000;
	// This computer stood still for longer than this: what came meanwhile arrives at once, and that time is nobody else's lag.
	static constexpr uint64_t kSteadyMs = 60;

private:
	static constexpr unsigned kKept = 2 * kWindow;
	struct Turn {
		uint64_t at = 0;
		// This computer was the first, on time: how long the others' word took after it tells their way here.
		bool mine = false;
	};
	struct Peak {
		uint64_t at;
		unsigned ms;
	};
	struct Player {
		unsigned next = 0;
		// What the word of each turn always takes, the ping among it: the least seen in the match.
		unsigned way = 0;
		bool measured = false, seen = false;
		std::deque<Peak> peaks;
	};
	unsigned Since(unsigned tick, uint64_t clock) const;
	static void Raise(Player &p, unsigned ms, uint64_t clock);

	std::array<Turn, kKept> turns_{};
	unsigned head_ = 0, local_ = 0;
	// The time this computer stood still, taken out of every other.
	uint64_t last_ = 0, still_ = 0;
	std::array<Player, kSeats> players_{};
};
}

namespace rejoin_impl {
struct TurnLag {
	// The player's Steam id, or 0 for this computer.
	uint64_t peer = 0;
	int ms = -1;
};
// Of everybody in the match while the coordinated turns run it, from any thread.
std::vector<TurnLag> TurnLags();
}
