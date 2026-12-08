// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstdint>
#include <vector>

#include "game/roomreadyultimatum.h"

namespace {

void OnlyWarnedGuestsStillUnreadyAtTheDeadlineAreRemoved()
{
	RoomReadyUltimatum clock;
	const uint32_t start = 0xfffff000u;
	CHECK(!clock.Start(0, start, {1}));
	CHECK(!clock.Start(7, start, {0}));
	CHECK(clock.Start(7, start, {1, 2, 3, 3}));
	CHECK_EQ(clock.LeftMs(start), 30000);
	CHECK(!clock.Start(7, start + 50, {4}));
	CHECK(clock.Step(7, start + 20000, {1, 2, 3, 4}, {1, 2, 3, 4}).empty());
	CHECK(clock.Step(7, start + 29999, {1, 2, 3, 4}, {2, 3, 4}).empty());
	// Guest 1 had briefly confirmed; guest 3 confirms at the deadline; guest 4 arrived after the warning.
	CHECK(clock.Step(7, start + 30000, {1, 2, 3, 4}, {1, 2, 4}) == std::vector<uint64_t>({1, 2}));
	CHECK_EQ(clock.LeftMs(start + 30000), -1);
	CHECK(clock.Step(7, start + 30001, {1, 2}, {1, 2}).empty());
}

void EndsEarlyWhenConfirmedOrWhenTheRoomChanges()
{
	RoomReadyUltimatum clock;
	CHECK(clock.Start(4, 0, {8, 9}));
	CHECK(clock.Step(4, 100, {8, 9, 10}, {10}).empty());
	CHECK_EQ(clock.LeftMs(100), -1);
	CHECK(clock.Start(4, 200, {11}));
	CHECK(clock.Step(5, 30200, {11}, {11}).empty());
	CHECK_EQ(clock.LeftMs(30200), -1);
	CHECK(clock.Start(5, 30201, {12}));
	CHECK(clock.Step(0, 60201, {12}, {12}).empty());
}

void WaitsForThePublishedWarningBeforeExpelling()
{
	RoomReadyUltimatum clock;
	CHECK(clock.Start(1, 500, {31, 32}));
	CHECK(clock.Step(1, 30500, {31, 32}, {31, 32}, false).empty());
	CHECK_EQ(clock.LeftMs(30500), 0);
	CHECK(clock.Step(1, 31300, {31, 32}, {32}, true) == std::vector<uint64_t>({32}));
	CHECK(clock.Start(1, 32000, {31}));
	CHECK(clock.Step(1, 32500, {31}, {}, false).empty());
	CHECK_EQ(clock.LeftMs(32500), -1);
}

void OnlyTheLanHostsNativePlayerCanAnnounceOrEndTheClock()
{
	LanReadyNotice notice;
	const uint32_t start = 0xfffff000u;
	std::string line = std::string(kLanReadyStart) + "Thirty seconds";
	CHECK(!notice.Read(1, 4, line, start));
	CHECK_EQ(notice.LeftMs(1, start), -1);
	CHECK(notice.Read(1, 0, line, start));
	CHECK(line == "Thirty seconds");
	CHECK_EQ(notice.LeftMs(1, start), 30000);
	CHECK_EQ(notice.LeftMs(2, start), -1);
	CHECK_EQ(notice.LeftMs(1, start + 29999), 1);
	CHECK_EQ(notice.LeftMs(1, start + 30000), -1);
	line = kLanReadyEnd;
	CHECK(!notice.Read(1, 5, line, start + 10));
	CHECK_EQ(notice.LeftMs(1, start + 10), 29990);
	CHECK(notice.Read(1, 0, line, start + 20));
	CHECK(line.empty());
	CHECK_EQ(notice.LeftMs(1, start + 20), -1);
}

void ADisconnectedGuestCannotPassTheDeadlineToAnotherConnection()
{
	RoomReadyUltimatum clock;
	RoomGuestSessions guests;
	const uint64_t old = guests.Observe(3, 1234);
	const uint64_t other = guests.Observe(4, 4321);
	CHECK(old && other && old != other);
	CHECK(clock.Start(1, 0, {old, other}));
	// Same shell player number and allocator address after a disconnect between two frames.
	guests.Forget(3);
	const uint64_t replacement = guests.Observe(3, 1234);
	CHECK(replacement && replacement != old);
	CHECK_EQ(guests.Observe(4, 4321), other);
	CHECK(clock.Step(1, 30000, {replacement, other}, {other, replacement}) == std::vector<uint64_t>({other}));
	CHECK(guests.Observe(3, 4567) != replacement);
	CHECK_EQ(guests.Observe(-1, 4567), 0u);
	CHECK_EQ(guests.Observe(8, 4567), 0u);
	CHECK_EQ(guests.Observe(3, 0), 0u);
}

}

int main()
{
	OnlyWarnedGuestsStillUnreadyAtTheDeadlineAreRemoved();
	EndsEarlyWhenConfirmedOrWhenTheRoomChanges();
	WaitsForThePublishedWarningBeforeExpelling();
	OnlyTheLanHostsNativePlayerCanAnnounceOrEndTheClock();
	ADisconnectedGuestCannotPassTheDeadlineToAnotherConnection();
	return test::Summary("roomreadyultimatum");
}
