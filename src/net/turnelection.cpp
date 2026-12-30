// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/turnelection.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace turns {
void LinkHistory::Add(int ping, float quality)
{
	Sample sample;
	if (ping >= 0) {
		sample.ping = std::clamp(ping, 1, int(UINT16_MAX));
		// A loss of one percentage point in the quality estimate costs 5 ms.
		if (quality >= 0 && quality <= 1) sample.penalty = static_cast<unsigned>((1 - quality) * 500 + 0.5f);
	}
	samples_[next_] = sample;
	next_ = (next_ + 1) % kSamples;
}

uint16_t LinkHistory::Cost() const
{
	unsigned count = 0, total = 0, delta = 0, prev = 0;
	for (unsigned i = 0; i < kSamples; ++i) {
		const Sample &sample = samples_[(next_ + i) % kSamples];
		if (!sample.ping) continue;
		if (prev) delta += prev > sample.ping ? prev - sample.ping : sample.ping - prev;
		prev = sample.ping;
		total += sample.ping + sample.penalty;
		++count;
	}
	if (!count) return 0;
	const unsigned jitter = count > 1 ? delta / (count - 1) : 0;
	return static_cast<uint16_t>((std::min)((total + count / 2) / count + jitter, unsigned(UINT16_MAX)));
}

Election Elect(unsigned mask, unsigned owner, const CostTable &costs)
{
	if (owner >= kSeats || !(mask & (1u << owner)) || mask >= (1u << kSeats)) return {};
	const unsigned others = mask & ~(1u << owner);
	if (!(others & (others - 1))) return {owner, "fewer than three players"};
	std::array<unsigned, kSeats> scores{};
	unsigned players = 0, best = owner;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!(mask & (1u << i))) continue;
		++players;
		unsigned worst = 0;
		for (unsigned j = 0; j < kSeats; ++j) {
			if (i == j || !(mask & (1u << j))) continue;
			const unsigned link = (std::max)(costs[i][j], costs[j][i]);
			// A missing pair would make its two endpoints look artificially cheap.
			if (!link) return {owner, "missing link data"};
			scores[i] += link;
			worst = (std::max)(worst, link);
		}
		// Count the worst link twice, since everyone needs the coordinator's frames.
		scores[i] += worst;
		if (players == 1 || scores[i] < scores[best]) best = i;
	}
	// Require 5 ms of improvement per weighted link to avoid switching for noise.
	if (scores[best] == scores[owner]) return {owner, "owner has best or equal score"};
	if (scores[best] + 5 * players > scores[owner]) return {owner, "improvement below threshold"};
	return {best, "better connections"};
}
}
