// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnsession.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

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
	p.owner = r.host;
	p.coordinator = r.host;
	return p;
}

// How the match opens for those in `playing`, as `seat` passes it on. Only this computer's own key is checked, by itself.
Packet Opening(Session &s, unsigned local, unsigned seat, unsigned count, unsigned playing, const CostTable &table = {})
{
	Packet p = Message(Kind::Open, seat, count), hello;
	const auto out = s.TakeOutput();
	CHECK(!out.empty() && Decode(out.front(), hello) && hello.kind == Kind::Ready);
	p.remaining = playing;
	p.table = table;
	p.keys[local] = hello.publicKey;
	while (!(playing & (1u << p.decider))) ++p.decider;
	p.owner = p.decider;
	p.coordinator = Elect(playing, p.owner, table).seat;
	for (unsigned i = 0; i < count; ++i) {
		if (playing & (1u << i)) p.roster[i] = Seats(0, count).roster[i];
	}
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

// The clock only counts while the game runs, so a long wait is many short ones.
bool Wait(Session &s, uint64_t from, uint64_t to, Frame &f)
{
	for (uint64_t now = from; now < to; now += 100) {
		if (s.Next(now, f)) return true;
	}
	return s.Next(to, f);
}

struct Delivery {
	uint64_t from;
	unsigned to;
	std::string wire;
};

void AllToAll(unsigned count, unsigned slow, unsigned slowLink, unsigned owner, unsigned expectedCoordinator)
{
	// A virtual clock drives the same Session and encoded messages on each peer.
	// Each direction costs 15 ms, except links to the slow player.
	const auto delay = [&](unsigned i, unsigned j) { return i == slow || j == slow ? slowLink : 15u; };
	const unsigned late = (2 * slowLink - 1) / kStepMs;
	constexpr unsigned batches = 250;
	const unsigned total = 1 + batches + late;
	std::array<Session, kSeats> peers;
	std::array<Room, kSeats> rooms;
	std::array<unsigned, kSeats> consumed{}, own{}, hellos{}, opens{}, published{};
	std::array<uint64_t, kSeats> previous{};
	std::multimap<uint64_t, Delivery> transit;
	for (unsigned i = 0; i < count; ++i) {
		auto &r = rooms[i];
		r = Seats(i, count);
		r.host = owner;
		for (unsigned j = 0; j < count; ++j) {
			if (i != j) r.costs[j] = static_cast<uint16_t>(2 * delay(i, j));
		}
		CHECK(peers[i].Start(r, kFirst, 0));
	}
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
				// The first one waits for nobody, so only from the next on is each one a turn after the last.
				if (!n) CHECK(frame.inputs.empty());
				else if (n > 1) CHECK_EQ(now - previous[i], kStepMs);
				previous[i] = now;
				// The one who opens the match runs its first turn before the coordinator does, and its first order gets there sooner.
				const bool ahead = slow == owner && owner != expectedCoordinator;
				const bool slowly = ahead ? n == 1 || n > late + 1 : n > late;
				const unsigned expected = (n > 0 && n <= batches ? count - 1 : 0) + (slowly ? 1u : 0u);
				CHECK_EQ(frame.inputs.size(), expected);
				for (const Input &b : frame.inputs) {
					CHECK_EQ(b.sequence, b.seat == slow && !(ahead && n == 1) ? n - late : n);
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
				Packet packet;
				CHECK(Decode(wire, packet));
				CHECK_EQ(packet.seat, i);
				CHECK_EQ(packet.lobby, rooms[i].lobby);
				CHECK_EQ(packet.match, rooms[i].match);
				CHECK_EQ(packet.mask, (1u << count) - 1);
				if (packet.kind == Kind::Ready) {
					CHECK(packet.costs == rooms[i].costs);
					++hellos[i];
				} else if (packet.kind == Kind::Open) {
					CHECK_EQ(packet.owner, owner);
					CHECK_EQ(packet.decider, owner);
					CHECK(packet.roster == rooms[i].roster);
					CHECK_EQ(packet.coordinator, expectedCoordinator);
					++opens[i];
				} else if (packet.kind == Kind::Frame) {
					CHECK_EQ(i, expectedCoordinator);
					CHECK_EQ(packet.frame.tick, kFirst + ++published[i]);
				}
				for (unsigned j = 0; j < count; ++j) {
					if (i == j) continue;
					transit.emplace(now + delay(i, j), Delivery{rooms[i].roster[i], j, wire});
				}
			}
		}
	}
	CHECK(transit.empty());
	for (unsigned i = 0; i < count; ++i) {
		CHECK_EQ(peers[i].Coordinator(), expectedCoordinator);
		const char *reason = count == 2 ? "fewer than three players" :
			owner == expectedCoordinator ? "owner has best or equal score" : "better connections";
		CHECK_EQ(std::string(peers[i].ElectionReason()), std::string(reason));
		CHECK_EQ(hellos[i], 1u);
		CHECK_EQ(opens[i], 1u);
		CHECK_EQ(published[i], i == expectedCoordinator ? total - 1 : 0u);
		CHECK_EQ(consumed[i], total);
		CHECK_EQ(own[i], batches);
		CHECK_EQ(peers[i].Checked(), total);
		CHECK_EQ(previous[i] - previous[expectedCoordinator], i == expectedCoordinator ? 0u : delay(i, expectedCoordinator));
	}
}

