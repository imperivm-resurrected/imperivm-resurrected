// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "core/lagvote.h"

int main()
{
	using namespace lagvote;
	const uint64_t match = 8888;
	const std::vector<uint64_t> roster{11, 22, 33, 44};
	Observation mine{11, 22, 92000, PingState::Repeated}, peer{33, 22, 3, PingState::Repeated};
	Observation decoded;
	CHECK(ReadObservation(Encode(match, mine), match, 11, decoded));
	CHECK_EQ(decoded.sample, 92000ull);
	CHECK(!ReadObservation("I 8888 22 100 99 100", match, 11, decoded));
	CHECK(!ReadObservation("E 8888 22 100 99 100", match, 11, decoded));
	CHECK(!ReadObservation(Encode(match, mine), match + 1, 11, decoded));
	CHECK(!ReadObservation(Encode(match, mine), match, 22, decoded));
	CHECK(!ReadObservation("G 8888 0 2 22", match, 11, decoded));
	CHECK(!ReadObservation("G 8888 1 2 0", match, 11, decoded));
	CHECK(!ReadObservation("G 8888 1 3 22", match, 11, decoded));
	CHECK(!ReadObservation("G 8888 1 4 0", match, 11, decoded));
	CHECK_EQ(Candidate(roster, 11, {mine, peer}), 22ull);
	CHECK_EQ(Candidate(roster, 11, {mine, mine}), 0ull);
	CHECK_EQ(Candidate(roster, 11, {peer, {44, 22, 75, PingState::Repeated}}), 0ull);
	CHECK_EQ(Candidate(roster, 11, {mine, {33, 22, 62, PingState::High}}), 0ull);
	CHECK_EQ(Candidate(roster, 11, {mine, peer, {44, 33, 25, PingState::High}}), 0ull);
	CHECK_EQ(Candidate(roster, 11, {mine, peer, {44, 0, 25, PingState::Ambiguous}}), 0ull);
	CHECK_EQ(Candidate(roster, 11, {mine, peer, {44, 0, 25, PingState::Clear}}), 22ull);
	CHECK_EQ(Candidate(roster, 11, {mine, peer, {22, 0, 25, PingState::Ambiguous}}), 22ull);
	CHECK_EQ(Candidate({22, 33, 44}, 11, {mine, peer}), 0ull);
	CHECK_EQ(Candidate({11, 22}, 11, {mine, peer}), 0ull);
	CHECK_EQ(Candidate(roster, 11, {{11, 11, 50, PingState::Repeated}, {33, 11, 45, PingState::Repeated}}), 0ull);

	Election vote{match, 123, 22, roster}, parsed;
	CHECK(ReadElection(Encode(vote), match, parsed));
	CHECK(parsed.roster == roster);
	CHECK(!ReadElection("O 8888 123 22 11 22 22", match, parsed));
	CHECK(!ReadElection("O 8888 123 22 33 22 11", match, parsed));
	CHECK(!ReadElection("O 8888 123 99 11 22 33", match, parsed));
	CHECK(!ReadElection("X 8888 123 22 11 22 33", match, parsed));
	const Action yes{Act::Yes, match, 123, 22}, no{Act::No, match, 123, 22};
	Action a;
	CHECK(ReadAction(Encode(yes), match, a));
	CHECK(!ReadAction("Y 8888 123 22 0", match, a));
	CHECK(!ReadAction("Y 8888 -123 22", match, a));
	CHECK(!ReadAction("P 8888 0 22", match, a));
	Ballots b;
	b.Record(vote, 33, yes);
	b.Record(vote, 33, no);
	b.Record(vote, 11, {Act::Yes, match - 1, 123, 22});
	b.Record(vote, 11, {Act::Yes, match, 124, 22});
	b.Record(vote, 11, {Act::Yes, match, 123, 44});
	b.Record(vote, 55, yes);
	CHECK_EQ(b.Yes(), 1);
	// The player voted on has no say, for nor against.
	b.Record(vote, 22, yes);
	CHECK_EQ(b.Yes(), 1);
	CHECK_EQ(Needed({1, 2, 3}), 2);
	CHECK_EQ(Needed(roster), 2);
	CHECK_EQ(Needed({1, 2, 3, 4, 5}), 3);
	CHECK_EQ(Needed({1, 2, 3, 4, 5, 6, 7, 8}), 4);
	CHECK(b.Result(vote, true, 1000) == Phase::Open);
	CHECK(b.Result(vote, true, kVotingMs) == Phase::NoMajority);
	b.Record(vote, 44, yes);
	CHECK(b.Result(vote, true, 5000) == Phase::Passed);
	CHECK(b.Result(vote, false, 5000) == Phase::Cancelled);
	Ballots against;
	against.Record(vote, 11, no);
	CHECK(against.Result(vote, true, 1000) == Phase::Open);
	against.Record(vote, 33, no);
	CHECK(against.Result(vote, true, 1000) == Phase::NoMajority);
	return test::Summary("lagvote");
}
