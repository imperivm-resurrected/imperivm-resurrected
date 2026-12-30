// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "net/turnqueue.h"

#include <array>
#include <cstdint>

namespace turns {
using LinkCosts = std::array<uint16_t, kSeats>;
using CostTable = std::array<LinkCosts, kSeats>;

class LinkHistory {
public:
	void Add(int ping, float quality);
	uint16_t Cost() const;

private:
	struct Sample {
		unsigned ping = 0, penalty = 0;
	};
	static constexpr unsigned kSamples = 10;
	std::array<Sample, kSamples> samples_{};
	unsigned next_ = 0;
};

struct Election {
	unsigned seat = kSeats;
	const char *reason = "invalid roster";
};

// Each row is reported by the corresponding seat. Zero means no measurement.
Election Elect(unsigned mask, unsigned owner, const CostTable &costs);
}
