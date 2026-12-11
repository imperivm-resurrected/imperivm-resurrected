// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <limits>

#include "check.h"
#include "net/lobbyclock.h"

int main()
{
	constexpr long long start = 1800000000;
	constexpr long long startMs = start * 1000 + 250;
	constexpr long long dayMs = 24 * 60 * 60 * 1000;
	CHECK(ParseLobbyTimestamp("1800000000") == start);
	CHECK(ParseLobbyTimestamp("1800000000250") == startMs);
	for (const char *invalid : {"", "0", "-1", "not a time", "1800000000x", "9223372036854775808"}) {
		CHECK(ParseLobbyTimestamp(invalid) == 0);
	}

	CHECK(LobbyElapsedMs(true, start, startMs, start * 1000) == 0);
	CHECK(LobbyElapsedMs(true, start, startMs, start * 1000 + 999) == 999);
	CHECK(LobbyElapsedMs(true, start, startMs, start * 1000 + dayMs * 2 + 7654) == dayMs * 2 + 7654);
	CHECK(LobbyElapsedMs(true, start, 0, startMs + 1000) == 1250);
	CHECK(LobbyElapsedMs(true, 0, startMs, startMs + 1000) == 1000);
	CHECK(LobbyElapsedMs(true, start, startMs + dayMs, startMs) == 250);
	CHECK(LobbyElapsedMs(true, start + 60, startMs, startMs) < 0);
	CHECK(LobbyElapsedMs(false, start, startMs, startMs + 1000) < 0);
	CHECK(LobbyElapsedMs(true, 0, 0, startMs) < 0);
	CHECK(LobbyElapsedMs(true, 0, startMs, 0) < 0);
	CHECK(LobbyElapsedMs(true, 0, startMs, startMs - 1) < 0);
	CHECK(LobbyElapsedMs(true, start + 1, 0, startMs) < 0);
	CHECK(LobbyElapsedMs(true, (std::numeric_limits<long long>::max)(), 0, startMs) < 0);
	return test::Summary("lobbyclock");
}
