// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/finalboard.h"

struct Made {
	StatsHistory history;
	std::vector<StatsPlayerInfo> players;

	void Player(int index, int team, int killed, int lost, int damage, int captures, bool in, bool local = false)
	{
		StatsPlayerInfo info;
		info.index = index;
		info.team = team;
		info.local = local;
		players.push_back(info);
		StatSample s;
		s.ms = 1000;
		s.values[kStatInGame] = 1;
		s.values[kStatFoodHeld] = 500;
		s.values[kStatFoodSpent] = 100;
		history.Add(index, s);
		s.ms = 2000;
		s.values[kStatInGame] = in ? 1 : 0;
		s.values[kStatFoodHeld] = 0;
		s.values[kStatFoodSpent] = 200;
		s.values[kStatKilled] = killed;
		s.values[kStatLost] = lost;
		s.values[kStatDamageDealt] = damage;
		s.values[kStatCaptures] = captures;
		history.Add(index, s);
	}
	FinalBoard Board(int winner = -1) const { return FinalBoardOf(history, players, winner); }
};

static void WinnersFirst()
{
	Made m;
	m.Player(0, 0, 10, 5, 100, 0, false, true);
	m.Player(1, 1, 50, 10, 900, 3, true);
	const FinalBoard b = m.Board();
	CHECK_EQ(static_cast<int>(b.teams.size()), 2);
	CHECK(b.teams[0].won);
	CHECK_EQ(b.teams[0].id, 1);
	CHECK(b.teams[1].mine);
	CHECK(b.teams[1].players[0].out);
	CHECK(b.teams[1].out);
	CHECK(!b.teams[0].out);
	CHECK(!b.grouped);
	CHECK(b.captures);
	CHECK_EQ(b.mvp, 1);
	CHECK_EQ(b.players, 2);
}

static void OutBeforeAnybodyWins()
{
	Made m;
	m.Player(0, 0, 10, 5, 100, 0, false, true);
	m.Player(1, 1, 50, 10, 900, 3, true);
	m.Player(2, 2, 40, 10, 800, 3, true);
	const FinalBoard b = m.Board();
	CHECK(b.teams[0].mine);
	CHECK(b.teams[0].out);
	CHECK(!b.teams[0].won);
	CHECK(!b.teams[1].won);
	CHECK(!b.teams[2].won);
}

static void TheMostUsefulOfTheWinners()
{
	Made m;
	m.Player(0, 0, 20, 30, 300, 1, true, true);
	m.Player(1, 0, 40, 20, 700, 2, true);
	m.Player(2, 2, 90, 10, 2000, 5, false);
	m.Player(3, 2, 5, 40, 50, 0, false);
	CHECK_EQ(m.Board().mvp, 1);
	// Nobody has won yet: the best of all.
	Made going;
	going.Player(0, 0, 20, 30, 300, 1, true, true);
	going.Player(2, 2, 90, 10, 2000, 5, true);
	CHECK_EQ(going.Board().mvp, 2);
	// The winner said from outside goes over who is left.
	CHECK_EQ(going.Board(0).mvp, 0);
	CHECK(going.Board(0).teams[0].won);
}

static void AddsUpTeams()
{
	Made m;
	m.Player(0, 0, 20, 30, 300, 1, true, true);
	m.Player(1, 0, 40, 20, 700, 2, true);
	m.Player(2, 2, 90, 10, 2000, 5, true);
	const FinalBoard b = m.Board();
	CHECK(b.grouped);
	CHECK_EQ(b.teams[0].id, 0);
	CHECK_EQ(b.teams[0].killed, 60);
	CHECK_EQ(b.teams[0].lost, 50);
	CHECK_EQ(b.teams[0].damage, 1000);
	CHECK_EQ(b.teams[0].captures, 3);
	// Inside a team, by damage.
	CHECK_EQ(b.teams[0].players[0].info.index, 1);
	CHECK_EQ(b.best[kBoardDamage], 2000);
	CHECK_EQ(b.best[kBoardRatio], 900);
}

static void SortsByWhatThePlayerAsks()
{
	Made m;
	m.Player(0, 0, 20, 30, 300, 1, true, true);
	m.Player(1, 0, 40, 20, 700, 2, true);
	m.Player(2, 2, 90, 10, 2000, 5, true);
	m.Player(3, 2, 5, 40, 50, 0, true);
	const char *const names[] = {"zeno", "Ana", "Bea", "carl"};
	for (int i = 0; i < 4; i++) m.players[i].name = names[i];
	FinalBoard b = m.Board();
	SortBoard(b, kBoardDamage, true);
	CHECK_EQ(b.teams[0].id, 2);
	CHECK_EQ(b.teams[0].number, 2);
	CHECK_EQ(b.teams[0].players[0].info.index, 2);
	CHECK_EQ(b.teams[1].players[0].info.index, 1);
	SortBoard(b, kBoardByKills, false);
	CHECK_EQ(b.teams[0].id, 0);
	CHECK_EQ(b.teams[0].players[0].info.index, 0);
	CHECK_EQ(b.teams[1].players[0].info.index, 3);
	SortBoard(b, kBoardByName, false);
	CHECK_EQ(b.teams[0].players[0].info.index, 1);
	CHECK_EQ(b.teams[1].players[0].info.index, 2);
	SortBoard(b, kBoardByName, true);
	CHECK_EQ(b.teams[0].players[0].info.index, 0);
	// The rest of the board stays as it was.
	CHECK_EQ(b.mvp, m.Board().mvp);
	SortBoard(b, kBoardColumns, true);
	CHECK_EQ(b.teams[0].players[0].info.index, 0);
}

static void OldGamesHaveNoCaptures()
{
	Made m;
	m.Player(0, 0, 20, 30, 300, 0, true, true);
	m.Player(1, 1, 40, 20, 700, 0, false);
	CHECK(!m.Board().captures);
	CHECK_EQ(m.Board().mvp, 0);
}

static void CountsTheFoodOfAPlayerOut()
{
	Made m;
	m.Player(0, 0, 0, 0, 0, 0, false, true);
	CHECK_EQ(m.Board().Player(0)->values[kBoardFood], 600);
	CHECK(m.Board().Player(5) == nullptr);
	// Without anything done there is no best player.
	CHECK_EQ(m.Board().mvp, -1);
}

static void NobodyLost()
{
	CHECK_EQ(BoardRatio(12, 0), 1200);
	CHECK_EQ(BoardRatio(0, 0), 0);
	CHECK_EQ(BoardRatio(92, 28), 328);
	StatsHistory none;
	const FinalBoard b = FinalBoardOf(none, {}, -1);
	CHECK(b.teams.empty());
	CHECK_EQ(b.mvp, -1);
}

int main()
{
	WinnersFirst();
	OutBeforeAnybodyWins();
	TheMostUsefulOfTheWinners();
	AddsUpTeams();
	SortsByWhatThePlayerAsks();
	OldGamesHaveNoCaptures();
	CountsTheFoodOfAPlayerOut();
	NobodyLost();
	return test::Summary("finalboard");
}
