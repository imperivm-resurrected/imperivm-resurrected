// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/rejoin_internal.h"
#include "net/lanlink.h"
#include "net/turnsession.h"
#include "net/turnscope.h"
#include "net/turnseats.h"
#include "net/turnwire.h"
#include "net/steamnet.h"
#include "net/spectator.h"
#include "net/vnet.h"
#include "net/nettune.h"
#include "core/buildid.h"
#include "core/log.h"
#include "addr/net.h"
#include "addr/state.h"
#include "addr/world.h"
#include "game/gamelayout.h"
#include "hooks/gamestate.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace rejoin_impl {
namespace {
// Next to the one that announces the rooms of the local network.
constexpr uint16_t kLanPort = 40451;
// What stands for the room and for each player's Steam identity where there is none.
constexpr uint64_t kLanLobby = 0x4c414e;
constexpr uint64_t kLanPlayer = 0x4c414e0000000000ull;
LanLink g_lan;
uint64_t g_lanMatch = 0;

uint64_t LanPlayer(unsigned seat)
{
	return kLanPlayer + seat + 1;
}

bool LanGame()
{
	return GameIsMultiplayer() && !VnetActive() && !SteamCurrentRoom().id && !SpectatorWatching() && !SpectatorViewing() &&
		!reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)();
}

unsigned Lowest(unsigned mask)
{
	unsigned seat = 0;
	while (seat < turns::kSeats && !(mask & (1u << seat))) ++seat;
	return seat;
}

bool SameLocalPlayer(unsigned seat)
{
	const auto game = static_cast<char *>(Game());
	return game && seat < turns::kSeats && layout::LocalPlayer(game) == layout::PlayerAt(game, seat);
}
}

bool TurnsNeeded()
{
	const char *why = !GameIsMultiplayer() ? "not multiplayer" : reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)() ? "replay" :
		SpectatorWatching() || SpectatorViewing() ? "viewing a broadcast" : nullptr;
	if (why) LogI("net", "coordinated turns: not needed (%s)", why);
	return !why;
}

namespace {
bool ReadLanRoom(char *t, unsigned others, turns::Room &room)
{
	room = {};
	room.lobby = kLanLobby;
	room.match = g_lanMatch;
	room.local = Field<unsigned>(t, 0x4c);
	if (!SameLocalPlayer(room.local)) return false;
	const unsigned mask = others | (1u << room.local);
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (mask & (1u << i)) room.roster[i] = LanPlayer(i);
	}
	room.host = Lowest(mask);
	return true;
}
}

void TurnLanStart(char *t)
{
	if (g_lan.Active()) {
		if (t) g_lan.Poll(GetTickCount64());
		return;
	}
	static uint64_t next = 0;
	const uint64_t now = GetTickCount64();
	if (!t || now < next || !LanGame()) return;
	const auto gate = Field<char *>(t, 0x50);
	const unsigned local = Field<unsigned>(t, 0x4c), others = gate ? Field<uint8_t>(gate, 0x108) : 0u;
	// Only while the match starts, with everybody in.
	if (!others || local >= turns::kSeats || Field<int>(t, 0x54) >= 20) return;
	next = now + 1000;
	std::array<LanLink::Peer, turns::kSeats> peers{};
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (!(others & (1u << i))) continue;
		// The gate keeps where the game sends each player's packets: eight CTCPAddr from +8, each with a sockaddr_in at +8.
		peers[i] = {Field<uint32_t>(gate, 8 + i * 0x20 + 0xc), kLanPort};
		if (!peers[i].ip) return;
	}
	// The same for whoever may play together: the build, what changes the match, and who is in it.
	uint64_t key = 14695981039346656037ull;
	const auto mix = [&key](const std::string &text) {
		for (const unsigned char c : text) key = (key ^ c) * 1099511628211ull;
		key *= 1099511628211ull;
	};
	mix(BuildSha256());
	mix(NetRulesLevel());
	mix(std::to_string(others | (1u << local)));
	g_lanMatch = key | 1;
	g_lan.Start(local, others, peers, kLanPort, g_lanMatch);
	LogI("net", "coordinated turns: game of the local network, seat %u, other players %u, port %s", local, others, g_lan.Listening() ? "open" : "taken");
}