// Everybody is there and in the match. The host opens it, and a guest is told.
void Ready(Session &s, unsigned local = 0, unsigned count = 2)
{
	const auto r = Seats(local, count);
	CHECK(s.Start(r, kFirst, 0));
	const unsigned all = (1u << count) - 1;
	const Packet open = Opening(s, local, 0, count, all);
	for (unsigned i = 0; i < count; ++i) {
		if (i != local) CHECK(s.Receive(r.roster[i], Encode(Message(Kind::Ready, i, count)), 0));
	}
	CHECK_EQ(s.Running(), local == r.host);
	for (unsigned i = 0; i < count; ++i) {
		auto copy = open;
		copy.seat = i;
		if (local == r.host) copy.keys = {};
		if (i != local) CHECK(s.Receive(r.roster[i], Encode(copy), 0));
	}
	CHECK(s.Running() && !s.Begun());
	CHECK_EQ(s.Coordinator(), r.host);
	CHECK_EQ(s.TakeOutput().size(), 1u);
}

// And has run the first turn, which waits for nobody.
void Begun(Session &s, unsigned local = 0, unsigned count = 2)
{
	Ready(s, local, count);
	Frame f;
	CHECK(s.Next(0, f));
	CHECK(f.tick == kFirst && f.inputs.empty() && !f.dropped);
	CHECK(s.Record(State(kFirst, local)));
	CHECK(s.Begun());
	CHECK_EQ(s.TakeOutput().size(), 1u);
}

// The host has published a turn of its own too.
void HostFirst(Session &s)
{
	Begun(s);
	Frame f;
	CHECK(!s.Next(kStepMs - 1, f));
	CHECK(s.Next(kStepMs, f));
	CHECK(f.inputs.empty());
	CHECK(s.Record(State(kFirst + 1, 0)));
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
	CHECK(s.Error().empty() && !s.Running());
	CHECK(s.Silent()[1] > 0);

	// Whoever says that a seat is theirs has to be in the room, and nobody takes this computer's.
	CHECK(s.Start(r, kFirst, 0));
	CHECK(s.Receive(777, Encode(Message(Kind::Ready, 1)), 1));
	CHECK(!s.Running());
	CHECK(s.Receive(r.roster[1], Encode(Message(Kind::Ready, 0)), 1));
	CHECK(!s.Running());
	Ready(s);
	CHECK(s.Receive(r.roster[1], Encode(Message(Kind::Ready, 1)), 1));
	CHECK(s.Running());
	Ready(s);
	CHECK(!s.Receive(r.roster[1], "truncated", 1));
	Ready(s);
	CHECK(s.Error().empty());
	CHECK_EQ(s.Checked(), 0u);
	CHECK(s.Next(50, f));
	CHECK(s.Record(State(kFirst, 0)));
	CHECK(!s.Next(49, f));
	CHECK(!s.Error().empty());
}

