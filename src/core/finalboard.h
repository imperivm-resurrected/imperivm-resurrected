// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

#include "core/statshistory.h"

// The board of a game, at its end or so far: the figures anybody understands, player by player and team by team, the best of each
// column, and the player who did most for it.
enum BoardColumn { kBoardRatio, kBoardDamage, kBoardCaptures, kBoardLevel, kBoardGold, kBoardFood, kBoardColumns };

struct BoardPlayer {
	StatsPlayerInfo info;
	int killed = 0, lost = 0;
	// The ratio, of kills to losses, in hundredths.
	int values[kBoardColumns] = {};
	bool out = false;
};
struct BoardTeam {
	int id = 0;
	// Its place among them in the board's own order, from 1: it keeps it however the player sorts them.
	int number = 0;
	bool won = false, mine = false;
	// None of them is still in the game.
	bool out = false;
	std::vector<BoardPlayer> players;
	int killed = 0, lost = 0, damage = 0, captures = 0, gold = 0, food = 0;
};
struct FinalBoard {
	// The winners first, then the local player's, then by damage; and inside each the one with the most damage first.
	std::vector<BoardTeam> teams;
	int best[kBoardColumns] = {};
	// By their index; -1 while nobody has done anything.
	int mvp = -1;
	// Some game told them: the ones kept from before they were counted have none.
	bool captures = false;
	// Teams of more than one, so the board goes by teams.
	bool grouped = false;
	int players = 0;

	const BoardPlayer *Player(int index) const;
};
// `winner`: the team that won, by its id; -1 to tell it by who is left.
FinalBoard FinalBoardOf(const StatsHistory &history, const std::vector<StatsPlayerInfo> &players, int winner);
// How much a player did, from 0 to 1000, next to the best of the game in each thing: the damage counts most, then the kills, the
// settlements taken and how few were lost for it.
int BoardMerit(const BoardPlayer &p, const FinalBoard &board, int mostKilled);
int BoardRatio(int killed, int lost);
// The players of each team, and the teams by what theirs add up to, sorted by one of the figures or by one of these two.
constexpr int kBoardByName = -2, kBoardByKills = -1;
void SortBoard(FinalBoard &board, int by, bool desc);
