// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "core/syncdiag.h"
#include "net/turnelection.h"
#include "net/turnqueue.h"

namespace turns {
// Ready says that a player is there and brings their key and links. Open says who plays, once one of them has heard the others: whoever gets
// it passes it on. Split says that the players' games are no longer the same, and Verdict whose copy everybody loads; both are passed on too.
enum class Kind : uint8_t { Ready = 1, Input, Frame, State, Abort, Open, Freeze, Replay, Resume, Exclude, Split, Verdict };

struct Packet {
	Kind kind = Kind::Ready;
	uint64_t lobby = 0, match = 0;
	unsigned seat = 0, mask = 0;
	std::array<uint64_t, kSeats> roster{};
	unsigned owner = 0, coordinator = 0;
	unsigned remaining = 0, next = 0, oldest = 0;
	uint64_t history = 0;
	LinkCosts costs{};
	Proof publicKey{};
	// With an Open: who decided it, and what the Ready of each player in it brought.
	unsigned decider = 0;
	CostTable table{};
	std::array<Proof, kSeats> keys{};
	Input input;
	Frame frame;
	SyncSnapshot state;
	// With an Abort: the sender saw that the players' games differ, which ends the match for everybody.
	bool diverged = false;
	// Split: the turn of the difference is `next`, and whether the sender could not give their copy. Verdict: `remaining` is who has the
	// copy chosen, `coordinator` who gives it (kSeats: nobody, and the match closes), and `round` grows with each donor.
	bool failed = false;
	unsigned round = 0;
};

// Header, the seats a replay is for, tick, who is out and count, then one length-prefixed batch per seat.
inline constexpr unsigned kMaxWire = 24 + 7 + kSeats * (kMaxPacket + kMaxBatches * (9 + sizeof(Proof)));

// Invalid packets encode as an empty string. Decode leaves its output unchanged
// on error. The caller must bind the header to the current match and Steam peer.
std::string Encode(const Packet &packet);
bool Decode(const std::string &wire, Packet &packet);
}