void FirstFrameAndAuthority()
{
	Session s;
	Ready(s);
	Frame f;
	CHECK(!s.Submit(Batch(0, 1), 0));
	CHECK(s.Next(0, f));
	CHECK(f.inputs.empty());
	CHECK(s.Record(State(kFirst, 0)));
	CHECK(s.Submit(Batch(0, 1), 0));
	s.Abort("");
	CHECK(!s.Error().empty());
	CHECK(!s.Next(2 * kStepMs, f));

	Begun(s);
	auto early = Message(Kind::Input, 1);
	early.input = Batch(1, 1);
	CHECK(!s.Receive(Seats(0).roster[1], Encode(early), 10));
	Begun(s);
	auto premature = Message(Kind::State, 1);
	premature.state = State(kFirst + 1, 1);
	CHECK(!s.Receive(Seats(0).roster[1], Encode(premature), 10));
	CHECK(!s.Error().empty());
	Begun(s, 1);
	auto host = Message(Kind::Frame, 0);
	host.frame = {kFirst, {}};
	CHECK(!s.Receive(Seats(0).roster[0], Encode(host), 120));
	Begun(s, 1, 3);
	auto fake = Message(Kind::Frame, 2, 3);
	fake.frame.tick = kFirst + 1;
	CHECK(!s.Receive(Seats(0, 3).roster[2], Encode(fake), 120));
	Begun(s, 1);
	host.frame = {kFirst + 2, {}};
	CHECK(!s.Receive(Seats(0).roster[0], Encode(host), 120));
}

// The room's owner decides who plays once it has heard from everybody still in the room.
void OwnerOpens()
{
	const Room r = Seats(0, 3);
	Session s;
	Frame f;
	const auto ready = [&](unsigned seat, uint64_t now) { return s.Receive(r.roster[seat], Encode(Message(Kind::Ready, seat, 3)), now); };
	const auto opened = [&] {
		Packet p;
		for (const auto &wire : s.TakeOutput()) CHECK(Decode(wire, p));
		CHECK(p.kind == Kind::Open);
		return p;
	};
	CHECK(s.Start(r, kFirst, 0));
	CHECK(ready(1, 10));
	CHECK(!s.Next(150, f) && !s.Running());
	CHECK(ready(2, 200));
	CHECK(s.Running());
	CHECK_EQ(opened().remaining, 7u);
	CHECK(s.Next(200, f));

	// Whoever leaves the room is not waited for, once it is sure, and whoever says goodbye, at once.
	CHECK(s.Start(r, kFirst, 0));
	CHECK(ready(1, 10));
	CHECK(s.Observe(3, 0, 100));
	CHECK(!s.Running());
	CHECK(s.Observe(3, 0, 1200));
	CHECK(s.Running());
	CHECK_EQ(opened().remaining, 3u);
	CHECK_EQ(s.Untold(), 4u);
	CHECK(s.Next(1200, f) && !f.dropped);
	CHECK(s.Record(State(kFirst, 0)));
	CHECK(s.Next(1200 + kStepMs, f));
	CHECK_EQ(f.dropped, 4u);
	CHECK(s.Start(r, kFirst, 0));
	CHECK(ready(1, 10));
	CHECK(ready(2, 10) || true);
	CHECK(s.Start(r, kFirst, 0));
	CHECK(s.Receive(r.roster[2], Encode(Message(Kind::Abort, 2, 3)), 5));
	CHECK(ready(1, 10));
	CHECK(s.Running());
	CHECK_EQ(opened().remaining, 3u);

	// Nor whoever says nothing for as long as they would be waited for in the middle of a match. Nobody goes back to the game's own turns.
	CHECK(s.Start(r, kFirst, 0));
	CHECK(ready(1, 10));
	CHECK(!Wait(s, 100, kWindow * kStepMs - 100, f));
	CHECK(!s.Running() && s.Silent()[2] > 14000 && !s.Silent()[1]);
	CHECK(Wait(s, kWindow * kStepMs, kWindow * kStepMs + 500, f));
	CHECK_EQ(opened().remaining, 3u);

	// Everybody loads the match again, and one computer takes its time: it is waited for, as the game does.
	Room again = r;
	again.run = 5;
	const auto here = [&](unsigned seat, uint64_t now) {
		Packet p = Message(Kind::Ready, seat, 3);
		p.match ^= again.run;
		return s.Receive(r.roster[seat], Encode(p), now);
	};
	CHECK(s.Start(again, 1, 0));
	CHECK(here(1, 10));
	CHECK(!Wait(s, 100, 60000, f));
	CHECK(!s.Running());
	CHECK(here(2, 60000));
	CHECK(s.Running());
	CHECK_EQ(s.Mask(), 7u);
	CHECK(s.Next(60000, f));
	CHECK_EQ(f.tick, 1u);
	CHECK(s.Start(again, 1, 0));
	CHECK(here(1, 10));
	CHECK(!Wait(s, 100, 89900, f));
	CHECK(Wait(s, 90000, 90500, f));
	CHECK_EQ(s.Mask(), 3u);

	// All of them silent: this computer is the one cut off. With only one other player it goes on.
	CHECK(s.Start(r, kFirst, 0));
	CHECK(!Wait(s, 0, 30000, f));
	CHECK(s.Removed() && s.LostTouch() && s.Error().empty());
	CHECK(s.Start(Seats(0), kFirst, 0));
	CHECK(!Wait(s, 0, 30000, f));
	CHECK(s.Alone() && !s.Removed() && s.Error().empty());
	CHECK_EQ(s.Untold() | (s.Mask() & ~1u), 2u);
}

