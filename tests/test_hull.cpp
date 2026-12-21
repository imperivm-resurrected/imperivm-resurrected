// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/hull.h"

namespace {
int g_checks = 0, g_failed = 0;

void Check(bool ok, const char *what)
{
	g_checks++;
	if (ok) return;
	g_failed++;
	printf("FAILED: %s\n", what);
}

bool Inside(const std::vector<HullPoint> &hull, const HullPoint &p, float slack)
{
	for (size_t i = 0; i < hull.size(); i++) {
		if (HullTurn(hull[i], hull[(i + 1) % hull.size()], p) < -slack) return false;
	}
	return true;
}
}

int main()
{
	Check(ConvexHull({}, 16).empty(), "nothing has no hull");
	Check(ConvexHull({{1, 1}, {1, 1}}, 16).size() == 1, "a point repeated is one");
	Check(ConvexHull({{0, 0}, {1, 1}, {2, 2}, {3, 3}}, 16).size() < 3, "points in a line have no area");
	const std::vector<HullPoint> square = ConvexHull({{0, 0}, {4, 0}, {4, 4}, {0, 4}, {2, 2}, {2, 0}, {4, 2}}, 16);
	Check(square.size() == 4, "a square has four corners, without those inside or on its sides");
	srand(7);
	for (int round = 0; round < 200; round++) {
		std::vector<HullPoint> points;
		for (int i = 0; i < 120; i++) points.push_back({static_cast<float>(rand() % 1200), static_cast<float>(rand() % 900)});
		const std::vector<HullPoint> whole = ConvexHull(points, 1000), few = ConvexHull(points, 16);
		bool holds = true, turns = true;
		for (const HullPoint &p : points) holds = holds && Inside(whole, p, 0);
		for (size_t i = 0; i < few.size(); i++) turns = turns && HullTurn(few[i], few[(i + 1) % few.size()], few[(i + 2) % few.size()]) > 0;
		Check(holds, "every point is in the hull");
		Check(few.size() >= 3 && few.size() <= 16, "no more corners than asked for");
		std::vector<HullPoint> small = few;
		const float grow = RoundHull(small);
		bool held = small.size() >= 3 && small.size() <= few.size();
		for (const HullPoint &p : few) held = held && HullDistance(small, p) <= grow + 0.01f;
		Check(held, "the rounder shape holds the hull");
		Check(ShrinkHull(few, 5000).empty(), "nothing is left of a hull shrunk too much");
		Check(turns, "it still turns one way with corners left out");
	}
	printf("hull: %d checks, %d failed\n", g_checks, g_failed);
	return g_failed ? 1 : 0;
}
