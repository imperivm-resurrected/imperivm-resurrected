// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldpick.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace {
// How many pixels of the screen around the point still count when nothing is at it: enough for a soldier seen from afar, few enough that the
// cursor lets go of it as the mouse leaves (the game's own were 10).
const float kReach = 5;
const float kLeastZ = 0.01f;
const int kAround[8][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
// A sentry is over the wall it stands on.
const int kSentryZ = 1000000000;

struct Best {
	int index = -1;
	std::tuple<int, int, int> order;
};

void Look(const std::vector<WorldPickable> &all, int x, int y, const std::function<int(int, int, int)> &hit, Best &best)
{
	for (int i = 0; i < static_cast<int>(all.size()); i++) {
		const WorldPickable &o = all[i];
		if (x < o.left || x >= o.right || y < o.top || y >= o.bottom) continue;
		const int z = hit(i, x, y);
		if (z == kNoPick) continue;
		const std::tuple<int, int, int> order(o.sentry ? kSentryZ : z, o.y, o.x);
		if (best.index >= 0 && order <= best.order) continue;
		best.index = i;
		best.order = order;
	}
}
}

float WorldPickReach(float z) { return kReach / std::max(z, kLeastZ); }

int WorldPickAmong(const std::vector<WorldPickable> &all, int px, int py, int mx, int my, float z, const std::function<int(int, int, int)> &hit)
{
	Best best;
	Look(all, px, py, hit, best);
	int stands = -1;
	long long least = 0;
	for (int i = 0; i < static_cast<int>(all.size()); i++) {
		const WorldPickable &o = all[i];
		const long long dx = o.x - mx, dy = o.y - my, far2 = dx * dx + dy * dy;
		if (far2 >= static_cast<long long>(o.radius) * o.radius || (stands >= 0 && far2 >= least)) continue;
		stands = i;
		least = far2;
	}
	if (best.index >= 0 && (stands < 0 || all[best.index].y > all[stands].y)) return best.index;
	if (stands >= 0) return stands;
	// Its first half goes first: the nearer of two around.
	const float reach = WorldPickReach(z);
	for (float r : {reach * 0.5f, reach}) {
		const int step = std::max(1, static_cast<int>(std::lround(r)));
		for (const auto &d : kAround) Look(all, px + d[0] * step, py + d[1] * step, hit, best);
		if (best.index >= 0) return best.index;
	}
	return -1;
}