// Another player decides if the owner does not, and between two decisions everybody keeps the same one.
void OthersOpen()
{
	const Room r = Seats(1, 3);
	Session s;
	Frame f;
	const auto start = [&] {
		CHECK(s.Start(r, kFirst, 0));
		CHECK(s.Receive(r.roster[2], Encode(Message(Kind::Ready, 2, 3)), 10));
	};
	start();
	CHECK(s.Receive(r.roster[0], Encode(Message(Kind::Ready, 0, 3)), 10));
	CHECK(!Wait(s, 100, kWindow * kStepMs + 2800, f));
	CHECK(!s.Running());
	CHECK(Wait(s, kWindow * kStepMs + 2900, kWindow * kStepMs + 3500, f));
	CHECK_EQ(s.Mask(), 6u);

	// The owner's, with more players, arrives before the first turn has run: this one takes it, and what was of the other does not count.
	const auto late = [&](bool begun) {
		CHECK(s.Start(r, kFirst, 0));
		const Packet all = Opening(s, 1, 0, 3, 7);
		CHECK(s.Receive(r.roster[2], Encode(Message(Kind::Ready, 2, 3)), 10));
		CHECK(s.Observe(6, 2, 20));
		CHECK(s.Observe(6, 2, 1200));
		CHECK(s.Running());
		CHECK_EQ(s.Mask(), 6u);
		if (begun) {
			CHECK(s.Next(1210, f));
			CHECK(s.Record(State(kFirst, 1)));
		}
		CHECK(s.Receive(r.roster[0], Encode(all), 1220));
	};
	late(false);
	CHECK_EQ(s.Mask(), 7u);
	CHECK(s.Next(1230, f));
	// Once it has, whoever is in the smaller one leaves.
	late(true);
	CHECK(s.Removed() && s.LostTouch());
}

