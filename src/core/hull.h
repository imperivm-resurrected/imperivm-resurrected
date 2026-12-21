// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

struct HullPoint {
	float x = 0, y = 0;
};

// Twice the area of the triangle a, b, c, positive when they turn the way the hull does.
inline float HullTurn(const HullPoint &a, const HullPoint &b, const HullPoint &c)
{
	return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

// The convex hull of the points, in order round it and without points in line. With more than `most` corners, those that take the least
// area with them are left out. Fewer than three corners when the points are all in a line.
inline std::vector<HullPoint> ConvexHull(std::vector<HullPoint> points, size_t most)
{
	const auto before = [](const HullPoint &a, const HullPoint &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); };
	const auto same = [](const HullPoint &a, const HullPoint &b) { return a.x == b.x && a.y == b.y; };
	std::sort(points.begin(), points.end(), before);
	points.erase(std::unique(points.begin(), points.end(), same), points.end());
	if (points.size() < 3) return points;
	std::vector<HullPoint> hull;
	for (int side = 0; side < 2; side++) {
		const size_t from = hull.size();
		for (const HullPoint &p : points) {
			while (hull.size() >= from + 2 && HullTurn(hull[hull.size() - 2], hull.back(), p) <= 0) hull.pop_back();
			hull.push_back(p);
		}
		// The last of each side is the first of the other.
		hull.pop_back();
		std::reverse(points.begin(), points.end());
	}
	while (hull.size() > std::max<size_t>(most, 3)) {
		size_t least = 0;
		float area = 0;
		for (size_t i = 0; i < hull.size(); i++) {
			const float a = HullTurn(hull[(i + hull.size() - 1) % hull.size()], hull[i], hull[(i + 1) % hull.size()]);
			if (i && a >= area) continue;
			area = a;
			least = i;
		}
		hull.erase(hull.begin() + static_cast<ptrdiff_t>(least));
	}
	return hull;
}

// What is left of the hull with every side moved in by `by`: empty when nothing is.
inline std::vector<HullPoint> ShrinkHull(const std::vector<HullPoint> &hull, float by)
{
	std::vector<HullPoint> left = hull, cut;
	for (size_t i = 0; i < hull.size() && !left.empty(); i++) {
		const HullPoint &a = hull[i], &b = hull[(i + 1) % hull.size()];
		const float length = std::hypot(b.x - a.x, b.y - a.y);
		if (length <= 0) continue;
		cut.clear();
		for (size_t k = 0; k < left.size(); k++) {
			const HullPoint &p = left[k], &q = left[(k + 1) % left.size()];
			const float dp = HullTurn(a, b, p) / length - by, dq = HullTurn(a, b, q) / length - by;
			if (dp >= 0) cut.push_back(p);
			if ((dp >= 0) != (dq >= 0)) cut.push_back({p.x + (q.x - p.x) * dp / (dp - dq), p.y + (q.y - p.y) * dp / (dp - dq)});
		}
		left.swap(cut);
	}
	return left;
}

// How far the point is from the hull, 0 inside.
inline float HullDistance(const std::vector<HullPoint> &hull, const HullPoint &p)
{
	float nearest = -1;
	bool inside = hull.size() > 2;
	for (size_t i = 0; i < hull.size(); i++) {
		const HullPoint &a = hull[i], &b = hull[(i + 1) % hull.size()];
		const float ex = b.x - a.x, ey = b.y - a.y, length = ex * ex + ey * ey;
		const float t = length > 0 ? std::clamp(((p.x - a.x) * ex + (p.y - a.y) * ey) / length, 0.0f, 1.0f) : 0.0f;
		const float d = std::hypot(p.x - a.x - ex * t, p.y - a.y - ey * t);
		if (nearest < 0 || d < nearest) nearest = d;
		if (HullTurn(a, b, p) < 0) inside = false;
	}
	return inside ? 0 : std::max(nearest, 0.0f);
}

// A rounder shape that holds the hull: the hull becomes a smaller one, and the result is how much that one has to grow to hold it.
inline float RoundHull(std::vector<HullPoint> &hull)
{
	// How far in the middle is.
	float in = 0, out = 0;
	for (const HullPoint &p : hull) out = std::max(out, std::hypot(p.x - hull[0].x, p.y - hull[0].y));
	for (int i = 0; i < 12; i++) {
		const float half = (in + out) / 2;
		(ShrinkHull(hull, half).size() < 3 ? out : in) = half;
	}
	const std::vector<HullPoint> less = ShrinkHull(hull, in * 0.6f);
	if (less.size() < 3 || less.size() > hull.size()) return 0;
	float grow = 0;
	for (const HullPoint &p : hull) grow = std::max(grow, HullDistance(less, p));
	hull = less;
	return grow;
}
