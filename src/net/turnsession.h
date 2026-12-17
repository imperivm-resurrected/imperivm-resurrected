// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/syncdiag.h"
#include "net/turnelection.h"
#include "net/turnqueue.h"
#include "net/turnwire.h"

namespace turns {
struct Room {
	uint64_t lobby = 0, match = 0;
	// The initial Steam owner. Session tracks ownership changes independently.
	unsigned local = 0, host = 0;
	std::array<uint64_t, kSeats> roster{};
	LinkCosts costs{};
};

class Session {
public:
	bool Start(const Room &room, unsigned tick, uint64_t now);
	bool Receive(uint64_t peer, const std::string &wire, uint64_t now);
	bool Observe(unsigned mask, unsigned owner, uint64_t now);
	bool Migrating() const { return (move_.frozen & (1u << room_.local)) != 0; }
	unsigned Mask() const { return mask_; }
	unsigned Destinations() const { return Migrating() ? move_.remaining : mask_; }
	unsigned Recipients(const std::string &wire) const;
	unsigned Excluded() const { return excluded_; }
	bool Removed() const { return (excluded_ & (1u << room_.local)) != 0; }
	unsigned QueuedFrames() const { return static_cast<unsigned>(frames_.size()); }
	bool HasInputCredit() const;
	unsigned Owner() const { return room_.host; }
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
		unsigned seen = 0, firstSeat = 0;
	};
	bool Fail(const std::string &reason);
	bool Broadcast(Packet packet);
	bool Accept(Packet packet, uint64_t now);
	bool Confirm(unsigned seat, unsigned candidate, uint64_t now);
	bool CheckState(unsigned seat, const SyncSnapshot &state);
	bool CheckDeadline();
	bool Exclude(const Packet &p);
	void LeaveLocally();
	bool AdvanceClock(uint64_t now);
	bool ConfirmInputs(const Frame &frame) const;
	struct Migration {
		unsigned remaining = 0, owner = 0, frozen = 0, resumed = 0;
		Election election;
		std::array<unsigned, kSeats> at{};
		unsigned source = kSeats, target = 0, cursor = 0, sender = kSeats;
		uint64_t digest = 0;
		unsigned end = 0;
		std::deque<Frame> replay;
		std::deque<Packet> future;
	};
	bool Marker(const Packet &p, uint64_t now);
	bool Replay(Packet p);
	bool Migrate(uint64_t now);
	bool FinishMigration(uint64_t now);
	void Remember(const Frame &frame);
	bool CreateKey(Proof &publicKey);
	bool Sign(Input &in) const;
	bool Verify(const Input &in) const;
	struct Keys;
	std::shared_ptr<Keys> keys_;
	std::array<Proof, kSeats> publicKeys_{};

	Migration move_;
	std::deque<Frame> history_;
	uint64_t digest_ = 14695981039346656037ull;
	unsigned observed_ = 0, owner_ = 0;
	uint64_t since_ = 0;

	Room room_;
	CostTable costs_{};
	Election election_;
	unsigned proposed_ = kSeats, confirmed_ = 0;
	// Input/state packets from a third peer can overtake an exclusion.
	// Keep their wire roster stable until the next ordinary migration.
	unsigned wireMask_ = 0, excluded_ = 0;
	unsigned mask_ = 0, ready_ = 0, localSeq_ = 0, checked_ = 0, first_ = 0;
	uint64_t time_ = 0, last_ = 0, progress_ = 0;
	bool running_ = false, inTick_ = false;
	TurnQueue queue_;
	Receiver receiver_;
	std::array<std::deque<Input>, kSeats> inputs_;
	std::array<std::deque<Proof>, kSeats> awaitingDirect_;
	std::array<unsigned, kSeats> sequences_{}, nextState_{};
	std::deque<Frame> frames_;
	std::map<unsigned, Check> checks_;
	std::vector<std::string> output_;
	std::string error_;
};
}
