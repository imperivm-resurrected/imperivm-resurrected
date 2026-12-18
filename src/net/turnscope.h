// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "net/steamnet.h"
#include "net/turnsession.h"

#include <cstdint>

namespace turns {
// A transiently incomplete Steam member list cannot decide the transport.
// The native gate omits the local seat. AI slots have no remote connection.
inline bool OnlyLocalHuman(unsigned local, unsigned remoteMask, unsigned humans)
{
	return local < kSeats && !remoteMask && humans == (1u << local);
}

inline const char *RoomExclusion(const OnlineRoom &room)
{
	const auto &info = room.info;
	if (!room.id) return "no Steam lobby";
	if (info.lan) return "LAN";
	// The player lobby advertises a different lobby for the broadcast.
	// Viewers join that second lobby and never take a native seat.
	if (info.spectate || info.specOnly || info.specLobby == room.id) return "spectator session";
	// Password-protected games use public visibility. The Steam join flow
	// checks access before this point. Tournament rooms can also be public.
	if (!info.leagueTag.empty() || info.dropAi) return "league or tournament rules";
	if (info.visibility != 0 && info.visibility != 1) return "unlisted room";
	if (!info.saveName.empty()) return "saved game";
	if (room.contentSync) return "content sync";
	return nullptr;
}

inline bool EligibleRoom(const OnlineRoom &room)
{
	return !RoomExclusion(room);
}

inline bool Membership(const OnlineRoom &online, const Room &room, uint64_t me, unsigned &mask, unsigned &owner)
{
	if (!EligibleRoom(online) || !online.info.playing || online.id != room.lobby ||
		online.info.startedMs != static_cast<long long>(room.match) || room.local >= kSeats ||
		!room.roster[room.local] || me != room.roster[room.local]) return false;
	// Steam can change GetLobbyOwner before the new owner publishes hostid.
	// Wait for one consistent snapshot, keeping the original seat numbers.
	unsigned present = 0, host = kSeats;
	for (const auto &m : online.members) {
		if (!m.id) return false;
		unsigned seat = 0;
		while (seat < kSeats && room.roster[seat] != m.id) ++seat;
		if (seat == kSeats || (present & (1u << seat)) ||
			m.owner != (m.id == online.info.owner) || m.me != (seat == room.local)) return false;
		present |= 1u << seat;
		if (m.owner) host = seat;
	}
	if (!(present & (1u << room.local)) || host == kSeats || online.owner != (host == room.local)) return false;
	mask = present;
	owner = host;
	return true;
}
}