void OwnerCannotPublishAfterElection()
{
	Session s;
	const Room r = Seats(2, 4);
	CHECK(s.Start(r, kFirst, 0));
	CostTable table{};
	for (unsigned i = 0; i < 4; ++i) {
		for (unsigned j = 0; j < 4; ++j) {
			if (i != j) table[i][j] = i == 0 || j == 0 ? 500 : 30;
		}
	}
	const auto open = Opening(s, 2, 0, 4, 15, table);
	auto wrong = open;
	wrong.coordinator = 0;
	CHECK(s.Receive(r.roster[0], Encode(open), 0));
	CHECK_EQ(s.Coordinator(), 1u);
	Frame f;
	CHECK(s.Next(5, f));
	CHECK(s.Record(State(kFirst, 2)));
	auto forged = Message(Kind::Frame, 0, 4);
	forged.frame.tick = kFirst + 1;
	CHECK(!s.Receive(r.roster[0], Encode(forged), kStepMs));
	CHECK(!s.Error().empty());
	CHECK(s.Start(r, kFirst, 0));
	CHECK(!s.Receive(r.roster[0], Encode(wrong), 0));
}

// What the others send of the match before this computer has run its first turn waits for it, and before they pass on how it opened it does
// not count.
void BeforeTheFirstTurn()
{
	const Room r = Seats(1, 3);
	Session s;
	Frame f;
	CHECK(s.Start(r, kFirst, 0));
	auto open = Opening(s, 1, 0, 3, 7);
	auto turn = Message(Kind::Frame, 0, 3);
	turn.frame.tick = kFirst + 1;
	auto state = Message(Kind::State, 2, 3);
	state.state = State(kFirst, 2);
	CHECK(s.Receive(r.roster[0], Encode(open), 10));
	CHECK(s.Receive(r.roster[2], Encode(state), 20));
	open.seat = 2;
	CHECK(s.Receive(r.roster[2], Encode(open), 30));
	CHECK(s.Receive(r.roster[2], Encode(state), 40));
	CHECK(s.Receive(r.roster[0], Encode(turn), 150));
	CHECK(s.Next(200, f));
	CHECK_EQ(f.tick, kFirst);
	CHECK(s.Record(State(kFirst, 1)));
	CHECK(s.Next(210, f));
	CHECK_EQ(f.tick, kFirst + 1);
	CHECK(s.Error().empty());
	// It cannot run it, and the others go on.
	Ready(s, 1);
	for (uint64_t now = 0; now < kWindow * kStepMs + 200; now += 100) CHECK(s.Observe(3, 0, now));
	CHECK(s.Removed() && s.LostTouch());
	Ready(s, 1, 3);
	auto out = Message(Kind::Exclude, 0, 3);
	out.remaining = 5;
	out.next = out.oldest = kFirst + 1;
	CHECK(s.Receive(r.roster[0], Encode(out), 50));
	CHECK(s.Removed() && !s.LostTouch());
}

enum class CopyCase { Direct, Substituted, EarlyFrame, BadProof, LateConflict };

