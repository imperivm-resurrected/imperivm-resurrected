// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// Whether a supply route is really sending: a settlement only lets a mule go when it has enough gold or food to fill it, so a route may be
// set and carry nothing. Times in milliseconds of the game's clock.
struct SupplyFlow {
	// A mule left for where the route goes now, how long ago, and whether it is still on its way with its load.
	bool sent = false, onRoad = false;
	unsigned sinceSent = 0;
	// How long the match has been seen, and what the settlement has of what it has the most: a saved game says nothing of the mules sent before.
	unsigned sinceSeen = 0;
	int stock = 0;
};

// A village of the usual size sends one each 20 s.
const unsigned kSupplyIdleMs = 60000, kSupplyLongestTripMs = 600000;
const int kSupplyLeastLoad = 100;

inline bool SupplyFlows(const SupplyFlow &f)
{
	if (f.sent) return f.sinceSent < kSupplyIdleMs || (f.onRoad && f.sinceSent < kSupplyLongestTripMs);
	return f.sinceSeen < kSupplyIdleMs && f.stock > kSupplyLeastLoad;
}
