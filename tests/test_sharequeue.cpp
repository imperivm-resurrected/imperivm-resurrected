// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/sharequeue.h"

#include <cstdint>
#include <deque>
#include <vector>

namespace {
struct Packet {
	uint64_t peer;
	unsigned serial;
};
using Queue = steamnet_impl::ShareQueue<Packet>;

void IndependentDestinations()
{
	Queue q;
	constexpr uint64_t a = 1, b = 0x100000001ull;
	std::deque<Packet> posts{{a, 1}, {b, 2}, {a, 3}, {b, 4}, {a, 5}};
	std::vector<unsigned> sent;
	unsigned attempts = 0;
	bool full = true;
	const auto send = [&](const Packet &p) {
		++attempts;
		if (p.peer == a && full) return false;
		sent.push_back(p.serial);
		return true;
	};
	q.Pump(posts, 100, send);
	CHECK(posts.empty());
	CHECK_EQ(attempts, 3u);
	CHECK((sent == std::vector<unsigned>{2, 4}));
	posts.push_back({a, 6});
	q.Pump(posts, 100, send);
	CHECK_EQ(attempts, 3u);
	q.Pump(posts, 101, send);
	CHECK_EQ(attempts, 4u);
	full = false;
	posts.push_back({a, 7});
	q.Pump(posts, 102, send);
	q.Pump(posts, 103, send);
	CHECK((sent == std::vector<unsigned>{2, 4, 1, 3, 5, 6, 7}));
}

void FairRecovery()
{
	Queue q;
	std::deque<Packet> posts;
	for (unsigned i = 1; i <= 3 * Queue::kBurst; ++i) {
		posts.push_back({1, i});
		posts.push_back({2, i});
	}
	q.Pump(posts, 0, [](const Packet &) { return false; });
	unsigned delivered[4]{};
	const auto send = [&](const Packet &p) {
		if (p.peer == 1 && p.serial == 3 && !delivered[2]) return false;
		++delivered[p.peer];
		CHECK_EQ(delivered[p.peer], p.serial);
		return true;
	};
	posts.push_back({3, 1});
	q.Pump(posts, 1, send);
	CHECK_EQ(delivered[1], 2u);
	CHECK_EQ(delivered[2], Queue::kBurst);
	CHECK_EQ(delivered[3], 1u);
	q.Drop(2);
	for (unsigned i = 2; i < 10; ++i) q.Pump(posts, i, send);
	CHECK_EQ(delivered[1], 3 * Queue::kBurst);
	CHECK_EQ(delivered[2], Queue::kBurst);
}

void ExclusionAfterFullWindow()
{
	// The coordinator addresses an exclusion to the old roster, then
	// continues sending only to the remaining seats.
	Queue q;
	std::deque<Packet> posts;
	unsigned sent[4]{};
	bool blocked = true;
	const auto send = [&](const Packet &p) {
		if (p.peer == 1 && blocked) return false;
		++sent[p.peer];
		CHECK_EQ(sent[p.peer], p.serial);
		return true;
	};
	constexpr unsigned exclusion = 129;
	for (unsigned tick = 1; tick <= exclusion + 5; ++tick) {
		if (tick <= exclusion) posts.push_back({1, tick});
		posts.push_back({2, tick});
		posts.push_back({3, tick});
		q.Pump(posts, tick, send);
	}
	CHECK_EQ(sent[1], 0u);
	CHECK_EQ(sent[2], exclusion + 5);
	CHECK_EQ(sent[3], exclusion + 5);
	blocked = false;
	for (unsigned tick = 0; tick <= exclusion / Queue::kBurst; ++tick) q.Pump(posts, 200 + tick, send);
	CHECK_EQ(sent[1], exclusion);
}
}

int main()
{
	IndependentDestinations();
	FairRecovery();
	ExclusionAfterFullWindow();
	return test::Summary("sharequeue");
}
