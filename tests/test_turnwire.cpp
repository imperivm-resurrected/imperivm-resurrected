// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnwire.h"

#include <climits>
#include <cstdint>
#include <string>

namespace {
using namespace turns;

Packet Example(Kind kind)
{
	Packet p;
	p.kind = kind;
	p.lobby = 0xffeeddccbbaa9900ull;
	p.match = 0x1122334455667788ull;
	p.mask = 0x81;
	p.seat = 7;
	p.roster[0] = 0x1234567811223344ull;
	p.roster[7] = 0xfedcba9811223344ull;
	p.owner = 7;
	p.costs[0] = 500;
	p.coordinator = 0;
	p.publicKey[63] = 123;
	p.decider = 7;
	p.table[7][0] = 500;
	p.keys[0][0] = 9;
	p.keys[7][63] = 123;
	p.input = {7, 0x12345678, 256, std::string("\x80\0\xff", 3)};
	p.input.proof[42] = 200;
	p.frame = {42, {{0, 1, 2, "a"}, p.input}, 0x44};
	p.diverged = true;
	p.remaining = kind == Kind::Open ? 0x81 : 0x80;
	p.state.tick = 41;
	p.state.mask = 128;
	p.state.delay = 77;
	p.state.turn = 120;
	p.state.speed = 1000;
	p.state.clock = UINT32_MAX;
	for (unsigned i = 0; i < 8; ++i) p.state.counters[i] = 0xdeadbe00u + i;
	return p;
}

void RoundTripsAndTruncation()
{
	for (Kind kind : {Kind::Ready, Kind::Input, Kind::Frame, Kind::State, Kind::Abort, Kind::Open, Kind::Replay}) {
		const Packet p = Example(kind);
		const std::string wire = Encode(p);
		Packet out;
		CHECK(!wire.empty());
		CHECK(Decode(wire, out));
		CHECK_EQ(Encode(out), wire);
		CHECK(out.kind == kind);
		CHECK_EQ(out.lobby, p.lobby);
		CHECK_EQ(out.match, p.match);
		CHECK_EQ(out.seat, p.seat);
		CHECK_EQ(out.mask, p.mask);
		if (kind == Kind::Ready) {
			CHECK(out.costs == p.costs);
			CHECK_EQ(wire.size(), 104u);
			CHECK(out.publicKey == p.publicKey);
			CHECK_EQ(wire.substr(24, 2), std::string("\xf4\x01"));
		}
		if (kind == Kind::Open) {
			CHECK(out.roster == p.roster && out.table == p.table && out.keys == p.keys);
			CHECK_EQ(out.remaining, p.remaining);
			CHECK_EQ(out.owner, p.owner);
			CHECK_EQ(out.coordinator, p.coordinator);
			CHECK_EQ(out.decider, p.decider);
			CHECK_EQ(wire.size(), 28u + 2 * 88);
			CHECK_EQ(wire[5], 6);
		}
		if (kind == Kind::Input) {
			CHECK_EQ(out.input.sequence, p.input.sequence);
			CHECK_EQ(out.input.commands, p.input.commands);
			CHECK_EQ(out.input.packet, p.input.packet);
			CHECK(out.input.proof == p.input.proof);
		}
		if (kind == Kind::State) {
			CHECK_EQ(out.state.tick, p.state.tick);
			CHECK_EQ(out.state.turn, p.state.turn);
			CHECK_EQ(out.state.mask, p.mask);
			CHECK_EQ(out.state.delay, 0u);
			CHECK_EQ(out.state.speed, p.state.speed);
			CHECK_EQ(out.state.clock, p.state.clock);
			for (unsigned i = 0; i < 8; ++i) CHECK_EQ(out.state.counters[i], p.state.counters[i]);
		}
		if (kind == Kind::Abort) {
			const char expected[] = "IRTC\x14\x05\x07\x81\x00\x99\xaa\xbb\xcc\xdd\xee\xff\x88\x77\x66\x55\x44\x33\x22\x11\x01";
			CHECK_EQ(wire, std::string(expected, sizeof(expected) - 1));
		}
		out = Example(Kind::Frame);
		out.match = 99;
		const std::string before = Encode(out);
		CHECK(!Decode(std::string(wire).replace(4, 1, 1, '\x01'), out));
		for (size_t size = 0; size < wire.size(); ++size) CHECK(!Decode(wire.substr(0, size), out));
		CHECK(!Decode(wire + '\0', out));
		CHECK_EQ(Encode(out), before);
	}
}

void MigrationMessages()
{
	for (Kind kind : {Kind::Freeze, Kind::Resume}) {
		Packet p = Example(kind), out;
		p.mask = 0x85;
		p.remaining = 0x81;
		p.next = 200;
		p.history = kind == Kind::Resume ? 0xfedcba9876543210ull : 0;
		const auto wire = Encode(p);
		CHECK_EQ(wire.size(), 39u);
		CHECK(Decode(wire, out));
		CHECK(out.kind == kind && out.remaining == p.remaining && out.next == p.next && out.history == p.history);
		CHECK_EQ(Encode(out), wire);
		for (size_t n = 0; n < wire.size(); ++n) CHECK(!Decode(wire.substr(0, n), out));
		CHECK(!Decode(wire + 'x', out));
		CHECK(!Decode(std::string(wire).replace(4, 1, 1, '\x02'), out));
		for (unsigned mask : {0u, 1u, 5u, 0x80u, 0x83u, 0x85u}) {
			CHECK(!Decode(std::string(wire).replace(24, 1, 1, static_cast<char>(mask)), out));
		}
		for (unsigned pos : {25u, 26u}) CHECK(!Decode(std::string(wire).replace(pos, 1, 1, '\x02'), out));
		CHECK(!Decode(std::string(wire).replace(27, 4, 4, '\0'), out));
		CHECK(!Decode(std::string(wire).replace(27, 4, 4, '\xff'), out));
	}
}

void DifferentGames()
{
	Packet p = Example(Kind::Split), out;
	p.next = 200;
	p.failed = true;
	const auto split = Encode(p);
	CHECK_EQ(split.size(), 29u);
	CHECK(Decode(split, out));
	CHECK(out.kind == Kind::Split && out.next == 200 && out.failed);
	CHECK_EQ(Encode(out), split);
	CHECK(!Decode(std::string(split).replace(28, 1, 1, '\x02'), out));
	p = Example(Kind::Verdict);
	p.next = 200;
	p.remaining = 0x81;
	p.coordinator = 7;
	p.round = 2;
	const auto verdict = Encode(p);
	CHECK_EQ(verdict.size(), 32u);
	CHECK(Decode(verdict, out));
	CHECK(out.kind == Kind::Verdict && out.next == 200 && out.remaining == 0x81 && out.coordinator == 7 && out.decider == 7 && out.round == 2);
	CHECK_EQ(Encode(out), verdict);
	// Nobody gives it: the match closes.
	CHECK(Decode(std::string(verdict).replace(28, 2, std::string("\0\x08", 2)), out));
	CHECK(out.remaining == 0 && out.coordinator == kSeats);
	// Somebody without that copy, or who does not exist, a decider who does not either, and no round.
	CHECK(!Decode(std::string(verdict).replace(29, 1, 1, '\x01'), out));
	for (unsigned pos : {29u, 30u}) CHECK(!Decode(std::string(verdict).replace(pos, 1, 1, '\x09'), out));
	CHECK(!Decode(std::string(verdict).replace(31, 1, 1, '\0'), out));
	for (const auto &wire : {split, verdict}) {
		for (size_t n = 0; n < wire.size(); ++n) CHECK(!Decode(wire.substr(0, n), out));
		CHECK(!Decode(wire + 'x', out));
		CHECK(!Decode(std::string(wire).replace(24, 4, 4, '\0'), out));
		CHECK(!Decode(std::string(wire).replace(24, 4, 4, '\xff'), out));
	}
}

void InvalidElectionFields()
{
	Packet out;
	Packet ready = Example(Kind::Ready);
	const std::string good = Encode(ready);
	const std::string open = Encode(Example(Kind::Open));
	// The owner, the coordinator and who decided it all play.
	for (unsigned invalid : {1u, kSeats, 255u}) {
		for (unsigned pos : {25u, 26u, 27u}) CHECK(!Decode(std::string(open).replace(pos, 1, 1, static_cast<char>(invalid)), out));
		Packet p = Example(Kind::Open);
		p.coordinator = invalid;
		CHECK(Encode(p).empty());
	}
	for (unsigned mask : {0u, 1u, 0x80u, 0x83u}) CHECK(!Decode(std::string(open).replace(24, 1, 1, static_cast<char>(mask)), out));
	// A measurement must refer to another occupied seat.
	for (unsigned seat : {1u, 7u}) {
		ready.costs[seat] = 1;
		CHECK(Encode(ready).empty());
		CHECK(!Decode(std::string(good).replace(24 + seat * 2, 1, 1, '\x01'), out));
		ready.costs[seat] = 0;
	}
	ready.costs[0] = UINT16_MAX;
	CHECK(Decode(Encode(ready), out));
	CHECK(out.costs == ready.costs);
}

void BadHeadersAndRosters()
{
	Packet out;
	Packet p = Example(Kind::Ready);
	const std::string good = Encode(p);
	for (unsigned pos : {0u, 4u, 5u, 6u, 7u}) {
		std::string bad = good;
		bad[pos] = pos == 7 ? 3 : 99;
		CHECK(!Decode(bad, out));
	}
	for (unsigned offset : {8u, 16u}) CHECK(!Decode(std::string(good).replace(offset, 8, 8, '\0'), out));
	p = Example(Kind::Open);
	const std::string open = Encode(p);
	for (unsigned offset : {28u, 28u + 88}) CHECK(!Decode(std::string(open).replace(offset, 8, 8, '\0'), out));
	CHECK(!Decode(std::string(open).replace(28 + 88, 8, open, 28, 8), out));
	p.table[7][7] = 1;
	CHECK(Encode(p).empty());
	p = Example(Kind::Open);
	p.table[0][3] = 1;
	CHECK(Encode(p).empty());
	p = Example(Kind::Open);
	p.roster[7] = p.roster[0];
	CHECK(Encode(p).empty());
	p = Example(Kind::Abort);
	p.seat = UINT_MAX;
	CHECK(Encode(p).empty());
	p.seat = 7;
	p.mask = 128;
	CHECK(Encode(p).empty());
	p.mask = 0x181;
	CHECK(Encode(p).empty());
	p.mask = 0x81;
	p.kind = static_cast<Kind>(255);
	CHECK(Encode(p).empty());
}

void InvalidInputsAndFrames()
{
	Packet out;
	Packet p = Example(Kind::Input);
	const std::string input = Encode(p);
	CHECK(!Decode(std::string(input).replace(24, 1, 1, '\0'), out));
	CHECK(!Decode(std::string(input).replace(25, 4, 4, '\0'), out));
	for (unsigned offset : {29u, 31u}) {
		CHECK(!Decode(std::string(input).replace(offset, 2, 2, '\0'), out));
		CHECK(!Decode(std::string(input).replace(offset, 2, 2, '\xff'), out));
	}
	p.input.seat = 0;
	CHECK(Encode(p).empty());
	p = Example(Kind::Frame);
	const std::string frame = Encode(p);
	CHECK(!Decode(std::string(frame).replace(24, 4, 4, '\0'), out));
	// Who publishes the turn, or gives an order in it, is not out of the match.
	CHECK(Decode(std::string(frame).replace(28, 1, 1, '\0'), out));
	CHECK(!Decode(std::string(frame).replace(28, 1, 1, '\x80'), out));
	CHECK(!Decode(std::string(frame).replace(28, 1, 1, '\x01'), out));
	CHECK(!Decode(std::string(frame).replace(29, 1, 1, '\xff'), out));
	CHECK(!Decode(std::string(frame).replace(40 + sizeof(Proof), 1, 1, '\0'), out));
	CHECK(!Decode(std::string(frame).replace(40 + sizeof(Proof), 1, 1, '\x01'), out));
	Input given = p.input;
	given.commands = 1;
	p.frame.inputs = {given, {0, 2, 1, "b"}};
	CHECK(Encode(p).empty());
	p.frame.inputs = {given, {given.seat, given.sequence + 1, 1, "b"}};
	CHECK(Decode(Encode(p), out));
	CHECK_EQ(out.frame.inputs.size(), 2u);
	p.frame.inputs = {p.input, p.input};
	CHECK(Encode(p).empty());
	p.frame.inputs.clear();
	CHECK(Decode(Encode(p), out));
	CHECK_EQ(out.frame.tick, 42u);
	CHECK(out.frame.inputs.empty());
	p = Example(Kind::State);
	CHECK(!Decode(Encode(p).replace(24, 4, 4, '\xff'), out));
	p.state.tick = -1;
	CHECK(Encode(p).empty());
}

void Exclusion()
{
	Packet p = Example(Kind::Exclude), decoded;
	p.oldest = 20;
	p.next = p.oldest + kWindow;
	p.remaining = 128;
	const auto wire = Encode(p);
	CHECK_EQ(wire.size(), 33u);
	CHECK(Decode(wire, decoded));
	CHECK(decoded.kind == Kind::Exclude);
	CHECK_EQ(decoded.next, p.next);
	CHECK_EQ(decoded.remaining, p.remaining);
	CHECK_EQ(decoded.oldest, p.oldest);
	for (size_t size = 0; size < wire.size(); ++size) CHECK(!Decode(wire.substr(0, size), decoded));
	for (unsigned m : {0u, 1u, 0x81u, 0x82u}) {
		p.remaining = m;
		CHECK(Encode(p).empty());
	}
	// A player who leaves may owe no turns at all.
	p.remaining = 128;
	p.oldest = p.next;
	CHECK(!Encode(p).empty());
	++p.oldest;
	CHECK(Encode(p).empty());
	p.oldest = p.next - kWindow - 1;
	CHECK(Encode(p).empty());
}

// A request to pause travels in the batch, with orders or alone. A batch with neither is nothing.
void PauseWithoutOrders()
{
	Packet p = Example(Kind::Input), out;
	p.input.commands = 0;
	p.input.packet = std::string(11, '\0');
	CHECK(Encode(p).empty());
	p.input.packet[6] = 1;
	CHECK(p.input.Pauses());
	CHECK(Decode(Encode(p), out));
	CHECK(out.input.Pauses());
	CHECK_EQ(out.input.commands, 0u);
}

void MaximumFrame()
{
	Packet p = Example(Kind::Frame);
	p.mask = 0xff;
	p.frame.dropped = 0;
	p.frame.inputs.clear();
	for (unsigned i = 0; i < kSeats; ++i)
		for (unsigned n = 1; n <= kMaxBatches; ++n)
			p.frame.inputs.push_back({i, n, kMaxCommands / kMaxBatches, std::string(kMaxPacket / kMaxBatches, static_cast<char>(2 * i))});
	const std::string wire = Encode(p);
	CHECK_EQ(wire.size() + 1, kMaxWire);
	Packet out;
	CHECK(Decode(wire, out));
	CHECK_EQ(out.frame.inputs.size(), kSeats * kMaxBatches);
	if (out.frame.inputs.size() == kSeats * kMaxBatches) {
		for (unsigned i = 0; i < kSeats * kMaxBatches; ++i) {
			CHECK_EQ(out.frame.inputs[i].seat, i / kMaxBatches);
			CHECK(out.frame.inputs[i].packet == p.frame.inputs[i].packet);
		}
	}
	CHECK(Encode(out) == wire);
	CHECK(!Decode(wire + 'x', out));
	p.frame.inputs.back().packet += 'x';
	CHECK(Encode(p).empty());
}
}

int main()
{
	RoundTripsAndTruncation();
	MigrationMessages();
	DifferentGames();
	InvalidElectionFields();
	BadHeadersAndRosters();
	InvalidInputsAndFrames();
	Exclusion();
	PauseWithoutOrders();
	MaximumFrame();
	return test::Summary("turnwire");
}