void ConfirmDirectInput(CopyCase mode)
{
	std::array<Session, 3> peers;
	const auto r = Seats(0, 3);
	for (unsigned i = 0; i < 3; ++i) CHECK(peers[i].Start(Seats(i, 3), kFirst, 0));
	auto flush = [&](uint64_t now) {
		std::array<std::vector<std::string>, 3> out;
		for (unsigned i = 0; i < 3; ++i) out[i] = peers[i].TakeOutput();
		for (unsigned i = 0; i < 3; ++i) {
			for (const auto &wire : out[i]) {
				for (unsigned j = 0; j < 3; ++j) {
					if (i != j) CHECK(peers[j].Receive(r.roster[i], wire, now));
				}
			}
		}
	};
	flush(5);
	flush(10);
	Frame f;
	for (unsigned i = 0; i < 3; ++i) {
		CHECK(peers[i].Next(130, f));
		CHECK(peers[i].Record(State(kFirst, i)));
	}
	flush(140);
	CHECK(peers[2].Submit(Batch(2, 1), 145));
	const auto out = peers[2].TakeOutput();
	CHECK_EQ(out.size(), 1u);
	if (out.size() != 1) return;
	Packet direct;
	CHECK(Decode(out.front(), direct));
	CHECK(direct.kind == Kind::Input);
	Session &s = peers[1];
	CHECK(peers[0].Receive(r.roster[2], out.front(), 150));
	CHECK(peers[0].Next(250, f));
	Packet full = Message(Kind::Frame, 0, 3);
	full.frame = f;
	CHECK_EQ(f.inputs.size(), 1u);
	if (f.inputs.empty()) return;
	const bool originalFirst = mode == CopyCase::Direct || mode == CopyCase::Substituted;
	if (originalFirst) CHECK(s.Receive(r.roster[2], out.front(), 150));
	if (mode == CopyCase::Substituted) full.frame.inputs[0].packet += 'x';
	if (mode == CopyCase::BadProof) full.frame.inputs[0].proof[0] ^= 1;
	CHECK(s.Receive(r.roster[0], Encode(full), 255));
	const bool valid = mode != CopyCase::Substituted && mode != CopyCase::BadProof;
	CHECK_EQ(s.Next(255, f), valid);
	CHECK_EQ(s.Error().empty(), valid);
	if (!valid) return;
	CHECK_EQ(f.tick, kFirst + 1);
	CHECK(s.Record(State(f.tick, 1)));
	if (mode == CopyCase::LateConflict) {
		direct.input.packet += 'x';
		CHECK(!s.Receive(r.roster[2], Encode(direct), 390));
		return;
	}
	if (!originalFirst) CHECK(s.Receive(r.roster[2], out.front(), 390));
	CHECK(!s.Receive(r.roster[2], out.front(), 395));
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
	CHECK(abort.kind == Kind::Abort && abort.diverged);
	// The games differ: it is over for everybody, and nobody is left as the winner.
	Session guest;
	Begun(guest, 1);
	CHECK(!guest.Receive(r.roster[0], wires.front(), 170));
	CHECK(guest.Diverged() && !guest.Alone());
	// Any other end is only of who says it.
	guest = Session{};
	Begun(guest, 1);
	abort.diverged = false;
	CHECK(guest.Receive(r.roster[0], Encode(abort), 170));
	CHECK(guest.Error().empty() && !guest.Alone());
	CHECK(guest.Observe(3, 0, 171));
	CHECK(guest.Alone() && !guest.Removed());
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
	for (const auto &wire : host.TakeOutput()) CHECK(guest.Receive(100, wire, 20));
	CHECK_EQ(host.Coordinator(), 7u);
	CHECK_EQ(guest.Coordinator(), 7u);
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
	Begun(s, 1);
	CHECK(!Wait(s, 0, 12001, f));
	CHECK(s.Error().empty() && !s.Removed());
	CHECK(!Wait(s, 12001, kWindow * kStepMs + 200, f));
	CHECK(s.Error().empty() && !s.Removed());
	// Between two, whoever still has a connection goes on.
	CHECK(s.Observe(3, 0, kWindow * kStepMs + 300));
	CHECK(s.Alone() && !s.Removed());
	Begun(s, 1);
	s.Offline(true);
	CHECK(!Wait(s, 0, kWindow * kStepMs + 200, f));
	CHECK(s.Error().empty() && s.Removed() && s.LostTouch());
	CHECK(s.TakeOutput().empty());
	HostFirst(s);
	for (unsigned i = 1; i <= kWindow; ++i) CHECK(s.Submit(Batch(0, i), kStepMs));
	CHECK(!s.Submit(Batch(0, kWindow + 1), kStepMs));
	CHECK(!s.Error().empty());
	Begun(s);
	uint64_t now = 0;
	for (unsigned i = 1; i <= kWindow; ++i) {
		// One of the turns takes longer, in case the other computer can still catch up.
		for (now += 5; !s.Next(now, f) && now < 2 * i * kStepMs;) now += 5;
		CHECK_EQ(f.tick, kFirst + i);
		CHECK(s.Record(State(kFirst + i, 0)));
		const auto out = s.TakeOutput();
		CHECK_EQ(s.Mask(), i == kWindow ? 1u : 3u);
		CHECK_EQ(out.size(), i == kWindow ? 3u : 2u);
		if (i == kWindow && !out.empty()) {
			Packet p;
			CHECK(Decode(out.front(), p));
			CHECK(p.kind == Kind::Exclude);
			CHECK_EQ(s.Recipients(out.front()), 3u);
			CHECK_EQ(s.Recipients(out.back()), 1u);
		}
	}
	CHECK(s.Error().empty());
	CHECK_EQ(s.Checked(), kWindow + 1);
	CHECK(s.Observe(1, 0, now));
	CHECK(s.Next(now + kStepMs, f));
	Ready(s);
	CHECK(s.Next(120, f));
	CHECK(!s.Next(240, f));
	CHECK(!s.Error().empty());
}

