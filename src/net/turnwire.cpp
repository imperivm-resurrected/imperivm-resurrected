// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/turnwire.h"

#include <climits>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace turns {
namespace {
constexpr char kMagic[] = "IRTC";
constexpr unsigned kVersion = 19;
static_assert(kSeats == 8 && kMaxCommands <= UINT16_MAX && kMaxPacket <= UINT16_MAX);

bool Active(unsigned mask, unsigned seat)
{
	return seat < kSeats && (mask & (1u << seat)) != 0;
}

bool ValidHeader(const Packet &p)
{
	return p.lobby && p.match && p.mask < (1u << kSeats) && (p.mask & (p.mask - 1)) && Active(p.mask, p.seat);
}

bool ValidBatch(const Input &b, unsigned mask)
{
	return Active(mask, b.seat) && b.sequence && b.Valid();
}

bool ValidBody(const Packet &p)
{
	switch (p.kind) {
	case Kind::Ready:
		for (unsigned i = 0; i < kSeats; ++i) {
			if (p.costs[i] && (i == p.seat || !Active(p.mask, i))) return false;
		}
		return true;
	case Kind::Open:
		if ((p.remaining & p.mask) != p.remaining || !(p.remaining & (p.remaining - 1)) || !Active(p.remaining, p.seat) ||
			!Active(p.remaining, p.owner) || !Active(p.remaining, p.coordinator) || !Active(p.remaining, p.decider)) return false;
		for (unsigned i = 0; i < kSeats; ++i) {
			if ((p.roster[i] != 0) != Active(p.remaining, i)) return false;
			for (unsigned j = 0; j < kSeats; ++j) {
				if (p.table[i][j] && (i == j || !p.roster[i] || !Active(p.remaining, j))) return false;
				if (j < i && p.roster[i] && p.roster[j] == p.roster[i]) return false;
			}
		}
		return true;
	case Kind::Exclude:
		return p.remaining != p.mask && (p.remaining & p.mask) == p.remaining && Active(p.remaining, p.seat) &&
			p.next < INT_MAX && p.oldest && p.oldest <= p.next && p.next - p.oldest <= kWindow;
	case Kind::Freeze:
	case Kind::Resume:
		return p.remaining != p.mask && (p.remaining & p.mask) == p.remaining && (p.remaining & (p.remaining - 1)) &&
			Active(p.remaining, p.seat) && Active(p.remaining, p.owner) && Active(p.remaining, p.coordinator) &&
			p.next && p.next < INT_MAX;
	case Kind::Input:
		return p.input.seat == p.seat && ValidBatch(p.input, p.mask);
	case Kind::Replay:
		if (p.remaining == p.mask || (p.remaining & p.mask) != p.remaining || !Active(p.remaining, p.seat)) return false;
		[[fallthrough]];
	case Kind::Frame: {
		if (!p.frame.tick || p.frame.tick >= INT_MAX || p.frame.inputs.size() > kSeats || p.frame.dropped >= (1u << kSeats) ||
			Active(p.frame.dropped, p.seat)) return false;
		unsigned floor = 0;
		for (const Input &b : p.frame.inputs) {
			if (b.seat < floor || !ValidBatch(b, p.mask) || Active(p.frame.dropped, b.seat)) return false;
			floor = b.seat + 1;
		}
		return true;
	}
	case Kind::State:
		return p.state.tick >= 0 && p.state.tick < INT_MAX;
	case Kind::Abort:
		return true;
	case Kind::Split:
		return p.next && p.next < INT_MAX;
	case Kind::Verdict:
		return p.next && p.next < INT_MAX && p.round && p.round < 256 && p.decider < kSeats && p.remaining < (1u << kSeats) &&
			(p.coordinator == kSeats || Active(p.remaining, p.coordinator));
	default:
		return false;
	}
}

// Little-endian integers. The game packet itself is opaque, including any zero bytes.
void Put(std::string &out, uint64_t value, unsigned width)
{
	for (unsigned i = 0; i < width; ++i) {
		out.push_back(static_cast<char>(value & 255));
		value >>= 8;
	}
}

void PutBatch(std::string &out, const Input &b)
{
	Put(out, b.seat, 1);
	Put(out, b.sequence, 4);
	Put(out, b.commands, 2);
	Put(out, b.packet.size(), 2);
	out += b.packet;
	out.append(reinterpret_cast<const char *>(b.proof.data()), b.proof.size());
}

struct Reader {
	std::string_view data;
	bool ok = true;

	uint64_t Get(unsigned width)
	{
		if (width > data.size()) {
			ok = false;
			return 0;
		}
		uint64_t value = 0;
		for (unsigned i = 0; i < width; ++i)
			value |= uint64_t(static_cast<uint8_t>(data[i])) << (8 * i);
		data.remove_prefix(width);
		return value;
	}

	unsigned Number(unsigned width) { return static_cast<unsigned>(Get(width)); }

	bool Batch(Input &b)
	{
		b.seat = Number(1);
		b.sequence = Number(4);
		b.commands = Number(2);
		const unsigned size = Number(2);
		if (!ok || !size || size > kMaxPacket || size > data.size()) return false;
		b.packet.assign(data.data(), size);
		data.remove_prefix(size);
		for (auto &byte : b.proof) byte = static_cast<uint8_t>(Get(1));
		return ok;
	}
};
}

