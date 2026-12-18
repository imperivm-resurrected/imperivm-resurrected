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
bool HumanSeat(char *game, const char *settings, unsigned seat)
{
	const char *player = layout::PlayerAt(game, seat);
	return Field<int>(player, layout::kPlayerState) == layout::kStatePlaying && !Field<void *>(player, layout::kPlayerAi) &&
		Field<int>(layout::SettingsEntry(settings, seat), layout::kEntryType) == 0;
}

bool PlayingAlone(char *transport)
{
	const auto gate = Field<char *>(transport, 0x50);
	const auto game = static_cast<char *>(Game());
	const auto settings = *reinterpret_cast<const char *const *>(addr::kGameSettings);
	const unsigned local = Field<unsigned>(transport, 0x4c);
	if (!gate || !game || !settings || local >= turns::kSeats || layout::LocalPlayer(game) != layout::PlayerAt(game, local)) return false;
	unsigned humans = 0;
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (HumanSeat(game, settings, i)) humans |= 1u << i;
	}
	return turns::OnlyLocalHuman(local, Field<uint8_t>(gate, 0x108), humans);
}

bool SamePlayers(const OnlineRoom &online, const turns::Room &room)
{
	unsigned mask, owner;
	if (!turns::Membership(online, room, SteamOwnId(), mask, owner) || owner != room.host || online.members.size() < 2) return false;
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (room.roster[i] && !(mask & (1u << i))) return false;
	}
	return true;
}
}

bool TurnRoomEligible(char *transport)
{
	const auto skip = [](const char *why) {
		LogI("net", "coordinated turns V1.4: keeping native transport (%s)", why);
		return false;
	};
	if (!GameIsMultiplayer()) return skip("not multiplayer");
	if (!SteamOnlineReady()) return skip("Steam not ready");
	if (RejoinBusy() || RejoinHosting()) return skip("rejoin in progress");
	if (SpectatorWatching() || SpectatorViewing()) return skip("viewing a broadcast");
	if (reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)()) return skip("replay");
	const auto online = SteamCurrentRoom();
	if (const auto why = turns::RoomExclusion(online)) return skip(why);
	if (PlayingAlone(transport)) return skip("only one human player");
	const char *access = online.info.visibility == 1 ? "friends only" : online.info.password ? "password protected" : "public";
	LogI("net", "coordinated turns V1.4: eligible Steam room (%s)", access);
	LogI("net", "coordinated turns V1.4: spectator lobby %s, viewers %d, delay %d s",
		online.info.specLobby ? "enabled" : "disabled", online.info.watching, online.info.specDelay);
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
		if (!HumanSeat(game, settings, i)) return false;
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

bool TurnReadMembership(const turns::Room &room, unsigned &mask, unsigned &owner)
{
	return SteamOnlineReady() && !RejoinBusy() && !RejoinHosting() && !SpectatorWatching() &&
		!SpectatorViewing() && turns::Membership(SteamCurrentRoom(), room, SteamOwnId(), mask, owner);
}

void TurnSend(uint64_t peer, const std::string &data)
{
	// This sender queues the same reliable share messages without granting
	// permission to rejoin. kRjReport routes to the player, never a viewer.
	SteamSpectatorSend(peer, kRjReport, data);
}
}
