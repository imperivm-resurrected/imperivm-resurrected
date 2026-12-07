// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct SteamVotePeer {
	uint64_t id = 0;
	int number = 0;
	std::string name, observation, ballot;
	int pingMs = -1;
};

struct SteamVoteRoom {
	uint64_t lobby = 0, match = 0, owner = 0, self = 0;
	std::vector<SteamVotePeer> peers;
	std::string election;
};

// Used by the vote controller on the Steam thread. Match is the original owner's start time in milliseconds.
bool SteamVoteSetElection(uint64_t lobby, uint64_t match, const std::string &wire);
void SteamVoteSetObservation(uint64_t lobby, uint64_t match, const std::string &wire);
void SteamVoteSetBallot(uint64_t lobby, uint64_t match, const std::string &wire);
bool SteamVoteRemove(uint64_t lobby, uint64_t match, uint64_t target);

void SteamVoteGameThreadTick();
void SteamVoteNetworkStarted();
void SteamVoteTick();
