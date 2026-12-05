// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

class MatchExclusions {
public:
	void Enter(uint64_t lobby, uint64_t match, uint64_t owner);
	void Observe(uint64_t player, const std::string &ownerList, bool verifiedBallots, uint64_t now);
	// The ballots' authors must remain visible long enough for other Steam clients to check the same decision.
	std::vector<uint64_t> TakeDue(uint64_t now);
	void CancelPending() { due_.clear(); }
	bool Blocks(uint64_t lobby, uint64_t player) const { return lobby && lobby == lobby_ && removed_.count(player); }
	uint64_t Lobby() const { return lobby_; }
	uint64_t Match() const { return match_; }
	uint64_t Owner() const { return owner_; }

private:
	uint64_t lobby_ = 0, match_ = 0, owner_ = 0;
	std::set<uint64_t> removed_;
	std::map<uint64_t, uint64_t> due_;
};
