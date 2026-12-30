// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// The scoreboard of a match (F4): one figure at a time, by teams.

enum class ScoreFigure { None, General, Combat, Economy };

// The game's own number for each (CVXTeamStatus +0x24): 1 military, 2 power, 3 development, 4 overall. Power is part of the overall one, so F4
// goes over it; a save or a script that asks for it gets the overall one.
ScoreFigure ScoreFigureOf(int mode);
// What F4 (`step` 1) and its opposite (-1) go to: nothing, the overall score, the fights, the economy and nothing again.
int ScoreModeAfter(int mode, int step);

struct ScorePlayer {
	int index = 0, team = 0, value = 0;
	uint32_t rgb = 0;
	std::string name;
	bool local = false, out = false;
	// The team the room gave them, 1 to 4; 0 for none.
	int roomTeam = 0;
};
struct ScoreTeam {
	int id = 0, total = 0;
	// Whose colour of the rooms it has (RoomTeamColor); 0 for who plays alone among teams, and for two sides the room gave no teams.
	int color = 0;
	// The local player's.
	bool own = false;
	std::vector<ScorePlayer> players;
};
// The player's own team first and the rest by their total; in each the best first, and those out of the match last, who do not count. `average`:
// a team's figure is that of its players and not their sum.
std::vector<ScoreTeam> ScoreTeams(const std::vector<ScorePlayer> &players, bool average);
// Two sides, which go face to face; otherwise one list.
bool ScoreFaceToFace(const std::vector<ScoreTeam> &teams);
// Everyone for themselves: one list by points.
bool ScoreFreeForAll(const std::vector<ScoreTeam> &teams);
