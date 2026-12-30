// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "core/leagueseats.h"
#include "net/steamnet.h"
#include "net/turnsession.h"
#include "net/vnet.h"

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

struct SeatAddresses {
	// Seats given their address through Steam, and seats left as they were because nobody in the room fits them.
	unsigned changed = 0, unknown = 0;
};

// The addresses (host order, 0 = nobody) a match of a Steam room starts with: every other player's has to be the one Steam gives them. A guest
// the host saw come from another network arrives with an address the rest cannot reach, and the match would wait for them at every turn.
inline SeatAddresses AddressesThroughSteam(unsigned local, const std::array<std::string, kSeats> &names, const std::vector<OnlineMember> &members,
	std::array<uint32_t, kSeats> &addresses)
{
	SeatAddresses out;
	if (local >= kSeats) return out;
	unsigned mask = 1u << local;
	std::array<SeatFacts, kSeats> seats;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (i == local || !addresses[i]) continue;
		mask |= 1u << i;
		seats[i] = {RoomNumberOfAddress(addresses[i]), names[i]};
	}
	std::array<uint64_t, kSeats> roster{};
	if (!BindSeats(mask, local, seats, members, roster)) return out;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (i == local || !(mask & (1u << i))) continue;
		const auto who = std::find_if(members.begin(), members.end(), [&](const OnlineMember &m) { return m.id == roster[i]; });
		if (who == members.end() || who->number <= 0 || who->number > 0xffff) {
			if (!seats[i].number) out.unknown |= 1u << i;
			continue;
		}
		if (seats[i].number == who->number) continue;
		addresses[i] = VnetRoomAddress(who->number);
		out.changed |= 1u << i;
	}
	return out;
}
}
