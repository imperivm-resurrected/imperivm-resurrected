// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstdint>

// The quickest way to another moment of a match that is watched. Moments are in ms of its clock.
namespace seekplan {
// What each thing takes on this computer, in ms; learned as it happens.
struct Costs {
	double load = 1500;
	double second = 15;
	double ask = 2500;
};

enum class Way { Play, Load, Ask };

// How far the host's copy before a moment usually is from it.
const uint32_t kHostGap = 30000;

inline double Playing(const Costs &costs, uint32_t ms) { return costs.second * ms / 1000.0; }

// `copy` is the moment of the newest copy of this computer at or before the target; with none (`any` false) the match is loaded from its start.
inline Way Choose(const Costs &costs, uint32_t now, uint32_t target, bool any, uint32_t copy, bool host)
{
	const double load = costs.load + Playing(costs, target - (any ? (std::min)(copy, target) : 0));
	const bool play = target >= now && Playing(costs, target - now) <= load;
	const double best = play ? Playing(costs, target - now) : load;
	if (host && costs.ask + costs.load + Playing(costs, (std::min)(target, kHostGap)) < best) return Way::Ask;
	return play ? Way::Play : Way::Load;
}

// One odd measure does not change it much.
inline void Learn(double &cost, double seen, double least, double most)
{
	cost += (std::clamp(seen, least, most) - cost) * 0.3;
}
}
