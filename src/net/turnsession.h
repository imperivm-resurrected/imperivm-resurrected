// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "core/syncdiag.h"
#include "net/turnelection.h"
#include "net/turnqueue.h"
#include "net/turnwire.h"

namespace turns {
struct Room {
	uint64_t lobby = 0, match = 0;
	// host is always the Steam owner. Election never changes this seat.
	unsigned local = 0, host = 0;
	std::array<uint64_t, kSeats> roster{};
	LinkCosts costs{};
};

class Session {
public:
	bool Start(const Room &room, unsigned tick, uint64_t now);
	bool Receive(uint64_t peer, const std::string &wire, uint64_t now);
	bool Submit(Input input, uint64_t now);
	// A false return without a failure means the game should poll again.
	bool Next(uint64_t now, Frame &frame);
	bool Record(const SyncSnapshot &state);
	void Abort(const std::string &reason);
	const std::string &Error() const { return error_; }
	unsigned Checked() const { return checked_; }
	unsigned Coordinator() const { return election_.seat; }
	const char *ElectionReason() const { return election_.reason; }
	bool Started() const { return mask_ != 0; }
	std::vector<std::string> TakeOutput();

private:
	struct Check {
		SyncSnapshot state;
		unsigned seen = 0;
	};
	bool Fail(const std::string &reason);
	bool Broadcast(Packet packet);
	bool Accept(Packet packet, uint64_t now);
	bool Confirm(unsigned seat, unsigned candidate, uint64_t now);
	bool CheckState(unsigned seat, const SyncSnapshot &state);
	bool AdvanceClock(uint64_t now);
	bool Matches(const Frame &frame) const;

	Room room_;
	CostTable costs_{};
	Election election_;
	unsigned proposed_ = kSeats, confirmed_ = 0;
	unsigned mask_ = 0, ready_ = 0, localSeq_ = 0, checked_ = 0, first_ = 0;
	uint64_t time_ = 0, last_ = 0, progress_ = 0;
	bool running_ = false, inTick_ = false;
	TurnQueue queue_;
	Receiver receiver_;
	std::array<std::deque<Input>, kSeats> inputs_;
	std::array<unsigned, kSeats> sequences_{}, nextState_{};
	std::deque<Frame> frames_;
	std::map<unsigned, Check> checks_;
	std::vector<std::string> output_;
	std::string error_;
};
}
