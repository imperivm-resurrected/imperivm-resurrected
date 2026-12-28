// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "ui/mpui_league_room.h"

// What the clans' screens share with the tournaments': the days and hours as they are written, and the room of a match set up by itself.

namespace mpui_tourney_impl {

// What the room of a tournament match has had applied: the tournament's preset, rules and map, once per room.
struct RoomLock {
	uint64_t room = 0;
	bool applied = false, applying = false, mapAllowed = false;
	int tries = 0;
	DWORD at = 0;
	std::set<uint64_t> kicked;
	int64_t presenceMatch = 0;
	DWORD presenceAt = 0;
	bool startedSent = false;
	// A scenario being chosen in the room's selector: the item picked and when, and the warning about this computer's copy, once.
	int pick = -1;
	DWORD pickAt = 0;
	// The scenario offered to the game's selector, which holds none until then.
	std::string offered;
	// The civilization of the match page put in the player's slot, and the player made ready, once each; since when the room is shown.
	bool civSet = false, readySent = false;
	DWORD shownAt = 0;
	// What the page chose, kept in the slot (mpui_league_room.h).
	mpui_impl::LeagueSlotKeep slot;
	// The game's AI put in a test bot's seat.
	bool aiSet = false;
	// The room's seats the game's AI plays for the staging test bots.
	std::vector<int> aiSlots;
	bool mapWarned = false;
	// This room was the player's match: once the match is settled without a game (a no-show), the room has nothing left to do.
	bool wasMine = false;
	// The map the room was set for: the next game of a series may be on another one, and the room is set again.
	TourneyMap appliedMap;
	// A match of teams: the room's team of this player (1 for side A, 2 for side B; 0 not known yet), once their slot has it, and when it
	// was last asked for.
	int team = 0;
	bool teamSet = false;
	DWORD teamAt = 0;
	// The tries made; after kTeamTries the room is left as it is: a slot whose team the game won't change must not keep its player
	// from getting ready.
	int teamTries = 0;
	// The player was made not ready once to be put in the team.
	bool teamUnready = false;
	// The sides of the claim this player made, which the room's teams follow.
	std::vector<std::vector<uint64_t>> teams;
};

// A match of teams: this player's slot to their team (k.team), as the team button would; true once the slot has it. Only a player's own slot
// can change, so each of the four sets theirs.
// `told`: what the player is told when they were ready and have to be again.
bool ApplyTourneyTeam(RoomLock &k, const char *told = "The tournament puts you in your team: get ready again.");
// A random map by its type and size (core/leaguemaps.h; an empty one is left as it is) in the room of the host; true once it has them, or
// `k.mapAllowed` when its list does not.
bool ApplyRandomMap(const std::string &type, const std::string &size, RoomLock &k);

// "Sun 15 Nov · 18:00", "Today, 18:00", "Tomorrow, 18:00", in this computer's time.
std::string WhenText(int64_t ms);
// "18:00".
std::string HourText(int64_t ms);
// "Sunday 15 November".
std::string DayText(int64_t ms);
// "Saturday 21 November".
std::string LongDayText(int64_t ms);

}
