// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lagvote {
constexpr int kHighPingMs = 250;
// A witness needs two distinct one-second readings over 250 ms within 30 s, including a currently high reading less than 8 s old.
constexpr uint64_t kPingPollMs = 1000, kPingWindowMs = 30000, kPingFreshMs = 8000;
constexpr uint64_t kVotingMs = 20000;
// How long a computer that hears of a passed vote waits for the ballots that prove it: Steam brings each player's on its own.
constexpr uint64_t kResultMs = 8000;
enum class PingState : unsigned { Clear, High, Repeated, Ambiguous };
struct Observation {
	uint64_t from = 0, target = 0, sample = 0;
	PingState state = PingState::Clear;
};

enum class Phase : char { Open = 'O', Passed = 'Y', NoMajority = 'N', Cancelled = 'C' };
struct Election {
	uint64_t match = 0, id = 0, target = 0;
	std::vector<uint64_t> roster;
	Phase phase = Phase::Open;
};

enum class Act : char { Propose = 'P', Yes = 'Y', No = 'N' };
struct Action {
	Act kind = Act::Propose;
	uint64_t match = 0, id = 0, target = 0;
};

std::string Encode(uint64_t match, const Observation &report);
bool ReadObservation(const std::string &wire, uint64_t match, uint64_t from, Observation &out);
std::string Encode(const Election &vote);
bool ReadElection(const std::string &wire, uint64_t match, Election &out);
std::string Encode(const Action &action);
bool ReadAction(const std::string &wire, uint64_t match, Action &out);

// The host and another observer must currently see repeated high Steam RTT to the same player.
uint64_t Candidate(const std::vector<uint64_t> &roster, uint64_t host, const std::vector<Observation> &reports);
bool ValidRoster(const std::vector<uint64_t> &roster);
// The yes votes a removal takes: more than half of the others. The player voted on does not count, nor does their ballot.
int Needed(const std::vector<uint64_t> &roster);
struct Ballots {
	std::map<uint64_t, bool> cast;
	void Record(const Election &vote, uint64_t voter, const Action &action);
	int Yes() const;
	Phase Result(const Election &vote, bool stillEligible, uint64_t elapsedMs) const;
};
}
