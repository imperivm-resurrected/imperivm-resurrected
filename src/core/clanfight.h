// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/clans.h"
#include "core/league.h"
#include "core/leagueranked.h"

// What the league says a player is in while their clan plays a challenge: who is ready in it, and the battle it called them to. The
// battle goes by a ticket, as a ranked match does, so that the same panel and the same room serve both. A battle's number is below zero
// wherever a match's goes (LeagueRankedRoomTag): the two have their own counts.
struct ClanNow {
	// 0 when the player is ready for none.
	int64_t challenge = 0;
	int size = 0, bestOf = 0, wins = 0, losses = 0;
	ClanMark own, rival;
	// The province an attack is for, -1 for honour; its hour, and until when a clan can have its players ready.
	int province = -1;
	int64_t playAt = 0, dueAt = 0;
	bool attacking = false;
	struct Ready {
		std::string steamId, name;
		bool mine = false;
	};
	std::vector<Ready> ready;
	// Whether the player asking is one of them.
	bool meReady = false;

	// The battle called, 0 for none, and its number in the challenge.
	int64_t fight = 0;
	int no = 0;
	LeagueMatchTicket ticket;
	// This player's answer to it.
	bool accepted = false;
	int Count(bool mine) const;
};
// The `now` of the answers about battles, seen by `own`; null is a player in none.
bool ParseClanNow(const Json *j, const std::string &own, ClanNow &out);
