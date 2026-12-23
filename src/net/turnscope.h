// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "net/steamnet.h"
#include "net/turnsession.h"

#include <cstdint>

namespace turns {
// The player lobby advertises a different lobby for the broadcast. Viewers join that second lobby and never take a native seat.
inline bool PlayersRoom(const OnlineRoom &room)
{
	return room.id && !room.info.spectate && !room.info.specOnly && room.info.specLobby != room.id;
}

inline bool Membership(const OnlineRoom &online, const Room &room, uint64_t me, unsigned &mask, unsigned &owner)
{
	if (!PlayersRoom(online) || !online.info.playing || online.id != room.lobby ||
		online.info.startedMs != static_cast<long long>(room.match) || room.local >= kSeats ||
		!room.roster[room.local] || me != room.roster[room.local]) return false;
	// Steam can change GetLobbyOwner before the new owner publishes hostid.
	// Wait for one consistent snapshot, keeping the original seat numbers.
	unsigned present = 0, host = kSeats, unknown = 0;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (room.roster[i] && !Session::Known(room.roster[i])) unknown |= 1u << i;
	}
	bool stranger = false, ownerUnknown = false;
	for (const auto &m : online.members) {
		if (!m.id) return false;
		unsigned seat = 0;
		while (seat < kSeats && room.roster[seat] != m.id) ++seat;
		// Whoever is coming back joins the room before the match: not a player of it yet. Nor who has not said yet which seat is theirs.
		if (seat == kSeats && !m.me && (!m.owner || unknown)) {
			stranger = true;
			ownerUnknown |= m.owner;
			continue;
		}
		if (seat == kSeats || (present & (1u << seat)) ||
			m.owner != (m.id == online.info.owner) || m.me != (seat == room.local)) return false;
		present |= 1u << seat;
		if (m.owner) host = seat;
	}
	if (!(present & (1u << room.local)) || (host == kSeats && !ownerUnknown) || online.owner != (host == room.local)) return false;
	mask = present | (stranger ? unknown : 0);
	owner = host;
	return true;
}
}