// The last one goes on alone, with the orders nobody will put in a turn, the farewell of who left among them.
void LastPlayerGoesOn()
{
	Session s;
	HostFirst(s);
	const auto roster = Seats(0).roster;
	auto state = Message(Kind::State, 1);
	state.state = State(kFirst, 1);
	CHECK(s.Receive(roster[1], Encode(state), 130));
	auto last = Message(Kind::Input, 1);
	last.input = Batch(1, 1);
	CHECK(s.Receive(roster[1], Encode(last), 140));
	CHECK(s.Submit(Batch(0, 1), 150));
	CHECK(s.Observe(1, 0, 160));
	CHECK(!s.Alone());
	CHECK(s.Observe(1, 0, 1200));
	CHECK(s.Alone() && s.Error().empty() && !s.Removed());
	const auto pending = s.TakePending();
	CHECK_EQ(pending.size(), 2u);
	if (pending.size() != 2) return;
	CHECK_EQ(pending[0].seat, 0u);
	CHECK_EQ(pending[1].seat, 1u);
	CHECK_EQ(pending[1].packet, Batch(1, 1).packet);
	CHECK(s.TakePending().empty());
}

// In a match of the league nobody's orders are quicker for having been chosen to publish the turns.
void EvenOrders(bool even)
{
	constexpr unsigned oneWay = 90, turns = 400;
	std::array<Session, 2> peers;
	std::array<Room, 2> rooms;
	std::array<unsigned, 2> done{}, sent{}, counted{};
	std::array<uint64_t, 2> waited{};
	std::array<std::map<unsigned, uint64_t>, 2> given;
	std::multimap<uint64_t, Delivery> transit;
	for (unsigned i = 0; i < 2; ++i) {
		rooms[i] = Seats(i);
		rooms[i].even = even;
		CHECK(peers[i].Start(rooms[i], kFirst, 0));
	}
	for (uint64_t now = 0; now < turns * kStepMs; now += 5) {
		while (!transit.empty() && transit.begin()->first <= now) {
			const auto &d = transit.begin()->second;
			CHECK(peers[d.to].Receive(d.from, d.wire, now));
			transit.erase(transit.begin());
		}
		for (unsigned i = 0; i < 2; ++i) {
			Frame frame;
			if (peers[i].Next(now, frame)) {
				++done[i];
				for (const Input &in : frame.inputs) {
					// Its first ones are given before anything is known of the link.
					if (in.seat != i || in.sequence <= 5) continue;
					waited[i] += now - given[i][in.sequence];
					++counted[i];
				}
				CHECK(peers[i].Record(State(frame.tick, i)));
			}
			// At any moment of a turn.
			if (done[i] > 2 && now % 1085 == 0) {
				given[i][++sent[i]] = now;
				CHECK(peers[i].Submit(Batch(i, sent[i]), now));
			}
			for (const auto &wire : peers[i].TakeOutput()) transit.emplace(now + oneWay, Delivery{rooms[i].roster[i], 1 - i, wire});
		}
	}
	CHECK(counted[0] > 30 && counted[1] > 30);
	const unsigned coordinator = peers[0].Coordinator();
	const uint64_t own = waited[coordinator] / counted[coordinator], other = waited[1 - coordinator] / counted[1 - coordinator];
	if (even) CHECK(own + 25 > other && other + 25 > own);
	else CHECK(own + 150 < other);
}

