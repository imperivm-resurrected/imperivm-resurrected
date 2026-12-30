// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/matchseats.h"

#include <string>
#include <vector>

#include "addr/state.h"
#include "core/leagueseats.h"
#include "game/gamestats.h"
#include "hooks/gamestate.h"
#include "net/spectator.h"
#include "net/steamnet.h"

namespace {
// TVXGameMultiSettings: the address of each player.
const ptrdiff_t kSettingsAddresses = 0xdc8;
}

std::array<uint64_t, 8> MatchSeatIds()
{
	std::array<uint64_t, 8> ids = {};
	std::vector<StatsLivePlayer> players;
	uint32_t clock = 0;
	if (!GameStatsLive(players, clock)) return ids;
	const uint64_t own = SteamOwnId();
	const bool alone = !GameIsMultiplayer();
	std::vector<SeatMember> others;
	if (!alone) {
		for (const OnlineMember &m : SteamCurrentRoom().members) {
			if (m.id && m.id != own) others.push_back({m.id, m.name, m.number});
		}
	}
	// Whoever watches is not one of the players: the local one is who they follow.
	const bool watching = SpectatorWatching() || SpectatorViewing();
	const char *settings = watching || alone ? nullptr : *reinterpret_cast<const char *const *>(addr::kGameSettings);
	std::vector<uint64_t> taken;
	for (const bool byNumber : {true, false}) {
		for (const StatsLivePlayer &p : players) {
			const int i = p.info.index;
			if (i < 0 || i >= static_cast<int>(ids.size()) || !p.playable || !p.info.human || ids[i]) continue;
			if (p.info.local && !watching) {
				ids[i] = own;
				continue;
			}
			if (alone) continue;
			const int number = byNumber && settings ? RoomNumberOfAddress(*reinterpret_cast<const uint32_t *>(settings + kSettingsAddresses + 4 * i)) : 0;
			if (byNumber && !number) continue;
			ids[i] = PickSeatSteamId(number, byNumber ? std::string() : p.info.name, others, own, taken, {});
			if (ids[i]) taken.push_back(ids[i]);
		}
	}
	return ids;
}

std::array<uint64_t, 8> MatchSeatIdsSeen()
{
	static std::array<uint64_t, 8> seen = {};
	static std::array<std::string, 8> names;
	std::vector<StatsLivePlayer> players;
	uint32_t clock = 0;
	if (!GameStatsLive(players, clock)) {
		seen = {};
		return seen;
	}
	const std::array<uint64_t, 8> now = MatchSeatIds();
	std::array<bool, 8> there = {};
	for (const StatsLivePlayer &p : players) {
		const int i = p.info.index;
		if (i < 0 || i >= static_cast<int>(seen.size())) continue;
		there[i] = p.info.human;
		// Another game has other players in those seats.
		if (names[i] != p.info.name) seen[i] = 0;
		names[i] = p.info.name;
		if (now[i]) seen[i] = now[i];
	}
	for (size_t i = 0; i < seen.size(); i++) {
		if (!there[i]) seen[i] = 0;
	}
	return seen;
}
