// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

constexpr int kRoomReadyUltimatumMs = 30000;

inline constexpr char kLanReadyStart[] = "[IR Ready] ";
inline constexpr char kLanReadyEnd[] = "[IR Ready end]";

class LanReadyNotice {
public:
	// Removes the wire prefix from an announcement so its translated text remains readable in chat.
	bool Read(uint64_t room, int sender, std::string &line, uint32_t now);
	int LeftMs(uint64_t room, uint32_t now) const;

private:
	uint64_t room_ = 0;
	uint32_t deadline_ = 0;
};

class RoomReadyUltimatum {
public:
	bool Start(uint64_t room, uint32_t now, const std::vector<uint64_t> &unready);
	std::vector<uint64_t> Step(uint64_t room, uint32_t now, const std::vector<uint64_t> &present,
		const std::vector<uint64_t> &unready, bool warningElapsed = true);
	int LeftMs(uint32_t now) const;
	void Reset();

private:
	uint64_t room_ = 0;
	uint32_t deadline_ = 0;
	std::vector<uint64_t> targets_;
};

// The shell can reuse both its player number and the connection's address after a disconnect.
class RoomGuestSessions {
public:
	uint64_t Observe(int player, uintptr_t connection);
	void Forget(int player);

private:
	struct Guest {
		uintptr_t connection = 0;
		uint64_t session = 0;
	};
	Guest guests_[8] = {};
	uint64_t serial_ = 0;
};
