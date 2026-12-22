// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "game/worldnear.h"

int main()
{
	WorldNearShow s;
	// Nothing until all in view are there, then all together.
	s.Step(0, 90, false, 100);
	s.Step(60, 90, false, 200);
	CHECK(!s.on);
	s.Step(90, 90, false, 300);
	CHECK(s.on);
	CHECK_EQ(static_cast<int>(s.From(110)), 300);
	CHECK_EQ(static_cast<int>(s.From(300)), 300);
	// Those that come later, at the edges, each on its own; the rest stay as they are.
	s.Step(80, 95, false, 400);
	CHECK(s.on);
	CHECK_EQ(static_cast<int>(s.From(410)), 410);
	CHECK_EQ(static_cast<int>(s.From(110)), 300);
	s.Step(95, 95, false, 500);
	CHECK_EQ(static_cast<int>(s.From(110)), 300);
	// With most of the view missing it starts again.
	s.Step(20, 95, false, 600);
	CHECK(!s.on);
	s.Step(95, 95, false, 700);
	CHECK(s.on);
	CHECK_EQ(static_cast<int>(s.From(410)), 700);
	// After a jump, or before the first picture, nothing comes in little by little.
	s.Step(20, 40, true, 800);
	CHECK(s.on);
	CHECK_EQ(static_cast<int>(s.From(790)), 0);
	s.Step(0, 0, true, 900);
	CHECK(!s.on);
	return test::Summary("worldnear");
}
