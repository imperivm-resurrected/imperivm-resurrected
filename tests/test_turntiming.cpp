// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Liga Steam contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "check.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include "net/turntiming.h"

namespace {

struct Arrival {
	uint32_t stamp;
	uint32_t delay;
};

// The native transport takes the latest delay-adjusted arrival, starting at
// the turn boundary. Its clock and both of its multiplications wrap at 32 bits.
uint32_t Suggest(uint32_t start, uint32_t now, std::initializer_list<Arrival> samples, bool fix)
{
	uint32_t latest = start;
	for (const Arrival &sample : samples) {
		uint32_t time = fix ? NetTurnArrival(start, now, sample.stamp) : sample.stamp;
		time -= sample.delay;
		if (latest - time > time - latest) latest = time;
	}
	return latest - start + 1;
}

uint32_t NextTurn(uint32_t previous, uint32_t maximum, uint32_t longest = 500)
{
	const uint32_t target = maximum * 70 / 100;
	return std::clamp((target * 50 + previous * 50) / 100, 120u, longest);
}

// The game's table and, from its count on, the measured turns.
uint32_t TurnLength(uint32_t tick, uint32_t fixed, uint32_t previous, uint32_t maximum, uint32_t longest)
{
	constexpr uint32_t table[] = {50, 100, 200, 400, 400, 400, 400, 400, 400, 400};
	return tick < fixed ? table[tick] : NextTurn(previous, maximum, longest);
}

// The 4v4 of 2026-12-28: seven computers started with ten turns of the table and one, whose match before had been loaded again, with one.
void CountLeftByTheMatchBefore()
{
	uint32_t seven = 0, one = 0;
	for (uint32_t tick = 0; tick < 2; ++tick) {
		seven = TurnLength(tick, 10, seven, 1, 500);
		one = TurnLength(tick, 1, one, 1, 500);
	}
	CHECK_EQ(seven, 100u);
	CHECK_EQ(one, 120u);
	// After the table, whatever each one measures.
	for (uint32_t measured : {0u, 1u, 610u, 65535u, 2134442594u}) {
		for (uint32_t previous : {120u, 400u}) CHECK_EQ(NextTurn(previous, measured, kNetMaxTurnMs), kNetMinTurnMs);
	}
}

void EarlyPacketsAtHighUptime()
{
	// From a real match of 2026-12-23, ticks 70 and 73. The five bad suggestions independently
	// imply the same initial GetTickCount. Only the first arrival was early at 70.
	constexpr uint32_t base = 2160509187u;
	const std::initializer_list<Arrival> mixed = {{0, 5}, {base + 14547, 5}, {base + 14547, 5}};
	const uint32_t first = Suggest(base + 14531, base + 14641, mixed, false);
	CHECK_EQ(first, 2134443574u);
	CHECK_EQ(NextTurn(120, first), 500u);
	CHECK_EQ(NextTurn(120, first & 0xffffu), 500u);
	const uint32_t corrected = Suggest(base + 14531, base + 14641, mixed, true);
	CHECK_EQ(corrected, 12u);

	const std::initializer_list<Arrival> early = {{0, 0}, {0, 15}, {0, 0}};
	const uint32_t original = Suggest(base + 15516, base + 15906, early, false);
	CHECK_EQ(original, 2134442594u);
	CHECK_EQ(original & 0xffffu, 610u);
	const uint32_t host = NextTurn(143, original);
	const uint32_t peer = NextTurn(143, original & 0xffffu);
	CHECK_EQ(host, 500u);
	CHECK_EQ(peer, 285u);
	CHECK_EQ(host * 1400 / 1000 - peer * 1400 / 1000, 301u);

	const uint32_t fixed = Suggest(base + 15516, base + 15906, early, true);
	CHECK_EQ(fixed, 1u);
	// With the recorded arrivals the next three packets also had no stamp.
	CHECK_EQ(Suggest(base + 15906, base + 16109, {{0, 1}, {0, 0}, {0, 1}}, true), 1u);
	CHECK_EQ(Suggest(base + 16109, base + 16859, {{0, 0}, {0, 13}, {0, 0}}, true), 1u);
	CHECK_EQ(Suggest(base + 16859, base + 17609, {{0, 0}, {0, 0}, {0, 0}}, true), 1u);

	// Ticks 71-73. The missing player's proposals are bounded by the recorded
	// turn sizes and delays. Every compatible value gives the same next turn.
	const uint32_t turn72 = NextTurn(120, std::max({corrected, 11u, 27u, 37u}));
	const uint32_t turn73 = NextTurn(turn72, std::max({43u, 27u, 27u, 38u}));
	const uint32_t turn74 = NextTurn(turn73, std::max({32u, 32u, 17u, 32u}));
	CHECK_EQ(turn72, 120u);
	CHECK_EQ(turn73, 120u);
	CHECK_EQ(turn74, 120u);
	// At tick 74 check even proposals outside the observed bounds.
	for (uint32_t fourth = 0; fourth <= UINT16_MAX; ++fourth) {
		const uint32_t other = std::max({251u, 235u, fourth});
		CHECK_EQ(NextTurn(turn74, std::max(fixed, other)), NextTurn(turn74, std::max(fixed & 0xffffu, other)));
	}
}

void ClockWrapAndWireLimit()
{
	CHECK_EQ(NetTurnArrival(100, 110, 0), 100u);
	CHECK_EQ(NetTurnArrival(100, 110, 105), 105u);
	CHECK_EQ(NetTurnArrival(0x80000000u, 0x80000010u, 0), 0x80000000u);
	CHECK_EQ(NetTurnArrival(0xfffffff0u, 0xfffffffau, 0), 0xfffffff0u);
	CHECK_EQ(NetTurnArrival(0xfffffff0u, 10, 0), 0u);
	CHECK_EQ(Suggest(0xfffffff0u, 10, {{0, 0}, {8, 2}}, true), 23u);
	CHECK_EQ(Suggest(10, 20, {{15, 20}}, true), 1u);
	for (uint32_t start : {0u, 42u, 0x80000000u, 0xfffffff0u}) {
		for (uint32_t elapsed : {1u, 499u, 65533u, 65534u, 65535u, 90000u}) {
			const auto time = start + elapsed;
			const uint32_t suggestion = Suggest(start, time, {{time, 0}}, true);
			CHECK_EQ(suggestion, std::min(elapsed + 1, 65535u));
			CHECK_EQ(suggestion, suggestion & 0xffffu);
		}
	}
}

}

int main()
{
	EarlyPacketsAtHighUptime();
	CountLeftByTheMatchBefore();
	ClockWrapAndWireLimit();
	return test::Summary("turntiming");
}
