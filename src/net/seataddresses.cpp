// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/seataddresses.h"

#include <array>
#include <cstdint>
#include <string>

#include "core/leagueseats.h"
#include "core/log.h"
#include "game/gamelayout.h"
#include "net/steamnet.h"
#include "net/turnseats.h"

namespace {
constexpr size_t kLocalSeat = 0xd74, kAddresses = 0xdc8;
constexpr size_t kEntryName = 0x3c;
}

void SeatAddressesFix(char *settings)
{
	const OnlineRoom room = SteamCurrentRoom();
	if (!settings || !room.id) return;
	const unsigned local = Field<unsigned>(settings, kLocalSeat);
	std::array<uint32_t, turns::kSeats> addresses{};
	std::array<std::string, turns::kSeats> names;
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		addresses[i] = Field<uint32_t>(settings, kAddresses + 4 * i);
		if (addresses[i]) names[i] = layout::StringValue(layout::SettingsEntry(settings, static_cast<int>(i)) + kEntryName, 128);
	}
	const auto before = addresses;
	const auto result = turns::AddressesThroughSteam(local, names, room.members, addresses);
	unsigned others = 0;
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (i == local || !before[i]) continue;
		others |= 1u << i;
		const unsigned seat = 1u << i;
		if (result.changed & seat) {
			LogW("net", "match addresses: %s (seat %u) came from %u.%u.%u.%u and not through Steam; using their number in the room, %d", names[i].c_str(), i,
				before[i] >> 24, (before[i] >> 16) & 255, (before[i] >> 8) & 255, before[i] & 255, RoomNumberOfAddress(addresses[i]));
			At<uint32_t>(settings, kAddresses + 4 * i) = addresses[i];
		}
		else if (result.unknown & seat) {
			LogW("net", "match addresses: %s (seat %u) came from %u.%u.%u.%u and nobody in the room fits them; the match may wait for them", names[i].c_str(), i,
				before[i] >> 24, (before[i] >> 16) & 255, (before[i] >> 8) & 255, before[i] & 255);
		}
	}
	if (!(result.changed | result.unknown)) LogI("net", "match addresses: all through Steam (seat %u, others %u)", local, others);
}
