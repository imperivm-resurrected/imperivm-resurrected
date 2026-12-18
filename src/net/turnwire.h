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
enum class Kind : uint8_t { Ready = 1, Input, Frame, State, Abort, Confirm, Freeze, Replay, Resume, Exclude };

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
	Input input;
	Frame frame;
	SyncSnapshot state;
};

// Header, tick and count, then one length-prefixed batch per seat.
inline constexpr unsigned kMaxWire = 24 + 5 + kSeats * (9 + kMaxPacket + sizeof(Proof));

// Invalid packets encode as an empty string. Decode leaves its output unchanged
// on error. The caller must bind the header to the current match and Steam peer.
std::string Encode(const Packet &packet);
bool Decode(const std::string &wire, Packet &packet);
}
