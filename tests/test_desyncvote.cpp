// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "net/desyncvote.h"

#include <string>

namespace {
using namespace turns;

// One letter for each seat: who has the same one has the same game, and '-' said nothing.
DesyncBallot Votes(const std::string &games, unsigned owner = 0, bool league = false)
{
	DesyncBallot b;
	b.owner = owner;
	b.league = league;
	for (unsigned i = 0; i < games.size(); ++i) {
		b.players |= 1u << i;
		if (games[i] == '-') continue;
		b.voted |= 1u << i;
		b.same[i] = static_cast<unsigned>(games.find(games[i]));
	}
	return b;
}

unsigned Group(const DesyncBallot &b)
{
	return DesyncCount(b).group;
}

void MostPlayersWin()
{
	CHECK_EQ(Group(Votes("aaba")), 11u);
	CHECK_EQ(Group(Votes("baaa")), 14u);
	CHECK_EQ(Group(Votes("abbcccad")), 0x38u);
	CHECK_EQ(Group(Votes("aaaa")), 15u);
	// Whoever says nothing does not stop the others.
	CHECK_EQ(Group(Votes("a-bb")), 12u);
	CHECK_EQ(Group(Votes("----")), 0u);
}

void Ties()
{
	CHECK_EQ(Group(Votes("ab", 0)), 1u);
	CHECK_EQ(Group(Votes("ab", 1)), 2u);
	CHECK_EQ(Group(Votes("aabb", 3)), 12u);
	// The owner is in a smaller group, or in none.
	CHECK_EQ(Group(Votes("cbbaa", 0)), 6u);
	CHECK_EQ(Group(Votes("abab", kSeats)), 5u);
	CHECK_EQ(Group(Votes("-bbaa", 0)), 6u);
	CHECK_EQ(Group(Votes("abc", 2)), 4u);
}

void TheLeagueNeedsMostOfThem()
{
	CHECK_EQ(Group(Votes("ab", 0, true)), 0u);
	CHECK_EQ(Group(Votes("aaba", 2, true)), 11u);
	CHECK_EQ(Group(Votes("aabb", 0, true)), 0u);
	CHECK_EQ(Group(Votes("aabc", 0, true)), 0u);
	CHECK_EQ(Group(Votes("aab", 2, true)), 3u);
	// Two of four are not most of them, whatever happened to the other one.
	CHECK_EQ(Group(Votes("aa-b", 0, true)), 0u);
	CHECK_EQ(Group(Votes("aaa-", 0, true)), 7u);
}

void NotAgainAndAgain()
{
	auto b = Votes("aab");
	b.repairedAt = 100000;
	b.clock = 100000;
	CHECK_EQ(Group(b), 3u);
	for (b.repairs = 1; b.repairs < kMaxRepairs; ++b.repairs) {
		b.clock = b.repairedAt + kRepairEveryMs - 1;
		CHECK_EQ(Group(b), 0u);
		CHECK(std::string(DesyncCount(b).why).find("recent") != std::string::npos);
		b.clock = b.repairedAt + kRepairEveryMs;
		CHECK_EQ(Group(b), 3u);
	}
	CHECK_EQ(Group(b), 0u);
	CHECK(std::string(DesyncCount(b).why).find("too many") != std::string::npos);
}

void WhoGivesTheirCopy()
{
	CHECK_EQ(DesyncDonor(14, 15, 0, 0), 1u);
	CHECK_EQ(DesyncDonor(14, 15, 0, 2), 2u);
	CHECK_EQ(DesyncDonor(14, 15, 4, 2), 1u);
	CHECK_EQ(DesyncDonor(14, 9, 0, 2), 3u);
	CHECK_EQ(DesyncDonor(14, 15, 14, 2), kSeats);
	CHECK_EQ(DesyncDonor(6, 9, 0, 0), kSeats);
}
}

int main()
{
	MostPlayersWin();
	Ties();
	TheLeagueNeedsMostOfThem();
	NotAgainAndAgain();
	WhoGivesTheirCopy();
	return test::Summary("desyncvote");
}
