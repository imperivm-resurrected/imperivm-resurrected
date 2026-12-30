// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <vector>

#include "game/worldpick.h"

namespace {
// The pictures fill their rectangles, all at z 100.
int Pick(const std::vector<WorldPickable> &all, int x, int y, float z)
{
	return WorldPickAmong(all, x, y, x, y, z, [](int, int, int) { return 100; });
}

WorldPickable Box(int left, int top, int right, int bottom)
{
	WorldPickable o;
	o.left = left;
	o.top = top;
	o.right = right;
	o.bottom = bottom;
	o.x = (left + right) / 2;
	o.y = bottom;
	return o;
}

void AtThePoint()
{
	const std::vector<WorldPickable> all = {Box(100, 100, 200, 200), Box(150, 120, 250, 220)};
	CHECK(Pick(all, 110, 110, 1) == 0);
	CHECK(Pick(all, 240, 210, 1) == 1);
	// Both there: the one further down the screen is in front.
	CHECK(Pick(all, 170, 150, 1) == 1);
	CHECK(Pick(all, 600, 600, 1) == -1);
	CHECK(Pick({}, 0, 0, 1) == -1);
}

void Holes()
{
	const std::vector<WorldPickable> all = {Box(100, 100, 200, 200)};
	const auto hole = [](int, int x, int) { return x < 150 ? kNoPick : 5; };
	CHECK(WorldPickAmong(all, 160, 150, 0, 0, 1, hole) == 0);
	CHECK(WorldPickAmong(all, 120, 150, 0, 0, 1, hole) == -1);
	CHECK(WorldPickAmong(all, 145, 150, 0, 0, 1, hole) == 0);
}

void ReachByScreen()
{
	CHECK(WorldPickReach(1) == 5 && WorldPickReach(4) == 1.25f && WorldPickReach(0.1f) > 49 && WorldPickReach(0.1f) < 51);
	const std::vector<WorldPickable> all = {Box(1000, 1000, 1040, 1040)};
	// Four pixels of the screen away and seven, near and from afar.
	CHECK(Pick(all, 1043, 1020, 1) == 0);
	CHECK(Pick(all, 1047, 1020, 1) == -1);
	CHECK(Pick(all, 1080, 1020, 0.1f) == 0);
	CHECK(Pick(all, 1110, 1020, 0.1f) == -1);
	CHECK(Pick(all, 1043, 1020, 4) == -1);
	// Of two around, the nearer.
	const std::vector<WorldPickable> two = {Box(1000, 1000, 1070, 1070), Box(1130, 1000, 1290, 1290)};
	CHECK(Pick(two, 1090, 1030, 0.1f) == 0);
}

void Units()
{
	std::vector<WorldPickable> all = {Box(100, 100, 200, 200), Box(140, 150, 160, 190)};
	all[1].radius = 20;
	all[1].y = 210;
	// Its picture is not at the point, but it stands there, in front of the building.
	const auto building = [](int i, int, int) { return i == 0 ? 100 : kNoPick; };
	CHECK(WorldPickAmong(all, 155, 195, 155, 205, 1, building) == 1);
	CHECK(WorldPickAmong(all, 155, 195, 155, 240, 1, building) == 0);
	// Behind it, the building is what shows.
	all[1].y = 190;
	CHECK(WorldPickAmong(all, 155, 195, 155, 195, 1, building) == 0);
	// A sentry goes before the wall it stands on.
	all[1].radius = 0;
	CHECK(Pick(all, 150, 170, 1) == 0);
	all[1].sentry = true;
	CHECK(Pick(all, 150, 170, 1) == 1);
}
}

int main()
{
	AtThePoint();
	Holes();
	ReachByScreen();
	Units();
	return test::Summary("worldpick");
}
