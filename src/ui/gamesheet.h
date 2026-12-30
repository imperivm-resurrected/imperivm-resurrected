// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/league.h"
#include "core/leaguestats.h"
#include "game/gamestats.h"
#include "ui/uikit.h"

// One finished game as its page shows it (ui/gamepage.h), wherever it comes from.
struct GameSheet {
	struct Person {
		uint64_t id = 0;
		// The civilization by its id (LeagueCivName).
		std::string name, civ;
		// Its colour in the statistics.
		COLORREF color = 0;
		bool hasDelta = false;
		int delta = 0;
	};
	// Left and right: the one looked from first, or the winners.
	std::vector<Person> sides[2];
	// The side that won, or -1.
	int winner = -1;
	// Of a battle between clans, one for each side.
	ClanMark clans[2];
	// In the player's language: "Ranked 1 vs 1", the cup's name.
	std::string kind;
	std::string mapType, map;
	uint32_t durationMs = 0;
	// This computer's clock, ms since 1970; 0 when it is not known.
	int64_t at = 0;
	// The two players' games told different numbers.
	bool doubtful = false;
	std::shared_ptr<const StatsSnapshot> stats;
	// The Steam account of the players of the statistics that is known, by their index.
	std::map<int, uint64_t> ids;
	// Without them, what is still known of it, already in the player's language: a label and its value.
	struct Fact {
		// Its painted picture (ui/gameart.h).
		const char *art;
		std::string label, value;
	};
	std::vector<Fact> facts;
};
// `viewer`: whose side goes on the left when they played it.
GameSheet GameSheetOf(const LeagueMatchDetail &d, uint64_t viewer);
GameSheet GameSheetOf(const KeptGame &g, const std::string &kind);
// "Ranked 1 vs 1", "Ranked 2 vs 2".
std::string GameQueueText(const std::string &queue);
// "15/02/2027 21:40", of this computer's clock.
std::string GameDateText(int64_t ms);
// "32 min", "1 h 05".
std::string GameLengthText(uint32_t ms);
// "+25", "−18".
std::string GameDeltaText(int delta);