void TurnLanPoll()
{
	if (!g_lan.Active()) return;
	g_lan.Poll(GetTickCount64());
	for (const auto &m : g_lan.Take()) TurnReceive(LanPlayer(m.first), m.second);
}

void TurnLanStop()
{
	g_lan.Close();
}

bool TurnLan()
{
	return g_lan.Active();
}

bool TurnLanMet()
{
	return (g_lan.Connected() | g_lan.Lost()) != 0;
}

bool TurnReadRoom(char *t, unsigned others, turns::Room &room)
{
	if (g_lan.Active()) return ReadLanRoom(t, others, room);
	const auto online = SteamCurrentRoom();
	const auto game = static_cast<char *>(Game());
	const auto settings = *reinterpret_cast<const char *const *>(addr::kGameSettings);
	room = {};
	room.local = Field<unsigned>(t, 0x4c);
	const bool ready = settings && turns::PlayersRoom(online) && online.info.startedMs > 0 && online.info.playing && SameLocalPlayer(room.local);
	const unsigned mask = others | (1u << room.local);
	std::array<turns::SeatFacts, turns::kSeats> seats;
	for (unsigned i = 0; ready && i < turns::kSeats; ++i) {
		if (!(mask & (1u << i))) continue;
		seats[i].number = RoomNumberOfAddress(Field<uint32_t>(settings, 0xdc8 + 4 * i));
		seats[i].name = layout::PlayerName(layout::PlayerAt(game, i));
	}
	if (!ready || !turns::BindSeats(mask, room.local, seats, online.members, room.roster)) {
		static uint64_t next = 0;
		if (GetTickCount64() >= next) {
			next = GetTickCount64() + 3000;
			LogI("net", "coordinated turns: the room is not ready, seat %u, other players %u, members %u, playing %d, started %d", room.local, others,
				static_cast<unsigned>(online.members.size()), online.info.playing, online.info.startedMs > 0);
		}
		return false;
	}
	room.match = static_cast<uint64_t>(online.info.startedMs);
	room.lobby = online.id;
	room.owner = online.info.owner;
	room.host = turns::kSeats;
	unsigned known = 0;
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (room.roster[i] && room.roster[i] == room.owner) room.host = i;
		if (turns::Session::Known(room.roster[i])) known |= 1u << i;
	}
	if (!room.owner) return false;
	room.costs = TurnRoomCosts(room);
	room.even = online.info.dropAi || !online.info.leagueTag.empty();
	const char *access = online.info.visibility == 1 ? "friends only" : online.info.password ? "password protected" : "public";
	LogI("net", "coordinated turns: Steam room (%s), seats %u, recognised %u, spectator lobby %s, viewers %d, delay %d s", access, mask, known,
		online.info.specLobby ? "enabled" : "disabled", online.info.watching, online.info.specDelay);
	return true;
}

std::vector<uint64_t> TurnStrangers(const turns::Room &room)
{
	std::vector<uint64_t> out;
	if (room.lobby == kLanLobby) return out;
	for (const auto &m : SteamCurrentRoom().members) {
		if (m.id && !m.me && std::find(room.roster.begin(), room.roster.end(), m.id) == room.roster.end()) out.push_back(m.id);
	}
	return out;
}

bool TurnReadMembership(const turns::Room &room, unsigned &mask, unsigned &owner)
{
	if (room.lobby == kLanLobby) {
		mask = 0;
		for (unsigned i = 0; i < turns::kSeats; ++i) {
			if (room.roster[i]) mask |= 1u << i;
		}
		mask &= ~g_lan.Lost();
		owner = Lowest(mask);
		return g_lan.Active();
	}
	return SteamOnlineReady() && !SpectatorWatching() &&
		!SpectatorViewing() && turns::Membership(SteamCurrentRoom(), room, SteamOwnId(), mask, owner);
}

void TurnSend(uint64_t peer, const std::string &data)
{
	if (g_lan.Active()) {
		g_lan.Send(static_cast<unsigned>(peer - LanPlayer(0)), data);
		return;
	}
	// This sender queues the same reliable share messages without granting
	// permission to rejoin. kRjReport routes to the player, never a viewer.
	SteamSpectatorSend(peer, kRjReport, data);
}
}
