// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>

struct LinePoint {
	int x, y;
};

// Whether the game's IntersectSegments 0040aab0 (a to b, p to q) says that two segments meet, by the same whole numbers. Two on the same
// line meet for it wherever they are, unless the line is level or upright. The boxes come first: most of a map's lines are far away.
inline bool SegmentsMeet(LinePoint a, LinePoint b, LinePoint p, LinePoint q)
{
	const int abx = a.x - b.x, aby = a.y - b.y, pqx = p.x - q.x, qpy = q.y - p.y;
	const int d = abx * qpy + aby * pqx;
	if (d != 0) {
		if ((std::max)(p.x, q.x) < (std::min)(a.x, b.x) || (std::min)(p.x, q.x) > (std::max)(a.x, b.x) || (std::max)(p.y, q.y) < (std::min)(a.y, b.y) ||
			(std::min)(p.y, q.y) > (std::max)(a.y, b.y)) {
			return false;
		}
		const int u = (q.x - b.x) * qpy + (q.y - b.y) * pqx;
		if (d > 0 ? u < 0 || u > d : u > 0 || u < d) return false;
		const int v = (b.y - a.y) * (q.x - b.x) + (q.y - b.y) * abx;
		return d > 0 ? v >= 0 && v <= d : v <= 0 && v >= d;
	}
	if (abx == 0 && p.x == a.x) {
		const int lo = (std::min)(a.y, b.y), hi = (std::max)(a.y, b.y);
		return (lo <= p.y && p.y <= hi) || (lo <= q.y && q.y <= hi);
	}
	if (aby == 0 && p.y == a.y) {
		const int lo = (std::min)(a.x, b.x), hi = (std::max)(a.x, b.x);
		return (lo <= p.x && p.x <= hi) || (lo <= q.x && q.x <= hi);
	}
	return (q.y - b.y) * abx - (q.x - b.x) * aby == 0 || (p.y - b.y) * abx - (p.x - b.x) * aby == 0;
}
