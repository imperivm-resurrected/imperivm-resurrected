// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>

// When to show what a simulation did. Its states come at uneven times (many at once after a tick that took long), each with the tick it is of;
// they are shown a little later than the steady pace they follow, as late as the latest of the last second came, so there is always a next
// one to move to and what moves does so evenly. Times are in ms.
class Playout {
public:
	void Clear()
	{
		marks_.clear();
		playing_ = false;
	}

	// The state of `tick` came at `at`.
	void Add(double at, double tick)
	{
		if (!marks_.empty() && (tick < marks_.back().tick || at < marks_.back().at || at - marks_.back().at > kGoneMs)) Clear();
		if (marks_.empty() || tick > marks_.back().tick) movedAt_ = at;
		// Paused: its pace is measured anew when it goes on.
		if (at - movedAt_ > kStillMs) Clear();
		marks_.push_back({at, tick});
		while (marks_.back().at - marks_.front().at > kWindowMs) marks_.pop_front();
		Measure();
	}

	// The tick to show at `now`: never before the one shown last nor past the last that came.
	double At(double now)
	{
		if (marks_.empty()) return 0;
		const double newest = marks_.back().tick;
		if (rate_ <= 0) {
			shown_ = newest;
			shownAt_ = now;
			playing_ = true;
			return shown_;
		}
		const double wanted = rate_ * (now - delay_) + offset_;
		if (!playing_ || std::fabs(wanted - shown_) > rate_ * kJumpMs) {
			shown_ = playing_ ? (std::max)(shown_, wanted) : wanted;
			playing_ = true;
		}
		else {
			const double dt = (std::max)(0.0, now - shownAt_);
			const double next = shown_ + rate_ * dt;
			shown_ = (std::max)(shown_, next + (wanted - next) * (1 - std::exp(-dt / kSettleMs)));
		}
		shownAt_ = now;
		shown_ = (std::min)(shown_, newest);
		return shown_;
	}

	double DelayMs() const { return rate_ > 0 ? delay_ : 0; }

private:
	static constexpr double kWindowMs = 1000, kLeastMs = 100, kStillMs = 120, kGoneMs = 500, kMostDelayMs = 70, kSettleMs = 200, kJumpMs = 250;

	struct Mark {
		double at, tick;
	};

	// The pace, the line no state came before, and how late after it the next one came at most.
	void Measure()
	{
		const Mark &first = marks_.front(), &last = marks_.back();
		rate_ = last.at - first.at >= kLeastMs ? (last.tick - first.tick) / (last.at - first.at) : 0;
		if (rate_ <= 0) return;
		offset_ = first.tick - rate_ * first.at;
		for (const Mark &m : marks_) offset_ = (std::max)(offset_, m.tick - rate_ * m.at);
		delay_ = 0;
		for (size_t i = 1; i < marks_.size(); i++) delay_ = (std::max)(delay_, marks_[i].at - (marks_[i - 1].tick - offset_) / rate_);
		delay_ = (std::min)(delay_, kMostDelayMs);
	}

	std::deque<Mark> marks_;
	double rate_ = 0, offset_ = 0, delay_ = 0, movedAt_ = 0;
	double shown_ = 0, shownAt_ = 0;
	bool playing_ = false;
};