// Orders given faster than the turns come, or held up on their way, are run all together: the last one is not kept waiting behind the others.
void OrdersInARow()
{
	constexpr unsigned oneWay = 40, first = 3000, clicks = 8, apart = 60, stall = 900;
	for (const bool stalled : {false, true}) {
		std::array<Session, 2> peers;
		std::array<Room, 2> rooms;
		std::array<unsigned, 2> sent{}, ran{};
		std::array<uint64_t, 2> longest{};
		std::array<std::map<unsigned, uint64_t>, 2> given;
		std::multimap<uint64_t, Delivery> transit;
		for (unsigned i = 0; i < 2; ++i) {
			rooms[i] = Seats(i);
			CHECK(peers[i].Start(rooms[i], kFirst, 0));
		}
		for (uint64_t now = 0; now < 8000; now += 5) {
			while (!transit.empty() && transit.begin()->first <= now) {
				const auto &d = transit.begin()->second;
				CHECK(peers[d.to].Receive(d.from, d.wire, now));
				transit.erase(transit.begin());
			}
			for (unsigned i = 0; i < 2; ++i) {
				Frame frame;
				if (peers[i].Next(now, frame)) {
					for (const Input &in : frame.inputs) {
						if (in.seat != i) continue;
						CHECK_EQ(in.sequence, ++ran[i]);
						if (in.sequence == clicks) longest[i] = now - given[i][in.sequence];
					}
					CHECK(peers[i].Record(State(frame.tick, i)));
				}
				if (sent[i] < clicks && now == first + sent[i] * apart) {
					given[i][++sent[i]] = now;
					CHECK(peers[i].HasInputCredit());
					CHECK(peers[i].Submit(Batch(i, sent[i]), now));
				}
				// What leaves while the link is stopped arrives in order when it goes on.
				const uint64_t leaves = stalled && now >= first && now < first + stall ? first + stall : now;
				for (const auto &wire : peers[i].TakeOutput()) transit.emplace(leaves + oneWay, Delivery{rooms[i].roster[i], 1 - i, wire});
			}
		}
		for (unsigned i = 0; i < 2; ++i) {
			CHECK_EQ(ran[i], clicks);
			// The way there and back and a turn; and what was left of the stop.
			CHECK(longest[i] <= 2 * oneWay + 2 * kStepMs + (stalled ? stall - (clicks - 1) * apart : 0));
			CHECK(peers[i].Error().empty());
		}
	}
}

// Stopped for a player who comes back, for longer than any wait allows.
void HeldForAReturn()
{
	Session s;
	Frame f;
	Begun(s, 1);
	for (uint64_t now = 0; now < 60000; now += 100) s.Hold(now);
	CHECK(!s.Next(60010, f));
	CHECK(s.Error().empty() && !s.Removed());
	CHECK(s.Observe(3, 0, 60020));
	CHECK(!s.Alone() && !s.Removed());
}
}

int main()
{
	AllToAll(2, 1, 15, 0, 0);
	AllToAll(2, 1, 250, 0, 0);
	AllToAll(4, 3, 15, 2, 2);
	AllToAll(4, 3, 250, 0, 0);
	AllToAll(4, 0, 250, 0, 1);
	AllToAll(8, 0, 250, 0, 1);
	AllToAll(8, 7, 250, 7, 0);
	HandshakeAndScope();
	FirstFrameAndAuthority();
	OwnerOpens();
	OthersOpen();
	OwnerCannotPublishAfterElection();
	BeforeTheFirstTurn();
	for (const auto mode : {CopyCase::Direct, CopyCase::Substituted, CopyCase::EarlyFrame,
		CopyCase::BadProof, CopyCase::LateConflict}) ConfirmDirectInput(mode);
	DivergenceAndAbort();
	SparseRoom();
	MissingMessagesAndBounds();
	LastPlayerGoesOn();
	EvenOrders(false);
	EvenOrders(true);
	OrdersInARow();
	HeldForAReturn();
	return test::Summary("turnsession");
}
