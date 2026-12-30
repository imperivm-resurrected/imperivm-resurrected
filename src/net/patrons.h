// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/league.h"

// Players who support the mod, read from the honour roll of imperivmresurrected.com by SteamID.
// Dev is the team of the mod, shown with its own laurel whether or not they are on the roll.
enum class PatronTier { None, Gold, Silver, Bronze, Top10, Patron, Dev };

struct PatronInfo {
	int place = 0;
	PatronTier tier = PatronTier::None;
};

// The tier the server names "gold", "dev"...
PatronTier PatronTierFrom(const std::string &name);

// Called from UpdateRoom while it holds the room lock: these never take it.
PatronInfo PatronOf(uint64_t id);
// The badge the player shows to the right of their name, from the same lookup (the league server's players lookup).
LeagueBadge PlayerBadgeOf(uint64_t id);
// The season's frame the player wears around their avatar, from the same lookup.
LeagueFrame PlayerFrameOf(uint64_t id);
// The clan the player is in, from the same lookup; and what is known of the player's own at once, without another.
ClanMark PlayerClanOf(uint64_t id);
void PlayerClanSet(uint64_t id, const ClanMark &clan);
// Their Glory of the season, from the same lookup.
LeagueQueuesGlory PlayerGloryOf(uint64_t id);
// Whether the player keeps their clan from showing beside their name, and whether its tag goes with it: PlayerClanSet follows them.
void PlayerClanLook(uint64_t id, bool hide, bool tag);
// Whether the player has linked the game to the league, from the same lookup.
bool PlayerLinkedOf(uint64_t id);
// Looks up the ids that are not known yet, or were looked up too long ago, in the background: the league server's players lookup,
// or the honour roll's own when that one fails.
void PatronsWatch(const std::vector<uint64_t> &ids);
// What a player shows changed: the next PatronsWatch asks again, and past the server's cache. What was known stays until then.
void PatronsForget(uint64_t id);
// For a player who has just joined and whose lookup has not finished: the notice is posted to the room when it does.
void PatronsAnnounceLater(uint64_t room, uint64_t id, const std::string &name);
std::string PatronJoinedNotice(const std::string &name, PatronTier tier);

struct PatronRollEntry {
	int place = 0;
	std::string name;
	double amount = 0;
	bool hideAmount = false;
	PatronTier tier = PatronTier::None;
	// Their account of Steam, 0 when the roll doesn't tell it.
	uint64_t steamId = 0;
};

// The honour roll as the website shows it, read in the background at most every five minutes.
void PatronsRollRefresh();
// state: 0 not read yet, 1 read, -1 could not be read.
std::vector<PatronRollEntry> PatronsRoll(int &state);
