// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>

#include "net/turnlag.h"

namespace {
using turns::kSeats;
using turns::LagBoard;
constexpr unsigned kFirst = 20;

// Three players seen from the first one's computer, which looks every 10 ms. arrival(seat, tick) is when that player's word of having run
// the turn gets here.
struct Match {
	LagBoard board;
	std::array<unsigned, kSeats> next{};
	uint64_t now = 1000;
	std::function<uint64_t(unsigned, unsigned)> arrival;

	Match()
	{
		next.fill(kFirst);
		board.Start(kFirst, 0);
	}
	static uint64_t Due(unsigned tick) { return 1000 + uint64_t{tick - kFirst} * turns::kStepMs; }
	void Until(uint64_t end, unsigned mask = 7, uint64_t step = 10)
	{
		for (; now <= end; now += step) {
			for (unsigned i = 0; i < 3; ++i) {
				while ((mask & (1u << i)) && arrival(i, next[i]) <= now) ++next[i];
			}
			board.Note(next, mask, now);
		}
	}
	int Behind(unsigned seat) const { return board.Behind(seat, now); }
};

void PingIsNotLag()
{
	Match m;
	CHECK_EQ(m.Behind(0), -1);
	m.arrival = [](unsigned seat, unsigned tick) { return Match::Due(tick) + (seat == 1 ? 40 : seat == 2 ? 300 : 0); };
	m.Until(20000);
	CHECK_EQ(m.Behind(0), 0);
	CHECK(m.Behind(1) <= 10);
	CHECK(m.Behind(2) <= 10);
	CHECK_EQ(m.Behind(5), -1);
	CHECK_EQ(m.Behind(kSeats), -1);
}

void SlowPlayerFallsBehindAndCatchesUp()
{
	Match m;
	// The third one's computer loses 1 ms in 10 from the 100th turn to the 200th, and is up to date again from the 260th.
	m.arrival = [](unsigned seat, unsigned tick) {
		uint64_t at = Match::Due(tick) + (seat ? 60 : 0);
		if (seat == 2 && tick >= 100) at += tick < 200 ? (tick - 100) * 12 : tick < 260 ? 1200 - (tick - 200) * 20 : 0;
		return at;
	};
	m.Until(Match::Due(150));
	CHECK(m.Behind(2) >= 500 && m.Behind(2) <= 700);
	CHECK(m.Behind(1) <= 10);
	m.Until(Match::Due(199));
	CHECK(m.Behind(2) >= 1000 && m.Behind(2) <= 1250);
	m.Until(Match::Due(300));
	CHECK(m.Behind(2) <= 10);
}

void SilenceGrows()
{
	Match m;
	m.arrival = [](unsigned seat, unsigned tick) { return seat == 1 && tick >= 60 ? ~uint64_t{0} : Match::Due(tick) + (seat ? 50 : 0); };
	m.Until(Match::Due(60) + 2000);
	CHECK(m.Behind(1) >= 1900 && m.Behind(1) <= 2050);
	CHECK(m.Behind(2) <= 10);
	// Longer than the turns it keeps: still a figure, and no less than what they cover.
	m.Until(Match::Due(60) + 45000);
	CHECK(m.Behind(1) >= 30000);
	// Out of the match, it says nothing of the others.
	m.Until(Match::Due(60) + 46000, 5);
	CHECK(m.Behind(2) <= 10);
}

void ThisComputerBehind()
{
	Match m;
	m.arrival = [](unsigned seat, unsigned tick) { return Match::Due(tick) + (seat ? 0 : tick >= 80 ? 700 : 20); };
	m.Until(Match::Due(120));
	CHECK(m.Behind(0) >= 660 && m.Behind(0) <= 720);
	CHECK(m.Behind(1) <= 10);
}

// After standing still, what everybody said meanwhile comes at once: it must not pass for the way their words take.
void StandingStillDoesNotCount()
{
	Match m;
	m.arrival = [](unsigned seat, unsigned tick) { return Match::Due(tick) + (seat == 2 ? 200 : seat ? 30 : 0); };
	m.Until(Match::Due(60));
	m.now += 3000;
	m.Until(m.now + 5000);
	CHECK(m.Behind(1) <= 10);
	CHECK(m.Behind(2) <= 10);
	// The match went on 3 s without this one, which catches up at once.
	Match own;
	own.arrival = [](unsigned seat, unsigned tick) {
		const uint64_t due = Match::Due(tick), back = Match::Due(60) + 3000;
		return seat ? due + 30 : due > Match::Due(60) && due < back ? back + 100 : due;
	};
	own.Until(Match::Due(60));
	own.now += 3000;
	own.Until(own.now + 500);
	CHECK(own.Behind(0) >= 2500 && own.Behind(0) <= 3200);
	CHECK(own.Behind(1) <= 30);
	own.Until(own.now + 4000);
	CHECK(own.Behind(0) <= 10);
	CHECK(own.Behind(1) <= 10);
}

void PeakLastsSeconds()
{
	Match m;
	m.arrival = [](unsigned seat, unsigned tick) { return Match::Due(tick) + (seat ? 40 : 0) + (seat == 1 && tick == 80 ? 400 : 0); };
	m.Until(Match::Due(84) + 10);
	CHECK(m.Behind(1) >= 380 && m.Behind(1) <= 420);
	m.Until(Match::Due(84) + 2000);
	CHECK(m.Behind(1) >= 380);
	m.Until(Match::Due(84) + 4000);
	CHECK(m.Behind(1) <= 10);
}
}

int main()
{
	PingIsNotLag();
	SlowPlayerFallsBehindAndCatchesUp();
	SilenceGrows();
	ThisComputerBehind();
	StandingStillDoesNotCount();
	PeakLastsSeconds();
	return test::Summary("turnlag");
}