std::string Encode(const Packet &p)
{
	if (!ValidHeader(p) || !ValidBody(p)) return {};
	std::string out(kMagic);
	Put(out, kVersion, 1);
	Put(out, static_cast<uint8_t>(p.kind), 1);
	Put(out, p.seat, 1);
	Put(out, p.mask, 1);
	Put(out, p.lobby, 8);
	Put(out, p.match, 8);
	switch (p.kind) {
	case Kind::Ready:
		for (uint16_t cost : p.costs) Put(out, cost, 2);
		out.append(reinterpret_cast<const char *>(p.publicKey.data()), p.publicKey.size());
		break;
	case Kind::Open:
		Put(out, p.remaining, 1);
		Put(out, p.owner, 1);
		Put(out, p.coordinator, 1);
		Put(out, p.decider, 1);
		for (unsigned i = 0; i < kSeats; ++i) {
			if (!Active(p.remaining, i)) continue;
			Put(out, p.roster[i], 8);
			for (uint16_t cost : p.table[i]) Put(out, cost, 2);
			out.append(reinterpret_cast<const char *>(p.keys[i].data()), p.keys[i].size());
		}
		break;
	case Kind::Exclude:
		Put(out, p.remaining, 1);
		Put(out, p.next, 4);
		Put(out, p.oldest, 4);
		break;
	case Kind::Freeze:
	case Kind::Resume:
		Put(out, p.remaining, 1);
		Put(out, p.owner, 1);
		Put(out, p.coordinator, 1);
		Put(out, p.next, 4);
		Put(out, p.history, 8);
		break;
	case Kind::Input:
		PutBatch(out, p.input);
		break;
	case Kind::Replay:
		Put(out, p.remaining, 1);
		[[fallthrough]];
	case Kind::Frame:
		Put(out, p.frame.tick, 4);
		Put(out, p.frame.dropped, 1);
		Put(out, p.frame.inputs.size(), 1);
		for (const Input &b : p.frame.inputs) PutBatch(out, b);
		break;
	case Kind::State:
		Put(out, p.state.tick, 4);
		for (uint32_t c : p.state.counters) Put(out, c, 4);
		Put(out, p.state.turn, 4);
		Put(out, p.state.speed, 4);
		Put(out, p.state.clock, 4);
		break;
	case Kind::Abort:
		Put(out, p.diverged, 1);
		break;
	case Kind::Split:
		Put(out, p.next, 4);
		Put(out, p.failed, 1);
		break;
	case Kind::Verdict:
		Put(out, p.next, 4);
		Put(out, p.remaining, 1);
		Put(out, p.coordinator, 1);
		Put(out, p.decider, 1);
		Put(out, p.round, 1);
		break;
	}
	return out;
}

bool Decode(const std::string &wire, Packet &packet)
{
	if (wire.size() < 24 || wire.size() > kMaxWire || wire.compare(0, 4, kMagic)) return false;
	Reader in{wire};
	in.data.remove_prefix(4);
	if (in.Number(1) != kVersion) return false;
	Packet p;
	p.kind = static_cast<Kind>(in.Number(1));
	p.seat = in.Number(1);
	p.mask = in.Number(1);
	p.lobby = in.Get(8);
	p.match = in.Get(8);
	if (!ValidHeader(p)) return false;
	switch (p.kind) {
	case Kind::Ready:
		for (auto &cost : p.costs) cost = static_cast<uint16_t>(in.Get(2));
		for (auto &byte : p.publicKey) byte = static_cast<uint8_t>(in.Get(1));
		break;
	case Kind::Open:
		p.remaining = in.Number(1);
		p.owner = in.Number(1);
		p.coordinator = in.Number(1);
		p.decider = in.Number(1);
		for (unsigned i = 0; i < kSeats; ++i) {
			if (!Active(p.remaining, i)) continue;
			p.roster[i] = in.Get(8);
			for (auto &cost : p.table[i]) cost = static_cast<uint16_t>(in.Get(2));
			for (auto &byte : p.keys[i]) byte = static_cast<uint8_t>(in.Get(1));
		}
		break;
	case Kind::Exclude:
		p.remaining = in.Number(1);
		p.next = in.Number(4);
		p.oldest = in.Number(4);
		break;
	case Kind::Freeze:
	case Kind::Resume:
		p.remaining = in.Number(1);
		p.owner = in.Number(1);
		p.coordinator = in.Number(1);
		p.next = in.Number(4);
		p.history = in.Get(8);
		break;
	case Kind::Input:
		if (!in.Batch(p.input)) return false;
		break;
	case Kind::Replay:
		p.remaining = in.Number(1);
		[[fallthrough]];
	case Kind::Frame: {
		p.frame.tick = in.Number(4);
		p.frame.dropped = in.Number(1);
		const unsigned count = in.Number(1);
		if (count > kSeats) return false;
		p.frame.inputs.resize(count);
		for (Input &b : p.frame.inputs) {
			if (!in.Batch(b)) return false;
		}
		break;
	}
	case Kind::State: {
		const unsigned tick = in.Number(4);
		if (tick >= INT_MAX) return false;
		p.state.tick = static_cast<int32_t>(tick);
		for (auto &c : p.state.counters) c = in.Number(4);
		p.state.turn = in.Number(4);
		p.state.speed = in.Number(4);
		p.state.clock = in.Number(4);
		p.state.mask = p.mask;
		break;
	}
	case Kind::Abort: {
		const unsigned diverged = in.Number(1);
		if (diverged > 1) return false;
		p.diverged = diverged != 0;
		break;
	}
	case Kind::Split: {
		p.next = in.Number(4);
		const unsigned failed = in.Number(1);
		if (failed > 1) return false;
		p.failed = failed != 0;
		break;
	}
	case Kind::Verdict:
		p.next = in.Number(4);
		p.remaining = in.Number(1);
		p.coordinator = in.Number(1);
		p.decider = in.Number(1);
		p.round = in.Number(1);
		break;
	default:
		return false;
	}
	if (!in.ok || !in.data.empty() || !ValidBody(p)) return false;
	packet = std::move(p);
	return true;
}
}
