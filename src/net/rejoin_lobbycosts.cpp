// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/rejoin_internal.h"
#include "net/steamnet.h"
#include "net/turnsampling.h"
#include "core/log.h"
#include "core/uiport.h"
#include "i18n/tr.h"

#include <cstdint>
#include <string>

namespace rejoin_impl {
namespace {
// Owned by the game thread. Native transport construction resets GameTurns,
// so the pre-match history must live outside that object.
turns::LobbySamples g_samples;
}

void TurnLobbyTick()
{
	static uint64_t next = 0;
	const uint64_t now = GetTickCount64();
	if (now < next) return;
	next = now + 1000;
	if (!SteamOnlineReady()) {
		g_samples = {};
		return;
	}
	const uint32_t generation = SteamMembership();
	const auto lobby = SteamCurrentRoom();
	const auto stats = SteamNetStats();
	if (generation == SteamMembership()) g_samples.Observe(lobby, generation, stats, now);
}

turns::LinkCosts TurnRoomCosts(const turns::Room &room)
{
	const uint32_t generation = SteamMembership();
	const uint64_t now = GetTickCount64();
	const auto costs = g_samples.Read(room, generation, SteamNetStats(), now);
	if (generation != SteamMembership()) return {};
	unsigned measured = 0;
	for (const auto cost : costs) measured += cost != 0;
	LogI("net", "coordinated turns V1.4: %u measured links, lobby history %s, membership %u", measured,
		g_samples.Matches(room, generation, now) ? "matched" : "unavailable", generation);
	return costs;
}

void TurnAnnounce(const turns::Room &room, unsigned coordinator)
{
	g_samples = {};
	const auto lobby = SteamCurrentRoom();
	const auto name = [&](unsigned seat) {
		for (const auto &m : lobby.members) {
			if (m.id == room.roster[seat] && !m.name.empty()) return m.name;
		}
		return std::string("#") + std::to_string(seat + 1);
	};
	if (coordinator == room.host) {
		UiToast(TrFmt("Coordinated turns active. %s hosts the room and coordinates the turns.", {name(room.host)}));
	} else {
		UiToast(TrFmt("Coordinated turns active. %s hosts the room. %s coordinates the turns.", {name(room.host), name(coordinator)}));
	}
	LogI("net", "coordinated turns V1.4: election complete, membership %u", SteamMembership());
}
}
