// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnsession.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>

namespace {
using namespace turns;

constexpr unsigned kFirst = 20;

Room Seats(unsigned local, unsigned count = 2)
{
	Room r;
	r.lobby = 100;
	r.match = 222333444555ull;
	r.local = local;
	r.host = 0;
	for (unsigned i = 0; i < count; ++i) r.roster[i] = 10000000000ull + i;
	return r;
}

Packet Message(Kind kind, unsigned seat, unsigned count = 2)
{
	const Room r = Seats(seat, count);
	Packet p;
	p.kind = kind;
	p.lobby = r.lobby;
	p.match = r.match;
	p.seat = seat;
	p.mask = (1u << count) - 1;
	p.roster = r.roster;
	return p;
}

SyncSnapshot State(unsigned tick, unsigned seat)
{
	SyncSnapshot s;
	s.tick = static_cast<int32_t>(tick);
	s.clock = tick * 168;
	s.turn = kStepMs;
	s.speed = 1400;
	s.mask = 1u << seat;
	s.delay = 17 + seat;
	for (unsigned i = 0; i < 8; ++i) s.counters[i] = tick * 31 + i;
	return s;
}

Input Batch(unsigned seat, unsigned seq)
{
	return {seat, seq, 2, std::to_string(seat) + '\0' + std::to_string(seq)};
}

struct Delivery {
	uint64_t from;
	unsigned to;
	std::string wire;
};

void AllToAll(unsigned count, unsigned slowLink)
{
	// A virtual clock drives the same Session and encoded messages on each peer.
	// Each direction costs 15 ms, except links to the last player.
	const unsigned slow = count - 1;
	const unsigned late = (2 * slowLink - 1) / kStepMs;
	constexpr unsigned batches = 250;
	const unsigned total = 1 + batches + late;
	std::array<Session, 4> peers;
	std::array<unsigned, 4> consumed{}, own{};
	std::array<uint64_t, 4> previous{};
	std::multimap<uint64_t, Delivery> transit;
	for (unsigned i = 0; i < count; ++i) CHECK(peers[i].Start(Seats(i, count), kFirst, 0));
	for (uint64_t now = 0; now <= total * kStepMs + 4 * slowLink; now += 5) {
		while (!transit.empty() && transit.begin()->first <= now) {
			const auto &d = transit.begin()->second;
			CHECK(peers[d.to].Receive(d.from, d.wire, now));
			if (!peers[d.to].Error().empty()) return;
			transit.erase(transit.begin());
		}
		for (unsigned i = 0; i < count; ++i) {
			Session &peer = peers[i];
			Frame frame;
			if (consumed[i] < total && peer.Next(now, frame)) {
				const unsigned n = consumed[i]++;
				CHECK_EQ(frame.tick, kFirst + n);
				if (!n) CHECK(frame.inputs.empty());
				else CHECK_EQ(now - previous[i], kStepMs);
				previous[i] = now;
				const unsigned expected = (n > 0 && n <= batches ? slow : 0) + (n > late ? 1u : 0u);
				CHECK_EQ(frame.inputs.size(), expected);
				for (const Input &b : frame.inputs) {
					CHECK_EQ(b.sequence, b.seat == slow ? n - late : n);
					CHECK_EQ(b.packet, Batch(b.seat, b.sequence).packet);
					CHECK_EQ(b.commands, 2u);
					if (b.seat == i) ++own[i];
				}
				CHECK(peer.Record(State(frame.tick, i)));
				if (n < batches) CHECK(peer.Submit(Batch(i, n + 1), now));
			}
			if (!peer.Error().empty()) {
				Check(false, peer.Error());
				return;
			}
			for (const auto &wire : peer.TakeOutput()) {
				for (unsigned j = 0; j < count; ++j) {
					if (i == j) continue;
					const unsigned delay = i == slow || j == slow ? slowLink : 15;
					transit.emplace(now + delay, Delivery{Seats(i, count).roster[i], j, wire});
				}
			}
		}
	}
	CHECK(transit.empty());
	for (unsigned i = 0; i < count; ++i) {
		CHECK_EQ(consumed[i], total);
		CHECK_EQ(own[i], batches);
		CHECK_EQ(peers[i].Checked(), total);
		CHECK_EQ(previous[i] - previous[0], i == 0 ? 0u : (i == slow ? slowLink : 15u));
	}
}

void Ready(Session &s, unsigned local = 0, unsigned count = 2)
{
	const auto r = Seats(local, count);
	CHECK(s.Start(r, kFirst, 0));
	CHECK_EQ(s.TakeOutput().size(), 1u);
	for (unsigned i = 0; i < count; ++i) {
		if (i != local) CHECK(s.Receive(r.roster[i], Encode(Message(Kind::Ready, i, count)), 0));
	}
}

void HostFirst(Session &s)
{
	Ready(s);
	Frame f;
	CHECK(!s.Next(kStepMs - 1, f));
	CHECK(s.Next(kStepMs, f));
	CHECK(f.inputs.empty());
	CHECK(s.Record(State(kFirst, 0)));
	CHECK_EQ(s.TakeOutput().size(), 2u);
}

void HandshakeAndScope()
{
	Session s;
	Frame f;
	const auto r = Seats(0);
	CHECK(s.Start(r, kFirst, 0));
	CHECK(s.Receive(0, "noise", 1));
	CHECK(s.Receive(999, "noise", 1));
	CHECK(s.Receive(r.roster[0], "noise", 1));
	Packet old = Message(Kind::Ready, 1);
	--old.match;
	CHECK(s.Receive(r.roster[1], Encode(old), 1));
	CHECK(!s.Next(5000, f));
	CHECK(s.Error().empty());
	CHECK(!s.Next(12001, f));
	CHECK(!s.Error().empty());

	CHECK(s.Start(r, kFirst, 0));
	Packet wrong = Message(Kind::Ready, 1);
	wrong.roster[0] += 2;
	CHECK(!s.Receive(r.roster[1], Encode(wrong), 1));
	CHECK(s.Start(r, kFirst, 0));
	CHECK(!s.Receive(r.roster[1], Encode(Message(Kind::Ready, 1, 3)), 1));
	CHECK(s.Start(r, kFirst, 0));
	CHECK(!s.Receive(r.roster[1], Encode(Message(Kind::Ready, 0)), 1));
	Ready(s);
	CHECK(!s.Receive(r.roster[1], Encode(Message(Kind::Ready, 1)), 1));
	Ready(s);
	CHECK(!s.Receive(r.roster[1], "truncated", 1));
	Ready(s);
	CHECK(s.Error().empty());
	CHECK_EQ(s.Checked(), 0u);
	CHECK(!s.Next(50, f));
	CHECK(!s.Next(49, f));
	CHECK(!s.Error().empty());
}

void FirstFrameAndAuthority()
{
	Session s;
	Ready(s);
	Frame f;
	CHECK(!s.Submit(Batch(0, 1), 0));
	CHECK(s.Next(kStepMs, f));
	CHECK(f.inputs.empty());
	CHECK(s.Record(State(kFirst, 0)));
	CHECK(s.Submit(Batch(0, 1), kStepMs));
	s.Abort("");
	CHECK(!s.Error().empty());
	CHECK(!s.Next(2 * kStepMs, f));

	Ready(s);
	auto early = Message(Kind::Input, 1);
	early.input = Batch(1, 1);
	CHECK(!s.Receive(early.roster[1], Encode(early), 10));
	Ready(s);
	auto premature = Message(Kind::State, 1);
	premature.state = State(kFirst, 1);
	CHECK(!s.Receive(premature.roster[1], Encode(premature), 10));
	CHECK(!s.Error().empty());
	Ready(s, 1);
	auto host = Message(Kind::Frame, 0);
	host.frame = {kFirst, {Batch(0, 1)}};
	CHECK(!s.Receive(host.roster[0], Encode(host), 120));
	Ready(s, 1, 3);
	auto fake = Message(Kind::Frame, 2, 3);
	fake.frame.tick = kFirst;
	CHECK(!s.Receive(fake.roster[2], Encode(fake), 120));
	Ready(s, 1);
	host.frame = {kFirst + 1, {}};
	CHECK(!s.Receive(host.roster[0], Encode(host), 120));
}

void ConfirmDirectInput(bool change)
{
	Session s;
	Ready(s, 1, 3);
	auto r = Seats(1, 3);
	Packet fromHost = Message(Kind::Frame, 0, 3);
	fromHost.frame.tick = kFirst;
	CHECK(s.Receive(r.roster[0], Encode(fromHost), 120));
	Frame f;
	CHECK(s.Next(120, f));
	CHECK(s.Record(State(kFirst, 1)));
	for (unsigned i : {0u, 2u}) {
		auto state = Message(Kind::State, i, 3);
		state.state = State(kFirst, i);
		CHECK(s.Receive(r.roster[i], Encode(state), 150));
	}
	auto direct = Message(Kind::Input, 2, 3);
	direct.input = Batch(2, 1);
	++fromHost.frame.tick;
	fromHost.frame.inputs.push_back(direct.input);
	if (change) fromHost.frame.inputs[0].packet += 'x';
	CHECK(s.Receive(r.roster[0], Encode(fromHost), 240));
	CHECK(!s.Next(240, f));
	CHECK(s.Error().empty());
	CHECK(s.Receive(r.roster[2], Encode(direct), 250));
	CHECK_EQ(s.Next(250, f), !change);
	CHECK_EQ(s.Error().empty(), !change);
	if (!change) {
		CHECK(s.Record(State(kFirst + 1, 1)));
		CHECK(!s.Receive(r.roster[2], Encode(direct), 251));
	}
}

void DivergenceAndAbort()
{
	const auto r = Seats(0);
	Session s;
	HostFirst(s);
	auto state = Message(Kind::State, 1);
	state.state = State(kFirst, 1);
	state.state.counters[0] ^= 1;
	state.state.counters[7] ^= 1;
	CHECK_EQ(state.state.Hash(), State(kFirst, 0).Hash());
	CHECK(!s.Receive(r.roster[1], Encode(state), 140));
	CHECK(s.Error().find("slots") != std::string::npos);
	CHECK(s.Error().find("ai") != std::string::npos);
	CHECK_EQ(s.Checked(), 0u);
	const auto wires = s.TakeOutput();
	CHECK_EQ(wires.size(), 1u);
	if (wires.empty()) return;
	Packet abort;
	CHECK(Decode(wires.front(), abort));
	CHECK(abort.kind == Kind::Abort);
	Session guest;
	Ready(guest, 1);
	CHECK(!guest.Receive(r.roster[0], wires.front(), 170));
	CHECK(!guest.Error().empty());
	HostFirst(s);
	state.state = State(kFirst, 1);
	++state.state.clock;
	CHECK(!s.Receive(r.roster[1], Encode(state), 140));
	CHECK(s.Error().find("clock") != std::string::npos);
}

void SparseRoom()
{
	Room r;
	r.host = r.local = 7;
	r.lobby = 8;
	r.match = 9;
	r.roster[7] = 100;
	r.roster[2] = 101;
	Session host, guest;
	CHECK(host.Start(r, kFirst, 0));
	r.local = 2;
	CHECK(guest.Start(r, kFirst, 0));
	for (const auto &wire : host.TakeOutput()) CHECK(guest.Receive(100, wire, 10));
	for (const auto &wire : guest.TakeOutput()) CHECK(host.Receive(101, wire, 10));
	Frame frame;
	CHECK(host.Next(10 + kStepMs, frame));
	CHECK(host.Record(State(kFirst, 7)));
	for (const auto &wire : host.TakeOutput()) CHECK(guest.Receive(100, wire, 20 + kStepMs));
	CHECK(guest.Next(20 + kStepMs, frame));
	CHECK(guest.Record(State(kFirst, 2)));
	for (const auto &wire : guest.TakeOutput()) CHECK(host.Receive(101, wire, 30 + kStepMs));
	CHECK_EQ(host.Checked(), 1u);
	CHECK_EQ(guest.Checked(), 1u);
	r.roster[2] = r.roster[7];
	CHECK(!guest.Start(r, kFirst, 0));
	r.roster[7] = 0;
	CHECK(!guest.Start(r, kFirst, 0));
}

void MissingMessagesAndBounds()
{
	Session s;
	Frame f;
	Ready(s, 1);
	CHECK(!s.Next(12001, f));
	CHECK(!s.Error().empty());
	HostFirst(s);
	for (unsigned i = 1; i <= kWindow; ++i) CHECK(s.Submit(Batch(0, i), kStepMs));
	CHECK(!s.Submit(Batch(0, kWindow + 1), kStepMs));
	CHECK(!s.Error().empty());
	HostFirst(s);
	for (unsigned i = 1; i <= kWindow; ++i) {
		CHECK(s.Next((i + 1) * kStepMs, f));
		CHECK_EQ(s.Record(State(kFirst + i, 0)), i != kWindow);
	}
	CHECK(!s.Error().empty());
	Ready(s);
	CHECK(s.Next(120, f));
	CHECK(!s.Next(240, f));
	CHECK(!s.Error().empty());
}
}

int main()
{
	AllToAll(2, 15);
	AllToAll(2, 250);
	AllToAll(4, 15);
	AllToAll(4, 250);
	HandshakeAndScope();
	FirstFrameAndAuthority();
	ConfirmDirectInput(false);
	ConfirmDirectInput(true);
	DivergenceAndAbort();
	SparseRoom();
	MissingMessagesAndBounds();
	return test::Summary("turnsession");
}
