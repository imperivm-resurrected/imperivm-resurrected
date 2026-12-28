// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/json.h"
#include "core/league.h"
#include "core/leaguemods.h"
#include "core/leagueranked.h"

// The war of the clans for the provinces, a map a month (docs/plans/clan-depth.md). The server has the rules and the neighbours; here
// are the names of the provinces, in its order, where they are on the map and the kind of land they are fought on.

constexpr int kProvinces = 30, kWarRegions = 7;
// The size of the map their places are in.
constexpr int kWarMapW = 1920, kWarMapH = 1080;

struct WarProvince {
	const char *name;
	int region;
	// The middle of its emblem on the map.
	int x, y;
	// The random map the battles for it are played on, by the name of its file.
	const char *terrain;
	// Its time of year: 0 spring, 1 autumn, 2 winter.
	int season;
};
using WarProvinceList = std::array<WarProvince, kProvinces>;
const WarProvinceList &WarProvinces();
const char *WarRegionName(int region);

struct WarClan : ClanMark {
	int points = 0, provinces = 0;
	// The points it gets a day as the map is.
	int day = 0;
	// When its hours of defence begin each of the next days; only of a clan with provinces.
	std::vector<int64_t> defence;
};
struct WarHold {
	int clan = 0;
	int64_t since = 0, safeUntil = 0;
};
struct WarRule {
	int value = 1;
	std::vector<int> touches;
};
struct WarAttack {
	int64_t id = 0, playAt = 0, endsAt = 0;
	int province = -1, size = 0, bestOf = 0, winsFrom = 0, winsTo = 0;
	ClanMark from, to;
};
struct WarLine {
	int64_t at = 0;
	int province = -1;
	std::string how;
	ClanMark clan, other;
};
struct WarPast {
	int64_t id = 0, startsAt = 0, endsAt = 0;
	WarClan winner;
};
// What the league has the war played with: the gameplay mods and the options of its rooms.
struct WarContent {
	LeagueModsRule mods;
	LeagueRoomSettings settings;
};
struct ClanWar {
	// 0 while none is being played.
	int64_t id = 0, startsAt = 0, endsAt = 0;
	// When the next one begins.
	int64_t nextAt = 0;
	WarContent content;
	std::vector<WarRule> rules;
	WarHold held[kProvinces];
	std::vector<WarClan> clans;
	std::vector<WarAttack> attacks;
	std::vector<WarLine> log;
	std::vector<WarPast> past;

	const WarClan *Clan(int id) const;
	const WarAttack *AttackOn(int province) const;
	int Value(int province) const;
	// The points a day of a set of provinces, with one more for each province of a whole region.
	int DayOf(int clan) const;
	// Whether a clan holds the whole region.
	bool Whole(int region, int clan) const;
	// Whether a clan can move on it: any while it has none, else one that touches its own.
	bool Reaches(int clan, int province) const;
};
// The `war` of GET /v1/clans/war, and the `map` of what moving answers.
bool ReadClanWar(const Json *j, ClanWar &out);

// A month that ended, with its map as it was.
struct WarCampaign {
	int64_t id = 0, startsAt = 0, endsAt = 0;
	std::vector<WarClan> clans;
	int owners[kProvinces] = {};
};
// GET /v1/clans/war/campaigns/:id.
bool ParseWarCampaign(const Json &j, WarCampaign &out);
// "March 2027", of the month in the middle of the two: the hours of the player's clock may put its start in the one before.
std::string WarMonth(int64_t startsAt, int64_t endsAt);
// The month a moment falls in, by the player's clock.
std::string MonthOf(int64_t ms);

// What a clan has for the war, for its own members.
struct ClanPurse {
	// Whether a campaign is being played at all.
	bool on = false;
	int standards = 0, points = 0;
	// When it can take a free province again; 0 for now.
	int64_t claimAt = 0;
	WarContent content;
};
void ReadClanPurse(const Json *j, ClanPurse &out);

// What stops a clan from moving on a province, for Tr(); nullptr when nothing does. `until` is set when it is only a wait.
struct WarMove {
	bool claim = false;
	const char *why = nullptr;
	int64_t until = 0;
};
WarMove WarMoveOn(const ClanWar &war, const ClanPurse &purse, int clan, int members, int province, int64_t now);

// How long the hours a clan keeps for its defence are, and the soonest and the latest an attack can be.
constexpr int64_t kWarDefence = 3LL * 3600000, kWarSoonest = 48LL * 3600000, kWarLatest = 8LL * 24 * 3600000;
// The hours an attacker offers, one on each of three days within the ones the defender keeps (WarClan::defence), as the dialog starts them:
// the first that can be. Fewer when the month ends first.
std::vector<int64_t> WarTimes(const std::vector<int64_t> &days, int64_t now, int64_t endsAt);
// Whether an hour can be the one numbered `i` of an attack: within those, before the month is over and on another day than the other two.
bool WarHourFits(const std::vector<int64_t> &days, const std::vector<int64_t> &times, size_t i, int64_t at, int64_t now, int64_t endsAt);
// The one numbered `i` an hour later or sooner (`by` 1 or -1), or on the next day that can be, at the same hour if it can; 0 when there is none.
int64_t WarHourStep(const std::vector<int64_t> &days, const std::vector<int64_t> &times, size_t i, bool day, int by, int64_t now, int64_t endsAt);
// The colour of each clan on the map (0xRRGGBB): one of its emblem's that no other has, or one of its own turned until none does. The
// same for everybody, whatever the order they come in.
std::vector<uint32_t> WarColours(const std::vector<WarClan> &clans);
// How long before the hour of an attack its players can say they are ready.
constexpr int64_t kWarMeet = 30LL * 60000;
