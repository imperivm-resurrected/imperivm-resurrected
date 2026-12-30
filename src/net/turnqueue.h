// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace turns {
inline constexpr unsigned kSeats = 8;
inline constexpr unsigned kStepMs = 120;
inline constexpr unsigned kMaxPacket = 0x5000;
inline constexpr unsigned kMaxCommands = 256;
inline constexpr unsigned kWindow = 128;
inline constexpr unsigned kInputCredit = 32;
// A turn runs all the orders of a player that have arrived, up to this many batches and to what one of them may carry: given one after
// another or held up on their way, the last one rules at once, as with the game's own turns.
inline constexpr unsigned kMaxBatches = 16;
// Past this many batches on their way, the next orders wait here and travel together.
inline constexpr unsigned kInFlight = 8;
static_assert(kInFlight <= kInputCredit);
// While a player whose computer cannot keep up is this many turns behind and still moving, turns are spaced out so it can recover.
inline constexpr unsigned kSlowBehind = 16;
inline constexpr unsigned kSlowStepMs = 180;
using Proof = std::array<uint8_t, 64>;

struct Input {
	unsigned seat = 0, sequence = 0, commands = 0;
	std::string packet;
	Proof proof{};

	// The native header is the hash (4 bytes), the turn's time (2), the flags (1) and the delay (2). Its flag asks to pause or to resume,
	// and may travel in a batch with no commands.
	bool Pauses() const { return packet.size() > 6 && (packet[6] & 1); }
	bool Valid() const { return (commands || Pauses()) && commands <= kMaxCommands && !packet.empty() && packet.size() <= kMaxPacket; }
};
struct Frame {
	unsigned tick = 0;
	std::vector<Input> inputs;
	// The seats that are out of the match from this turn on, told once: what the game does for a drop changes the match, so every computer
	// has to do it on the same turn, those that recover this one from another player included.
	unsigned dropped = 0;
};

// What a turn has taken so far of one player. A second request to pause would undo the first, so it goes on a turn of its own.
class Share {
public:
	bool Add(const Input &in)
	{
		const unsigned commands = commands_ + in.commands, bytes = bytes_ + static_cast<unsigned>(in.packet.size());
		if (batches_ && (batches_ >= kMaxBatches || commands > kMaxCommands || bytes > kMaxPacket || (pauses_ && in.Pauses()))) return false;
		++batches_;
		commands_ = commands;
		bytes_ = bytes;
		pauses_ = pauses_ || in.Pauses();
		return true;
	}

private:
	unsigned batches_ = 0, commands_ = 0, bytes_ = 0;
	bool pauses_ = false;
};

// The batches of a turn go by seat, each player's in the order they were given, and none takes more than its share.
inline bool InOrder(const std::vector<Input> &inputs)
{
	Share share;
	for (size_t i = 0; i < inputs.size(); ++i) {
		const Input &in = inputs[i];
		if (in.seat >= kSeats || !in.Valid()) return false;
		if (i && in.seat == inputs[i - 1].seat) {
			if (in.sequence != inputs[i - 1].sequence + 1) return false;
		} else {
			if (i && in.seat < inputs[i - 1].seat) return false;
			share = Share{};
		}
		if (!share.Add(in)) return false;
	}
	return true;
}

// The coordinator timestamps arrivals. Sender clocks never participate in a deadline.
class TurnQueue {
public:
	bool Start(unsigned mask, unsigned firstTick, uint64_t now, const std::array<unsigned, kSeats> &consumed = {});
	// `hold` keeps a batch back that long, as if it had taken that much to arrive.
	bool Submit(Input input, uint64_t now, unsigned hold = 0);
	bool Due(uint64_t now) const;
	bool Pop(uint64_t now, Frame &frame, unsigned stepMs = kStepMs);
	bool Reduce(unsigned mask);
	unsigned Next() const { return next_; }

private:
	struct Pending {
		uint64_t arrival;
		Input input;
	};
	std::array<std::deque<Pending>, kSeats> pending_;
	std::array<unsigned, kSeats> last_{};
	unsigned mask_ = 0, next_ = 0;
	uint64_t deadline_ = 0, latest_ = 0;
};

// A valid frame is atomic. An invalid suffix cannot advance earlier seats.
class Receiver {
public:
	bool Start(unsigned mask, unsigned firstTick);
	bool Reduce(unsigned mask);
	const std::array<unsigned, kSeats> &Consumed() const { return last_; }
	bool Accept(const Frame &frame);
	unsigned Next() const { return next_; }
private:
	std::array<unsigned, kSeats> last_{};
	unsigned mask_ = 0, next_ = 0;
};
}
