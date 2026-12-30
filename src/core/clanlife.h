// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/clanemblem.h"
#include "core/json.h"
#include "core/league.h"

// What a clan does from week to week: its errands, what its levels give and its history, as the server tells them.

struct ClanErrand {
	struct Share {
		std::string steamId;
		int n = 0;
	};
	std::string kind;
	// The civilization it asks for, by the league's key; empty when it is none.
	std::string civ;
	int target = 0, progress = 0;
	bool done = false;
	std::vector<Share> shares;
};
struct ClanErrands {
	int64_t endsAt = 0;
	// What each one gives.
	int xp = 0;
	std::vector<ClanErrand> list;
};
void ReadClanErrands(const Json *j, ClanErrands &out);
// "Win %s league or cup games": what is asked, for TrFmt with the target and the civilization, if it asks for one; and the picture of
// the game that goes with it (ui/gameart), empty for the portrait of that civilization.
const char *ClanErrandText(const std::string &kind, int target = 0);
const char *ClanErrandArt(const std::string &kind);

ClanFrame ClanFrameFrom(const std::string &id);
const char *ClanFrameId(ClanFrame frame);

// What each level gives a clan to wear, one of each kind at a time; from the last one on only the number goes up.
enum class ClanLook { Frame, Backdrop, Ink, Metal };
constexpr int kClanLooks = 4, kClanPrizes = 20;
struct ClanPrize {
	ClanLook look;
	// As the server calls it, and its name for Tr().
	const char *id, *name;
};
const ClanPrize &ClanPrizeOf(int level);
// The level that gives one, 0 for none this version knows.
int ClanPrizeLevel(ClanLook look, const std::string &id);
// "frame", "backdrop"...: the field of the clan it goes in.
const char *ClanLookId(ClanLook look);
// The colour of a name by the level that gave it (0 for the usual one), and the metal of the symbols.
uint32_t ClanNameInk(int level);
ClanMetal ClanMetalOf(int level);

struct ClanEvent {
	int64_t at = 0;
	std::string kind;
	// Of the player, the cup or the names before and after.
	std::string name, from, to, map, how;
	std::vector<std::string> players;
	int level = 0, wins = 0, losses = 0, size = 0, season = 0, place = 0, points = 0, province = -1;
	int64_t cup = 0, campaign = 0, campaignAt = 0;
	ClanMark rival;
};
struct ClanHistory {
	int cups = 0, wins = 0, bestStreak = 0, bestPlace = 0, conquests = 0;
	std::vector<ClanEvent> events;
};
// GET /v1/clans/:id/history.
bool ParseClanHistory(const Json &j, ClanHistory &out);
// How a line of the history is told: a picture of the game (ui/gameart), whether it is a day to remember or a bad one, and its text in pieces.
struct ClanEventLook {
	const char *art = "";
	enum Tone { Plain, Good, Bad, Great } tone = Plain;
	std::string text, under;
};
ClanEventLook ClanEventTold(const ClanEvent &e);
