// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>

struct SteamVoteRoom;
struct MatchVoteView {
	uint64_t lobby = 0, match = 0, candidate = 0, election = 0;
	std::string name;
	int yes = 0, needed = 0;
	bool canPropose = false, canVote = false;
};

MatchVoteView MatchVoteCurrent();
bool MatchVoteVisible();
bool MatchVotePropose(uint64_t lobby, uint64_t match, uint64_t candidate);
bool MatchVoteCast(uint64_t lobby, uint64_t match, uint64_t election, bool yes);
// Called only on the Steam worker, including when a match ends.
void MatchVoteTick(const SteamVoteRoom &room);
void MatchVoteTick(const SteamVoteRoom &room, uint64_t now);
// Steam thread only. A lobby owner's message is never sufficient to authorise a removal.
bool MatchVoteApproved(uint64_t lobby, uint64_t match, uint64_t player);
