// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/matchexclusions.h"
#include "core/buildid.h"

void MatchExclusions::Enter(uint64_t lobby, uint64_t match, uint64_t owner)
{
	if (lobby_ == lobby && match_ == match && owner_ == owner) return;
	lobby_ = lobby;
	match_ = match;
	owner_ = owner;
	removed_.clear();
	due_.clear();
}

void MatchExclusions::Observe(uint64_t player, const std::string &ownerList, bool verifiedBallots, uint64_t now)
{
	if (!lobby_ || !match_ || !owner_ || !player || player == owner_ || removed_.count(player) || !verifiedBallots) return;
	const std::string prefix = std::to_string(match_) + ";";
	if (ownerList.compare(0, prefix.size(), prefix) == 0 && IdListHas(ownerList, player)) due_.emplace(player, now + 4000);
}

std::vector<uint64_t> MatchExclusions::TakeDue(uint64_t now)
{
	std::vector<uint64_t> applied;
	for (auto it = due_.begin(); it != due_.end();) {
		if (now < it->second) {
			++it;
			continue;
		}
		removed_.insert(it->first);
		applied.push_back(it->first);
		it = due_.erase(it);
	}
	return applied;
}
