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
using Proof = std::array<uint8_t, 64>;

struct Input {
	unsigned seat = 0, sequence = 0, commands = 0;
	std::string packet;
	Proof proof{};
};
struct Frame {
	unsigned tick = 0;
	std::vector<Input> inputs;
};

// The coordinator timestamps arrivals. Sender clocks never participate in a deadline.
class TurnQueue {
public:
	bool Start(unsigned mask, unsigned firstTick, uint64_t now, const std::array<unsigned, kSeats> &consumed = {});
	bool Submit(Input input, uint64_t now);
	bool Due(uint64_t now) const;
	bool Pop(uint64_t now, Frame &frame);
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
