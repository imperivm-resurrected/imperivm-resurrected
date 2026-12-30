// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <future>
#include <string>
#include <vector>

#include "game/matchcopy.h"

// Copies of the match (game/matchcopy.h) kept in memory as it goes on. Another thread compresses them.
class MatchShelf {
public:
	// If a stop of the game to take a copy would be noticed: kUnseen while nothing is shown, kNow to take one even if it is not time for it.
	enum When { kSeen, kUnseen, kNow };
	// A copy each `every` ms of the match, `most` of them; each `everySlow` where taking one could be noticed.
	MatchShelf(uint32_t every, uint32_t everySlow, size_t most) : every_(every), everySlow_(everySlow), most_(most) {}
	// Copies the match as it is now if it is time for it.
	bool Tick(uint32_t tick, When when = kSeen);
	// The newest copy at or before the tick, compressed. False when there is none; with `ready` false it is still being compressed.
	bool Newest(uint32_t tick, uint32_t &at, uint32_t &buckets, bool &ready) const;
	std::string Packed(uint32_t at) const;
	// A copy that comes from another computer.
	void Add(uint32_t tick, uint32_t buckets, std::string packed);
	// The orders played in the first copy that has more than `buckets` of them; 0 without one.
	uint32_t Boundary(uint32_t buckets) const;
	void Clear();

private:
	struct Copy {
		uint32_t tick, buckets;
		std::shared_future<std::string> packed;
	};
	const uint32_t every_, everySlow_;
	const size_t most_;
	std::vector<Copy> copies_;
	uint32_t failedAt_ = 0, lastMs_ = 0;
};

bool MatchShelfOpen(const std::string &packed, MatchCopy &copy);
