// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnqueue.h"

#include <array>
#include <climits>
#include <cstdint>
#include <deque>
#include <map>
#include <string>

namespace {
using namespace turns;

Input Batch(unsigned seat, unsigned sequence)
{
	return {seat, sequence, 1, std::to_string(seat) + '\0' + std::to_string(sequence)};
}

void SessionsAndLimits()
{
	TurnQueue host;
	Receiver client;
	Frame frame;
	CHECK(!host.Due(0));
	CHECK(!host.Submit(Batch(0, 1), 0));
	CHECK(!client.Accept(frame));
	for (unsigned mask : {0u, 1u, 128u, 257u, UINT_MAX}) {
		CHECK(!host.Start(mask, 1, 0));
		CHECK(!client.Start(mask, 1));
	}
	for (unsigned tick : {0u, unsigned(INT_MAX), UINT_MAX}) {
		CHECK(!host.Start(3, tick, 0));
		CHECK(!client.Start(3, tick));
	}
	CHECK(!host.Start(3, 1, UINT64_MAX));
	CHECK(host.Start(3, INT_MAX - 1, 0));
	CHECK(client.Start(3, INT_MAX - 1));
	CHECK(host.Pop(kStepMs, frame));
	CHECK(client.Accept(frame));
	CHECK(!host.Pop(2 * kStepMs, frame));
	CHECK(!client.Accept({unsigned(INT_MAX), {}}));

	CHECK(host.Start(0x81, 9, 0));
	CHECK(client.Start(0x81, 9));
	for (const Input &bad : {Batch(1, 1), Batch(kSeats, 1), Batch(UINT_MAX, 1), Batch(7, 0), Batch(7, 2),
			 Input{7, 1, 0, "x"}, Input{7, 1, kMaxCommands + 1, "x"}, Input{7, 1, 1, ""},
			 Input{7, 1, 1, std::string(kMaxPacket + 1, 'x')}}) {
		CHECK(!host.Submit(bad, 1));
		CHECK(!client.Accept({9, {bad}}));
	}
	const Input limit{7, 1, kMaxCommands, std::string(kMaxPacket, '\0')};
	CHECK(host.Submit(limit, 1));
	CHECK(!host.Submit(limit, 1));
	CHECK(host.Pop(kStepMs, frame));
	CHECK(client.Accept(frame));
	CHECK_EQ(frame.inputs.size(), 1u);
	if (!frame.inputs.empty()) CHECK_EQ(frame.inputs.front().packet, limit.packet);
	CHECK(host.Submit(Batch(7, 2), kStepMs));
	CHECK(host.Start(0x81, 9, 0));
	CHECK(client.Start(0x81, 9));
	CHECK(host.Submit(Batch(7, 1), 0));
	CHECK(host.Pop(kStepMs, frame));
	CHECK(client.Accept(frame));
}

void DeadlinesAndCatchUp()
{
	TurnQueue host;
	Frame frame;
	const uint64_t start = UINT32_MAX - 1u;
	CHECK(host.Start(3, 23, start));
	CHECK(!host.Submit(Batch(0, 1), start - 1));
	CHECK(!host.Pop(start + kStepMs - 1, frame));
	CHECK(host.Submit(Batch(1, 1), start + kStepMs));
	CHECK(host.Submit(Batch(0, 1), start + kStepMs + 1));
	CHECK(!host.Pop(start + kStepMs, frame));
	const uint64_t now = start + 3 * kStepMs;
	for (unsigned i = 0; i < 3; ++i) {
		CHECK(host.Pop(now, frame));
		CHECK_EQ(frame.tick, 23 + i);
		CHECK_EQ(frame.inputs.size(), i < 2 ? 1u : 0u);
		if (!frame.inputs.empty()) CHECK_EQ(frame.inputs[0].seat, 1u - i);
	}
	CHECK(!host.Due(now));
	CHECK(!host.Submit(Batch(1, 2), now - 1));
}

void BurstCannotStarveAnotherSeat()
{
	TurnQueue host;
	Frame frame;
	CHECK(host.Start(3, 1, 0));
	for (unsigned i = 1; i <= kWindow; ++i) CHECK(host.Submit(Batch(0, i), 0));
	CHECK(!host.Submit(Batch(0, kWindow + 1), 0));
	for (unsigned i = 1; i <= kWindow + 1; ++i) {
		CHECK(host.Submit(Batch(1, i), (i - 1) * kStepMs));
		CHECK(host.Pop(i * kStepMs, frame));
		CHECK_EQ(frame.inputs.size(), 2u);
		if (frame.inputs.size() != 2) return;
		for (unsigned seat = 0; seat < 2; ++seat) {
			CHECK_EQ(frame.inputs[seat].seat, seat);
			CHECK_EQ(frame.inputs[seat].sequence, i);
		}
		if (i == 1) CHECK(host.Submit(Batch(0, kWindow + 1), kStepMs));
	}
}

void RejectionIsAtomic()
{
	Receiver client;
	CHECK(client.Start(7, 5));
	CHECK(!client.Accept({6, {}}));
	CHECK(!client.Accept({5, {Batch(0, 1), Batch(0, 2)}}));
	CHECK(!client.Accept({5, {Batch(1, 1), Batch(0, 1)}}));
	CHECK(!client.Accept({5, {Batch(0, 1), Batch(1, 1), Batch(2, 2)}}));
	CHECK_EQ(client.Next(), 5u);
	CHECK(client.Accept({5, {Batch(0, 1), Batch(1, 1), Batch(2, 1)}}));
	CHECK(!client.Accept({5, {}}));
	CHECK(!client.Accept({6, {Batch(0, 2), Batch(2, 1)}}));
	CHECK(client.Accept({6, {Batch(0, 2), Batch(2, 2)}}));
	CHECK(client.Accept({7, {}}));
}

void FourPlayersForThirtyMinutes()
{
	constexpr unsigned turns = 15000;
	constexpr std::array<unsigned, 4> link{15, 15, 15, 250};
	struct Player {
		Receiver client;
		std::deque<Frame> inbound;
		unsigned own = 0;
	};
	std::array<Player, 4> players;
	TurnQueue host;
	CHECK(host.Start(15, 1, 0));
	for (auto &p : players) CHECK(p.client.Start(15, 1));

	// Each player submits as soon as the preceding frame reaches it. Only the
	// host sees the upload arrival time. Four extra deadlines drain the last 500 ms round trip.
	std::multimap<uint64_t, Input> uploads;
	for (unsigned tick = 1; tick <= turns + 4; ++tick) {
		const uint64_t close = tick * kStepMs;
		if (tick <= turns) {
			for (unsigned seat = 0; seat < players.size(); ++seat)
				uploads.emplace(close - kStepMs + 2 * link[seat], Batch(seat, tick));
		}
		while (!uploads.empty() && uploads.begin()->first <= close) {
			CHECK(host.Submit(uploads.begin()->second, uploads.begin()->first));
			uploads.erase(uploads.begin());
		}
		Frame frame;
		CHECK(!host.Due(close - 1));
		CHECK(host.Pop(close, frame));
		CHECK_EQ(frame.tick, tick);
		CHECK_EQ(frame.inputs.size(), (tick <= turns ? 3u : 0u) + (tick > 4 ? 1u : 0u));
		for (const auto &in : frame.inputs) {
			CHECK_EQ(in.sequence, in.seat == 3 ? tick - 4 : tick);
			CHECK_EQ(in.packet, Batch(in.seat, in.sequence).packet);
		}
		for (auto &p : players) p.inbound.push_back(frame);
		for (unsigned seat = 0; seat < players.size(); ++seat) {
			auto &p = players[seat];
			const uint64_t until = tick == turns + 4 ? close + 250 : close;
			while (!p.inbound.empty()) {
				const Frame &f = p.inbound.front();
				const uint64_t arrived = f.tick * kStepMs + link[seat];
				if (arrived > until) break;
				CHECK(p.client.Accept(f));
				for (const auto &in : f.inputs) {
					if (in.seat != seat) continue;
					const uint64_t sent = (in.sequence - 1) * kStepMs + link[seat];
					CHECK_EQ(arrived - sent, seat == 3 ? 600u : 120u);
					++p.own;
				}
				p.inbound.pop_front();
			}
		}
		if (tick > 3 && tick <= turns) CHECK_EQ(players[0].client.Next(), players[3].client.Next() + 2);
	}
	CHECK(uploads.empty());
	for (const auto &p : players) {
		CHECK_EQ(p.client.Next(), turns + 5);
		CHECK_EQ(p.own, turns);
		CHECK(p.inbound.empty());
	}
}
}

int main()
{
	SessionsAndLimits();
	DeadlinesAndCatchUp();
	BurstCannotStarveAnotherSeat();
	RejectionIsAtomic();
	FourPlayersForThirtyMinutes();
	return test::Summary("turnqueue");
}
