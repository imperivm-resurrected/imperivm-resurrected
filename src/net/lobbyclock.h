// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <charconv>
#include <string>

inline long long ParseLobbyTimestamp(const std::string &wire)
{
	long long value = 0;
	const char *end = wire.data() + wire.size();
	const auto result = std::from_chars(wire.data(), end, value);
	return result.ec == std::errc() && result.ptr == end && value > 0 ? value : 0;
}

inline long long LobbyElapsedMs(bool playing, long long startedSeconds, long long startedMs, long long nowMs)
{
	if (!playing || nowMs <= 0) return -1;
	if (startedSeconds > 0) {
		if (startedSeconds > nowMs / 1000) return -1;
		return nowMs - startedSeconds * 1000;
	}
	return startedMs > 0 && startedMs <= nowMs ? nowMs - startedMs : -1;
}
