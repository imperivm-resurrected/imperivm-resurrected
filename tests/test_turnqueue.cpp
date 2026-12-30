// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnqueue.h"
#include "net/turnrender.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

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
			 Input{7, 1, 0, std::string(11, '\0')}, Input{7, 1, kMaxCommands + 1, "x"}, Input{7, 1, 1, ""},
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
	unsigned ran = 0;
	for (unsigned i = 1; i <= kWindow / kMaxBatches; ++i) {
		CHECK(host.Submit(Batch(1, i), (i - 1) * kStepMs));
		CHECK(host.Pop(i * kStepMs, frame));
		CHECK_EQ(frame.inputs.size(), kMaxBatches + 1);
		if (frame.inputs.size() != kMaxBatches + 1) return;
		for (unsigned n = 0; n < kMaxBatches; ++n) {
			CHECK_EQ(frame.inputs[n].seat, 0u);
			CHECK_EQ(frame.inputs[n].sequence, ++ran);
		}
		CHECK_EQ(frame.inputs.back().seat, 1u);
		CHECK_EQ(frame.inputs.back().sequence, i);
	}
	CHECK_EQ(ran, kWindow);
}

// A player's orders of one turn run together, whatever sent them there at once, and no more than one batch may carry.
void ATurnTakesAllThatArrived()
{
	TurnQueue host;
	Receiver client;
	Frame frame;
	const Input ask{0, 4, 0, std::string(6, '\0') + '\1' + "xx"}, again{0, 5, 0, ask.packet};
	CHECK(host.Start(3, 1, 0));
	CHECK(client.Start(3, 1));
	for (unsigned i = 1; i <= 3; ++i) CHECK(host.Submit(Batch(0, i), i * 30));
	CHECK(host.Submit(Batch(1, 1), 100));
	CHECK(host.Submit(ask, 110));
	CHECK(host.Submit(again, 110));
	CHECK(host.Submit(Batch(0, 6), kStepMs, 1));
	CHECK(host.Pop(kStepMs, frame));
	CHECK(client.Accept(frame));
	CHECK_EQ(frame.inputs.size(), 5u);
	CHECK(host.Pop(2 * kStepMs, frame));
	CHECK(client.Accept(frame));
	CHECK_EQ(frame.inputs.size(), 2u);

	const auto big = [](unsigned sequence, unsigned commands, unsigned bytes) { return Input{1, sequence, commands, std::string(bytes, 'x')}; };
	CHECK(host.Submit(big(2, kMaxCommands - 1, 9), 2 * kStepMs));
	CHECK(host.Submit(big(3, 2, 9), 2 * kStepMs));
	CHECK(host.Submit(big(4, 1, kMaxPacket - 8), 2 * kStepMs));
	for (unsigned i = 2; i <= 4; ++i) {
		CHECK(host.Pop((i + 1) * kStepMs, frame));
		CHECK(client.Accept(frame));
		CHECK_EQ(frame.inputs.size(), 1u);
		if (!frame.inputs.empty()) CHECK_EQ(frame.inputs[0].sequence, i);
	}
	CHECK(!InOrder({big(1, kMaxCommands, 9), big(2, 1, 9)}));
	CHECK(!InOrder({big(1, 1, kMaxPacket), big(2, 1, 9)}));
	CHECK(!InOrder({ask, again}));
	CHECK(!InOrder({Batch(0, 1), Batch(0, 3)}));
	std::vector<Input> many;
	for (unsigned i = 1; i <= kMaxBatches; ++i) many.push_back(Batch(2, i));
	CHECK(InOrder(many));
	many.push_back(Batch(2, kMaxBatches + 1));
	CHECK(!InOrder(many));
}

void RejectionIsAtomic()
{
	Receiver client;
	CHECK(client.Start(7, 5));
	CHECK(!client.Accept({6, {}}));
	CHECK(!client.Accept({5, {Batch(0, 1), Batch(0, 1)}}));
	CHECK(!client.Accept({5, {Batch(0, 2), Batch(0, 1)}}));
	CHECK(!client.Accept({5, {Batch(0, 1), Batch(1, 1), Batch(0, 2)}}));
	CHECK(!client.Accept({5, {Batch(1, 1), Batch(0, 1)}}));
	CHECK(!client.Accept({5, {Batch(0, 1), Batch(1, 1), Batch(2, 2)}}));
	CHECK_EQ(client.Next(), 5u);
	CHECK(client.Accept({5, {Batch(0, 1), Batch(1, 1), Batch(2, 1)}}));
	CHECK(!client.Accept({5, {}}));
	CHECK(!client.Accept({6, {Batch(0, 2), Batch(2, 1)}}));
	CHECK(client.Accept({6, {Batch(0, 2), Batch(2, 2)}}));
	CHECK(client.Accept({7, {}}));
}

// The game's own clock (CVXGameTimer) at 60 frames per second, with turns that come a while after they are made: the units may hardly ever
// stand still between two turns, nor play far behind them.
void UnitsKeepOnePace()
{
	struct Link {
		unsigned delay, varies;
	};
	for (const Link link : {Link{0, 0}, Link{20, 5}, Link{50, 10}, Link{100, 40}}) {
		unsigned clock = 0, from = 0, until = kStepMs, read = 0, turn = 0, seed = 7, last = 0;
		unsigned frames = 0, still = 0, behind = 0, turns = 0;
		bool waited = false;
		std::deque<unsigned> arrivals;
		for (unsigned i = 1; i <= 700; ++i) {
			seed = seed * 16807u % 2147483647u;
			last = (std::max)(last, i * kStepMs + 7 + link.delay + seed % (link.varies + 1));
			arrivals.push_back(last);
		}
		for (unsigned now = 17; turn < 600; now += 17) {
			const unsigned before = clock;
			clock = (std::min)({now, clock + (std::min)(200u, (now - read) * 120 / 100), until});
			read = now;
			if (turn > 50) {
				++frames;
				if (clock - before < 4) ++still;
			}
			if (until > clock) continue;
			if (arrivals.front() > now) {
				waited = true;
				continue;
			}
			if (turn++ > 50) {
				behind += now - arrivals.front();
				++turns;
			}
			arrivals.pop_front();
			from = until;
			until = from + kStepMs;
			const unsigned queued = !arrivals.empty() && arrivals.front() <= now;
			const LocalWindow window{clock, from, until, 0};
			if (const unsigned late = waited ? window.Late(now, queued, false) : 0) {
				clock += late;
				from += late;
				until += late;
			}
			waited = false;
		}
		CHECK(still * 100 < frames * 6);
		CHECK(behind < turns * 60);
	}
	CHECK_EQ((LocalWindow{100, 100, 220, 0}.Late(130, 0, false)), 30u);
	CHECK_EQ((LocalWindow{100, 100, 220, 0}.Late(130, 1, false)), 0u);
	CHECK_EQ((LocalWindow{100, 100, 220, 0}.Late(130, 0, true)), 0u);
	CHECK_EQ((LocalWindow{90, 100, 220, 0}.Late(130, 0, false)), 0u);
	CHECK_EQ((LocalWindow{100, 100, 220, 0}.Late(5000, 0, false)), 0u);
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
	ATurnTakesAllThatArrived();
	RejectionIsAtomic();
	FourPlayersForThirtyMinutes();
	UnitsKeepOnePace();
	return test::Summary("turnqueue");
}
