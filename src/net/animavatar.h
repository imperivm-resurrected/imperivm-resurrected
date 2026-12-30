// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <memory>
#include <string>

struct OnlineAvatar;

// The picture on show now of a player's animated avatar of Steam; null when they have none or it has not arrived. Asking for it keeps it moving:
// one that nobody paints stops.
std::shared_ptr<const OnlineAvatar> AnimatedAvatar(uint64_t id);

// Whether that is the account of a person: the ones of the computer's players and of the local network are not.
inline bool SteamPersonId(uint64_t id) { return id >> 32 == 0x01100001; }

// Whether Steam's answer names a GIF of its shop ("items/<app>/<40 hex digits>.gif"): it ends up in an address and in the name of a file.
inline bool SteamItemGif(const std::string &item)
{
	const std::string start = "items/", end = ".gif";
	const size_t slash = item.find('/', start.size());
	if (item.compare(0, start.size(), start) != 0 || slash == std::string::npos || slash == start.size() || item.size() != slash + 1 + 40 + end.size()) return false;
	return item.find_first_not_of("0123456789", start.size()) == slash && item.find_first_not_of("0123456789abcdef", slash + 1) == item.size() - end.size() &&
		item.compare(item.size() - end.size(), end.size(), end) == 0;
}
