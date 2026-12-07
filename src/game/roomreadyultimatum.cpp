// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/roomreadyultimatum.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

bool LanReadyNotice::Read(uint64_t room, int sender, std::string &line, uint32_t now)
{
	// The server-side CNGameShell constructor assigns native player 0 to the host, independently of the visible seat.
	if (!room || sender != 0) return false;
	if (line == kLanReadyEnd) {
		if (room == room_) room_ = 0;
		line.clear();
		return true;
	}
	constexpr size_t prefix = sizeof(kLanReadyStart) - 1;
	if (line.size() <= prefix || line.compare(0, prefix, kLanReadyStart) != 0) return false;
	line.erase(0, prefix);
	room_ = room;
	deadline_ = now + kRoomReadyUltimatumMs;
	return true;
}

int LanReadyNotice::LeftMs(uint64_t room, uint32_t now) const
{
	const int32_t left = static_cast<int32_t>(deadline_ - now);
	return room && room == room_ && left > 0 ? left : -1;
}

bool RoomReadyUltimatum::Start(uint64_t room, uint32_t now, const std::vector<uint64_t> &unready)
{
	if (!room || room_) return false;
	for (uint64_t id : unready) {
		if (id && std::find(targets_.begin(), targets_.end(), id) == targets_.end()) targets_.push_back(id);
	}
	if (targets_.empty()) return false;
	room_ = room;
	deadline_ = now + kRoomReadyUltimatumMs;
	return true;
}

std::vector<uint64_t> RoomReadyUltimatum::Step(uint64_t room, uint32_t now, const std::vector<uint64_t> &present,
	const std::vector<uint64_t> &unready, bool warningElapsed)
{
	if (!room_) return {};
	if (room != room_) {
		Reset();
		return {};
	}
	targets_.erase(std::remove_if(targets_.begin(), targets_.end(), [&](uint64_t id) {
		return std::find(present.begin(), present.end(), id) == present.end();
	}), targets_.end());
	std::vector<uint64_t> pending;
	for (uint64_t id : targets_) {
		if (std::find(unready.begin(), unready.end(), id) != unready.end()) pending.push_back(id);
	}
	if (!pending.empty() && (LeftMs(now) > 0 || !warningElapsed)) return {};
	Reset();
	return pending;
}

int RoomReadyUltimatum::LeftMs(uint32_t now) const
{
	return room_ ? std::max<int>(0, static_cast<int32_t>(deadline_ - now)) : -1;
}

void RoomReadyUltimatum::Reset()
{
	room_ = 0;
	targets_.clear();
}

uint64_t RoomGuestSessions::Observe(int player, uintptr_t connection)
{
	if (player < 0 || player >= 8) return 0;
	Guest &guest = guests_[player];
	if (!connection) guest = {};
	else if (guest.connection != connection) guest = {connection, ++serial_};
	return guest.session;
}

void RoomGuestSessions::Forget(int player)
{
	if (player >= 0 && player < 8) guests_[player] = {};
}
