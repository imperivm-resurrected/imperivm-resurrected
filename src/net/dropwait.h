// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

#include "net/turnqueue.h"

namespace turns {
// The match stops with the game's own pause for a player who drops, until they come back or their time is over. The time is counted in
// turns, which go on during a pause, and everything here comes from the turns and the game's state: every computer stops and goes on at the
// same one without asking the others.
class DropWait {
public:
	static constexpr unsigned kMs = 120000;
	static constexpr unsigned kTurns = kMs / kStepMs;

	// The orders of a turn that cannot wait for the match to go on, because a paused game keeps them for later: Runs lets the match run for
	// one turn, Back ends the wait.
	enum class Order { None, Runs, Back };

	struct Turn {
		unsigned tick = 0;
		bool paused = false;
		// A player asked to pause or to go on.
		bool toggled = false;
		// Who is told to have dropped on this turn, still among the people. Playing: neither defeated nor surrendered. People: of those, whom
		// no AI plays for.
		unsigned dropped = 0, playing = 0, people = 0;
		// The match has more than two players, for whom it waits only the first time each one drops.
		bool several = true;
		// Nobody else is in the match: the game leaves this computer's orders for the turn after.
		bool alone = false;
		Order order = Order::None;
	};

	struct Record {
		unsigned used = 0;
		bool several = false;
		std::array<uint16_t, kSeats> left{};
	};

	// Whether the match has to be paused after this turn.
	bool Step(const Turn &t)
	{
		const bool waiting = Waiting();
		if (!waiting) paused_ = t.paused;
		if (t.toggled) paused_ = !waiting && !paused_;
		several_ |= t.several;
		if (again_) Resume(t.tick);
		for (unsigned i = 0; i < kSeats; ++i) {
			const unsigned bit = 1u << i;
			if (off_ || !(t.dropped & bit) || (several_ && (used_ & bit))) continue;
			used_ |= bit;
			until_[i] = t.tick + kTurns;
		}
		if (t.order == Order::Back && Waiting()) {
			for (unsigned i = 0; i < kSeats; ++i) left_[i] = static_cast<uint16_t>(until_[i] > t.tick ? until_[i] - t.tick : 0);
			until_ = {};
			paused_ = false;
		}
		const bool someone = (t.people & ~t.dropped) != 0;
		for (unsigned i = 0; i < kSeats; ++i) {
			if (!someone || !(t.playing & (1u << i)) || t.tick >= until_[i]) until_[i] = 0;
		}
		if (!Waiting()) return paused_;
		// A pause from before goes with the wait: whoever asked for it may be the one who dropped.
		if (!waiting) paused_ = false;
		const bool order = t.order == Order::Runs;
		return !(t.paused ? order || t.dropped : order && t.alone);
	}

	bool Waiting() const { return Seats() != 0; }
	unsigned Seats() const
	{
		unsigned seats = 0;
		for (unsigned i = 0; i < kSeats; ++i) {
			if (until_[i]) seats |= 1u << i;
		}
		return seats;
	}
	// The turns until nobody is waited for any more.
	unsigned Left(unsigned tick) const
	{
		const unsigned until = *std::max_element(until_.begin(), until_.end());
		return until > tick ? until - tick : 0;
	}
	// The only player left pauses, or goes on, at once and not with a turn: during a wait it is for when it ends.
	bool Hold(bool paused)
	{
		if (!Waiting()) return false;
		paused_ = paused;
		return true;
	}
	// The return that ended the wait came to nothing: from the next turn on, the time that was left.
	void Again() { again_ = true; }
	// There is no way back into this match.
	void Off() { off_ = true; }

	// For the match that everybody loads again: because the player of `back` comes in, whose return ended the wait, or for another reason
	// (kSeats) with the wait still going on at `tick`.
	Record Save(unsigned back, unsigned tick) const
	{
		Record r{used_, several_, left_};
		for (unsigned i = 0; i < kSeats; ++i) {
			if (until_[i] > tick) r.left[i] = static_cast<uint16_t>(until_[i] - tick);
		}
		if (back < kSeats) r.left[back] = 0;
		return r;
	}
	void Restore(const Record &r)
	{
		*this = DropWait{};
		used_ = r.used & ((1u << kSeats) - 1);
		several_ = r.several;
		for (unsigned i = 0; i < kSeats; ++i) left_[i] = (std::min)(r.left[i], static_cast<uint16_t>(kTurns));
		again_ = true;
	}

private:
	void Resume(unsigned tick)
	{
		for (unsigned i = 0; i < kSeats; ++i) {
			if (left_[i]) until_[i] = tick + left_[i];
		}
		left_ = {};
		again_ = false;
	}

	unsigned used_ = 0;
	// The turn on which each one's time is over, and what was left of it when a return ended the wait.
	std::array<unsigned, kSeats> until_{};
	std::array<uint16_t, kSeats> left_{};
	// What the players themselves want.
	bool paused_ = false;
	bool again_ = false, off_ = false;
	// Also in a match loaded again with fewer of them.
	bool several_ = false;
};
}
