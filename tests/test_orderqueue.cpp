// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstdint>
#include <vector>

#include "hooks/orderqueue.h"

// The first orders go as the game's own: at once, and each 8 ms after the one before.
static void FewAsTheGame()
{
	uint32_t last = 500;
	for (uint32_t i = 0; i <= 5; i++) CHECK_EQ(OrderWait(last, 1000, 7000 + i), i * 8);
	CHECK_EQ(last, 1040u);
	CHECK_EQ(OrderWait(last, 2000, 9), 0u);
	CHECK_EQ(last, 2000u);
}

// A thousand start within the same moment, and so do they however many times the order is repeated.
static void ManyTogether()
{
	uint32_t last = 0;
	for (int times = 0; times < 10; times++) {
		unsigned at[kOrderSpread] = {}, most = 0;
		for (uint32_t i = 0; i < 1000; i++) {
			const uint32_t wait = OrderWait(last, 5000, 300 + i);
			CHECK(wait < kOrderSpread);
			if (++at[wait] > most) most = at[wait];
		}
		CHECK(most <= 20);
		CHECK(last <= 5000 + kOrderQueue);
	}
}

// A match saved with the game's long queue does not keep anybody waiting for it.
static void OldLongQueue()
{
	uint32_t last = 13000;
	CHECK(OrderWait(last, 5000, 77) < kOrderSpread);
	CHECK_EQ(last, 13000u);
}

static void Door()
{
	CHECK_EQ(DoorEvery(20, 1), 20u);
	CHECK_EQ(DoorEvery(20, 50), 20u);
	CHECK_EQ(DoorEvery(20, 100), 10u);
	CHECK_EQ(DoorEvery(20, 250), 4u);
	CHECK_EQ(DoorEvery(20, 5000), 4u);
	CHECK_EQ(DoorEvery(1000, 60), 833u);
	CHECK_EQ(DoorEvery(0, 1000), 0u);
	CHECK_EQ(DoorEvery(3, 1000), 3u);
	for (uint32_t n = 1; n < 3000; n++) CHECK(DoorEvery(20, n + 1) <= DoorEvery(20, n));
}

// The door does not stand open for want of somebody trying, nor do all of them try each time.
static void DoorTries()
{
	CHECK_EQ(DoorRetry(3, 20, 0, 77), 3u);
	for (uint32_t inside : {51u, 100u, 250u, 1000u, 1500u}) {
		const uint32_t pace = DoorEvery(20, inside);
		std::vector<uint32_t> next(inside);
		for (uint32_t i = 0; i < inside; i++) next[i] = i % kOrderSpread;
		uint32_t opens = 0, left = 0, tries = 0, now = 0;
		for (; left < inside / 2 && now < 60000; now++) {
			for (uint32_t i = 0; i < inside; i++) {
				if (next[i] != now) continue;
				tries++;
				if (now >= opens) {
					opens = now + pace;
					next[i] = UINT32_MAX;
					left++;
				}
				else {
					next[i] = now + DoorRetry(opens - now, pace, inside, 300 + 7 * i);
				}
			}
		}
		CHECK(now <= left * pace * 2);
		CHECK(tries <= left * 20 + inside);
	}
}

int main()
{
	FewAsTheGame();
	ManyTogether();
	OldLongQueue();
	Door();
	DoorTries();
	return test::Summary("orderqueue");
}
