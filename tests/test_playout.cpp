// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "core/playout.h"

namespace {
// States every 18 ms of a simulation at 3 ticks a ms, where one in four comes up to 30 ms late; shown every 5 ms.
struct Run {
	double worstStep = 0, leastStep = 1e9, worstLate = 0;
	bool back = false, past = false;
};

Run Play(double rate, double late, unsigned seed)
{
	std::mt19937 random(seed);
	Playout p;
	Run r;
	double next = 0, newest = 0, shown = 0;
	for (double now = 0; now < 5000; now += 5) {
		while (next <= now) {
			newest = rate * now;
			p.Add(now, newest);
			next = now + 18 + (random() % 4 == 0 ? late : 0);
		}
		const double at = p.At(now);
		if (at < shown) r.back = true;
		if (at > newest) r.past = true;
		if (now > 2000) {
			r.worstStep = (std::max)(r.worstStep, (at - shown) / rate);
			r.leastStep = (std::min)(r.leastStep, (at - shown) / rate);
			r.worstLate = (std::max)(r.worstLate, now - at / rate);
		}
		shown = at;
	}
	return r;
}
}

int main()
{
	for (unsigned seed = 1; seed <= 20; seed++) {
		for (const double rate : {1.0, 3.0}) {
			const Run even = Play(rate, 0, seed), uneven = Play(rate, 30, seed);
			CHECK(!even.back && !even.past && !uneven.back && !uneven.past);
			// Each 5 ms on screen move what moves 5 ms, more or less, however its states come.
			CHECK(even.worstStep < 6 && even.leastStep > 4);
			CHECK(uneven.worstStep < 6.5 && uneven.leastStep > 3.5);
			CHECK(even.worstLate < 30);
			CHECK(uneven.worstLate < 72);
		}
	}
	// Paused, the last state shows; going back (a replay), the older one does.
	Playout p;
	double now = 0;
	for (; now < 1000; now += 20) {
		p.Add(now, 3 * now);
		p.At(now);
	}
	const double stop = 3 * now;
	for (; now < 1400; now += 20) p.Add(now, stop);
	CHECK(p.At(now) == stop);
	p.Add(now, 100);
	CHECK(p.At(now) == 100);
	return test::Summary("playout");
}
