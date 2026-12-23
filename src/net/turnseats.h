// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "core/leagueseats.h"
#include "net/steamnet.h"
#include "net/turnsession.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace turns {
struct SeatFacts {
	// The room number its address gives; 0 when the game reaches the player some other way than through Steam.
	int number = 0;
	std::string name;
};

// Who sits where, as far as can be told before each player says it. Players on the same local network, or on a VPN that looks like one, reach
// each other straight away, and their address says nothing of who they are in the room: their name does, or being the only one left. False when
// this computer itself is not in the room.
inline bool BindSeats(unsigned mask, unsigned local, const std::array<SeatFacts, kSeats> &seats, const std::vector<OnlineMember> &members,
	std::array<uint64_t, kSeats> &roster)
{
	roster = {};
	uint64_t me = 0;
	std::vector<SeatMember> others;
	for (const auto &m : members) {
		if (!m.id) continue;
		if (m.me) me = m.id;
		else others.push_back({m.id, m.name, m.number});
	}
	if (!me || local >= kSeats || !(mask & (1u << local))) return false;
	roster[local] = me;
	std::vector<uint64_t> taken;
	unsigned open = mask & ~(1u << local);
	const auto sit = [&](unsigned seat, uint64_t id) {
		roster[seat] = id;
		taken.push_back(id);
		open &= ~(1u << seat);
	};
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!(open & (1u << i)) || !seats[i].number) continue;
		if (const uint64_t id = PickSeatSteamId(seats[i].number, "", others, me, taken, {})) sit(i, id);
	}
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!(open & (1u << i))) continue;
		if (const uint64_t id = PickSeatSteamId(0, seats[i].name, others, me, taken, {})) sit(i, id);
	}
	uint64_t last = 0;
	for (const auto &m : others) {
		if (std::find(taken.begin(), taken.end(), m.id) == taken.end()) last = m.id;
	}
	const bool only = !(open & (open - 1)) && others.size() == taken.size() + 1;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (open & (1u << i)) roster[i] = only ? last : Session::Unknown(i);
	}
	return true;
}
}
