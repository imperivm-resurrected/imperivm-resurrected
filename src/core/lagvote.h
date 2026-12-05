// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lagvote {
constexpr std::size_t kMaxTicks = 16;
constexpr uint64_t kVotingMs = 20000;
struct Observation {
	uint64_t from = 0, target = 0;
	uint32_t firstRecent = 0;
	std::vector<uint32_t> ticks;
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

// The host must have observed the stall, and a different player must have seen the same target on the same turns.
uint64_t Candidate(const std::vector<uint64_t> &roster, uint64_t host, const std::vector<Observation> &reports);
bool ValidRoster(const std::vector<uint64_t> &roster);
struct Ballots {
	std::map<uint64_t, bool> cast;
	void Record(const Election &vote, uint64_t voter, const Action &action);
	int Yes() const;
	Phase Result(const Election &vote, bool stillEligible, uint64_t elapsedMs) const;
};
}
