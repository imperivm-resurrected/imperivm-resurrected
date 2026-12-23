// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/turnlag.h"

#include <algorithm>

namespace turns {
void LagBoard::Start(unsigned tick, unsigned local)
{
	*this = LagBoard();
	head_ = tick;
	local_ = local;
	for (Player &p : players_) p.next = tick;
}

unsigned LagBoard::Since(unsigned tick, uint64_t clock) const
{
	const unsigned kept = head_ - tick > kKept ? head_ - kKept : tick;
	const uint64_t at = turns_[kept % kKept].at;
	return clock > at ? static_cast<unsigned>((std::min<uint64_t>)(clock - at, 60000)) : 0;
}

void LagBoard::Raise(Player &p, unsigned ms, uint64_t clock)
{
	while (!p.peaks.empty() && p.peaks.back().ms <= ms) p.peaks.pop_back();
	while (!p.peaks.empty() && clock - p.peaks.front().at >= kPeakMs) p.peaks.pop_front();
	p.peaks.push_back({clock, ms});
}

void LagBoard::Note(const std::array<unsigned, kSeats> &next, unsigned mask, uint64_t now)
{
	const bool steady = last_ && now - last_ <= kSteadyMs;
	if (last_ && !steady) still_ += now - last_;
	last_ = now;
	const uint64_t clock = now - still_;
	const bool here = local_ < kSeats && (mask & (1u << local_));
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!(mask & (1u << i))) continue;
		for (; head_ < next[i]; ++head_) turns_[head_ % kKept] = {clock, steady && here && head_ < next[local_]};
	}
	for (unsigned i = 0; i < kSeats; ++i) {
		Player &p = players_[i];
		if (!(mask & (1u << i)) || next[i] <= p.next) continue;
		const unsigned oldest = p.next, newest = next[i] - 1;
		p.next = next[i];
		p.seen = true;
		const unsigned took = Since(newest, clock);
		if (steady && (i == local_ || turns_[newest % kKept].mine)) {
			p.way = p.measured ? (std::min)(p.way, took) : took;
			p.measured = true;
		}
		const unsigned most = Since(oldest, clock);
		Raise(p, most > p.way ? most - p.way : 0, clock);
	}
	// The match went on without this computer while it stood still.
	if (!steady && here && players_[local_].seen && head_ > next[local_]) Raise(players_[local_], (head_ - next[local_]) * kStepMs, clock);
}

int LagBoard::Behind(unsigned seat, uint64_t now) const
{
	if (seat >= kSeats || !players_[seat].seen) return -1;
	const Player &p = players_[seat];
	const uint64_t clock = (std::min)(now, last_ + kSteadyMs) - still_;
	unsigned ms = 0;
	// A turn others have run and this player has not, or not said so yet.
	if (p.next < head_) {
		const unsigned pending = Since(p.next, clock);
		if (pending > p.way) ms = pending - p.way;
	}
	for (const Peak &peak : p.peaks) {
		if (clock - peak.at < kPeakMs) ms = (std::max)(ms, peak.ms);
	}
	return static_cast<int>(ms);
}
}
