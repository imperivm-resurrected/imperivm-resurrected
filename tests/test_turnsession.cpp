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
	p.roster = r.roster;
	p.owner = r.host;
	p.coordinator = r.host;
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
	std::array<unsigned, kSeats> consumed{}, own{}, hellos{}, votes{}, published{};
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
				if (!n) CHECK(frame.inputs.empty());
				else CHECK_EQ(now - previous[i], kStepMs);
				previous[i] = now;
				const unsigned expected = (n > 0 && n <= batches ? count - 1 : 0) + (n > late ? 1u : 0u);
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
				Packet packet;
				CHECK(Decode(wire, packet));
				CHECK_EQ(packet.seat, i);
				CHECK_EQ(packet.lobby, rooms[i].lobby);
				CHECK_EQ(packet.match, rooms[i].match);
				CHECK_EQ(packet.mask, (1u << count) - 1);
				if (packet.kind == Kind::Ready) {
					CHECK_EQ(packet.owner, owner);
					CHECK(packet.roster == rooms[i].roster);
					CHECK(packet.costs == rooms[i].costs);
					++hellos[i];
				} else if (packet.kind == Kind::Confirm) {
					CHECK_EQ(packet.coordinator, expectedCoordinator);
					++votes[i];
				} else if (packet.kind == Kind::Frame) {
					CHECK_EQ(i, expectedCoordinator);
					CHECK_EQ(packet.frame.tick, kFirst + published[i]);
					++published[i];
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
		CHECK_EQ(votes[i], 1u);
		CHECK_EQ(published[i], i == expectedCoordinator ? total : 0u);
		CHECK_EQ(consumed[i], total);
		CHECK_EQ(own[i], batches);
		CHECK_EQ(peers[i].Checked(), total);
		CHECK_EQ(previous[i] - previous[expectedCoordinator], i == expectedCoordinator ? 0u : delay(i, expectedCoordinator));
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
	CHECK_EQ(s.Coordinator(), r.host);
	CHECK_EQ(s.TakeOutput().size(), 1u);
	for (unsigned i = 0; i < count; ++i) {
		if (i != local) CHECK(s.Receive(r.roster[i], Encode(Message(Kind::Confirm, i, count)), 0));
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

void ElectionAgreement()
{
	const Room r = Seats(0, 3);
	Session s;
	Frame f;
	auto send = [&](const Packet &p, uint64_t now = 0) { return s.Receive(r.roster[p.seat], Encode(p), now); };
	auto first = Message(Kind::Ready, 1, 3);
	const auto last = Message(Kind::Ready, 2, 3);
	auto vote = Message(Kind::Confirm, 1, 3);
	const auto other = Message(Kind::Confirm, 2, 3);
	CHECK(s.Start(r, kFirst, 0));
	CHECK(!send(vote));
	CHECK(s.Start(r, kFirst, 0));
	first.owner = 1;
	CHECK(!send(first));
	first.owner = r.host;

	// Reliable delivery orders packets from each sender, not across senders.
	CHECK(s.Start(r, kFirst, 0));
	CHECK(send(first));
	CHECK(send(vote));
	CHECK(!s.Next(150, f));
	CHECK(send(last, 200));
	CHECK(!s.Next(500, f));
	CHECK(s.Error().empty());
	CHECK(send(other, 500));
	CHECK(!s.Next(500 + kStepMs - 1, f));
	CHECK(s.Next(500 + kStepMs, f));
	CHECK(!send(other, 700));

	CHECK(s.Start(r, kFirst, 0));
	CHECK(send(first));
	CHECK(send(last));
	vote.coordinator = 1;
	CHECK(!send(vote));
	CHECK(!s.Next(500, f));
	CHECK(!s.Error().empty());

	CHECK(s.Start(r, kFirst, 0));
	CHECK(send(first));
	CHECK(send(vote));
	CHECK(!send(last));
	CHECK(!s.Error().empty());

	CHECK(s.Start(r, kFirst, 0));
	CHECK(send(first));
	CHECK(send(last));
	CHECK(send(other));
	CHECK(!s.Next(12001, f));
	CHECK(!s.Error().empty());
}

void OwnerCannotPublishAfterElection()
{
	Session s;
	Room r = Seats(2, 4);
	r.costs = {500, 30, 0, 30};
	CHECK(s.Start(r, kFirst, 0));
	for (unsigned i : {0u, 1u, 3u}) {
		auto p = Message(Kind::Ready, i, 4);
		for (unsigned j = 0; j < 4; ++j) {
			if (i != j) p.costs[j] = i == 0 || j == 0 ? 500 : 30;
		}
		CHECK(s.Receive(r.roster[i], Encode(p), 0));
	}
	for (unsigned i : {0u, 1u, 3u}) {
		auto p = Message(Kind::Confirm, i, 4);
		p.coordinator = 1;
		CHECK(s.Receive(r.roster[i], Encode(p), 0));
	}
	CHECK_EQ(s.Coordinator(), 1u);
	auto forged = Message(Kind::Frame, r.host, 4);
	forged.frame.tick = kFirst;
	CHECK(!s.Receive(r.roster[r.host], Encode(forged), kStepMs));
	CHECK(!s.Error().empty());
}

void DelayedConfirmation()
{
	const Room r = Seats(1, 3);
	Packet turn = Message(Kind::Frame, 0, 3);
	turn.frame.tick = kFirst;
	Session s;
	Frame f;
	auto prepare = [&] {
		CHECK(s.Start(r, kFirst, 0));
		for (unsigned i : {0u, 2u}) CHECK(s.Receive(r.roster[i], Encode(Message(Kind::Ready, i, 3)), 10));
	};
	prepare();
	CHECK(!s.Receive(r.roster[0], Encode(turn), 120));

	// A frame can overtake a third player's confirmation. Do not execute it until all agree.
	prepare();
	CHECK(s.Receive(r.roster[0], Encode(Message(Kind::Confirm, 0, 3)), 20));
	CHECK(s.Receive(r.roster[0], Encode(turn), 150));
	CHECK(!s.Next(150, f));
	CHECK(s.Error().empty());
	CHECK(s.Receive(r.roster[2], Encode(Message(Kind::Confirm, 2, 3)), 250));
	CHECK(s.Next(250, f));
	CHECK_EQ(f.tick, kFirst);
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
	CHECK(peers[0].Next(130, f));
	CHECK(peers[0].Record(State(kFirst, 0)));
	flush(135);
	for (unsigned i : {1u, 2u}) {
		CHECK(peers[i].Next(135, f));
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
	Ready(s, 1);
	CHECK(!s.Next(12001, f));
	CHECK(s.Error().empty() && !s.Removed());
	CHECK(!s.Next(2 * kWindow * kStepMs + 1, f));
	CHECK(s.Error().empty() && s.Removed());
	CHECK(s.TakeOutput().empty());
	HostFirst(s);
	for (unsigned i = 1; i <= kWindow; ++i) CHECK(s.Submit(Batch(0, i), kStepMs));
	CHECK(!s.Submit(Batch(0, kWindow + 1), kStepMs));
	CHECK(!s.Error().empty());
	HostFirst(s);
	for (unsigned i = 1; i <= kWindow; ++i) {
		CHECK(s.Next((i + 1) * kStepMs, f));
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
	CHECK(s.Observe(1, 0, (kWindow + 2) * kStepMs));
	CHECK(s.Next((kWindow + 2) * kStepMs, f));
	Ready(s);
	CHECK(s.Next(120, f));
	CHECK(!s.Next(240, f));
	CHECK(!s.Error().empty());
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
	ElectionAgreement();
	OwnerCannotPublishAfterElection();
	DelayedConfirmation();
	for (const auto mode : {CopyCase::Direct, CopyCase::Substituted, CopyCase::EarlyFrame,
		CopyCase::BadProof, CopyCase::LateConflict}) ConfirmDirectInput(mode);
	DivergenceAndAbort();
	SparseRoom();
	MissingMessagesAndBounds();
	return test::Summary("turnsession");
}
