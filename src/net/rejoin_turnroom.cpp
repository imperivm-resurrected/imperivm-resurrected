// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/rejoin_internal.h"
#include "net/turnsession.h"
#include "net/turnscope.h"
#include "net/steamnet.h"
#include "net/spectator.h"
#include "net/vnet.h"
#include "net/nettune.h"
#include "core/buildid.h"
#include "core/log.h"
#include "core/leagueseats.h"
#include "addr/net.h"
#include "addr/state.h"
#include "addr/world.h"
#include "game/gamelayout.h"
#include "hooks/gamestate.h"

#include <cstdint>
#include <string>

namespace rejoin_impl {
namespace {
bool SamePlayers(const OnlineRoom &online, const turns::Room &room)
{
	if (!turns::EligibleRoom(online) || !online.info.playing || online.id != room.lobby ||
		online.info.startedMs != static_cast<long long>(room.match) || online.info.owner != room.roster[room.host] ||
		online.owner != (room.host == room.local) || SteamOwnId() != room.roster[room.local]) return false;
	unsigned count = 0;
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (!room.roster[i]) continue;
		bool found = false;
		for (const auto &m : online.members) {
			if (m.id == room.roster[i] && m.owner == (i == room.host) && m.me == (i == room.local)) found = true;
		}
		if (!found) return false;
		++count;
	}
	return count >= 2 && count == online.members.size();
}
}

bool TurnRoomEligible()
{
	if (!GameIsMultiplayer() || !SteamOnlineReady() || RejoinBusy() || RejoinHosting() ||
		SpectatorWatching() || SpectatorViewing() || reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)()) return false;
	const auto online = SteamCurrentRoom();
	if (!turns::EligibleRoom(online)) return false;
	const char *access = online.info.visibility == 1 ? "friends only" : online.info.password ? "password protected" : "public";
	LogI("net", "coordinated turns V1.2: eligible Steam room (%s)", access);
	return true;
}

bool TurnReadRoom(char *t, turns::Room &room)
{
	const auto online = SteamCurrentRoom();
	if (!VnetActive() || !turns::EligibleRoom(online) || online.info.startedMs <= 0 || !online.info.playing ||
		CompareBuilds(BuildSha256(), online.info.build) != BuildMatch::kSame || online.info.rulesLevel != NetRulesLevel()) return false;
	const auto game = static_cast<char *>(Game());
	const auto settings = *reinterpret_cast<const char *const *>(addr::kGameSettings);
	const auto gate = Field<char *>(t, 0x50);
	if (!game || !settings || !gate) return false;
	room = {};
	room.match = static_cast<uint64_t>(online.info.startedMs);
	room.lobby = online.id;
	room.local = Field<unsigned>(t, 0x4c);
	room.host = turns::kSeats;
	if (room.local >= turns::kSeats || layout::LocalPlayer(game) != layout::PlayerAt(game, room.local)) return false;
	const unsigned mask = Field<uint8_t>(gate, 0x108) | (1u << room.local);
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (!(mask & (1u << i))) continue;
		const char *p = layout::PlayerAt(game, i);
		if (Field<int>(p, layout::kPlayerState) != layout::kStatePlaying || Field<void *>(p, layout::kPlayerAi) ||
			Field<int>(layout::SettingsEntry(settings, i), layout::kEntryType) != 0) return false;
		const int number = RoomNumberOfAddress(Field<uint32_t>(settings, 0xdc8 + 4 * i));
		for (const auto &m : online.members) {
			if (i == room.local ? !m.me : (!number || m.number != number || m.me)) continue;
			if (!m.id || room.roster[i]) return false;
			room.roster[i] = m.id;
			if (m.owner) room.host = i;
		}
		if (!room.roster[i]) return false;
	}
	room.costs = TurnRoomCosts(room);
	return room.host < turns::kSeats && SamePlayers(online, room);
}

bool TurnSameRoom(const turns::Room &room)
{
	return SteamOnlineReady() && !RejoinBusy() && !RejoinHosting() && !SpectatorWatching() &&
		!SpectatorViewing() && SamePlayers(SteamCurrentRoom(), room);
}

void TurnSend(uint64_t peer, const std::string &data)
{
	// This sender queues the same reliable share messages without granting
	// permission to rejoin. kRjReport routes to the player, never a viewer.
	SteamSpectatorSend(peer, kRjReport, data);
}
}
