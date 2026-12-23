// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cmath>

#include "game/routedots.h"

namespace {
UnitRoutePoint At(float x, float y, bool stop = false, float lookX = 0, float lookY = 0)
{
	UnitRoutePoint p;
	p.x = x;
	p.y = y;
	p.stop = stop;
	p.lookX = lookX;
	p.lookY = lookY;
	return p;
}

// As the unit walks its dots stay where they were: only those it has reached go.
void StayWhileItWalks()
{
	const std::vector<RouteDot> before = LayRouteDots({{At(0, 0), At(300, 0, true)}}, RouteDotView());
	const std::vector<RouteDot> after = LayRouteDots({{At(50, 0), At(300, 0, true)}}, RouteDotView());
	CHECK(before.size() > 20);
	CHECK(after.size() < before.size());
	for (const RouteDot &d : after) {
		bool there = false;
		for (const RouteDot &b : before) there = there || (std::fabs(b.x - d.x) < 0.01f && b.y == d.y && b.r == d.r);
		CHECK(there);
		CHECK(d.x >= 50 + 13.9f);
	}
}

// One large dot where each order ends, none under its arrow, and none out of the picture.
void Stops()
{
	const std::vector<RouteDot> dots = LayRouteDots({{At(0, 0), At(100, 0, true, 1, 0), At(200, 0, true)}}, RouteDotView());
	int large = 0, arrows = 0;
	for (const RouteDot &d : dots) {
		if (d.r > 4) large++;
		if (d.arrow) arrows++;
		CHECK(d.r > 4 || d.x < 100 || d.x > 100 + 4.2f * kRouteArrowTip);
	}
	CHECK(large == 2);
	CHECK(arrows == 1);
	RouteDotView little;
	little.w = 50;
	little.h = 50;
	for (const RouteDot &d : LayRouteDots({{At(0, 0), At(1000, 0, true)}}, little)) CHECK(d.x < 60);
	CHECK(LayRouteDots({{At(5, 5, true)}}, RouteDotView()).empty());
}

// Only where each order ends, and no arrows on the minimap.
void Ends()
{
	RouteDotView view;
	view.endsOnly = true;
	const std::vector<RouteDot> ends = LayRouteDots({{At(0, 0), At(50, 40), At(100, 0, true, 1, 0), At(200, 0, true)}}, view);
	CHECK(ends.size() == 2);
	for (const RouteDot &d : ends) CHECK(d.r > 4 && (d.x == 100 || d.x == 200) && d.arrow == (d.x == 100));
	view.looks = false;
	for (const RouteDot &d : LayRouteDots({{At(0, 0), At(100, 0, true, 1, 0)}}, view)) CHECK(!d.arrow);
}

// Gold inside, dark at the rim and nothing past its reach; the arrow is in front, not behind.
void Covers()
{
	RouteDot d;
	d.r = 4.2f;
	float body = 0, dark = 0;
	RouteDotCover(d, 1, 0, 0, body, dark);
	CHECK(body == 1 && dark == 0);
	RouteDotCover(d, 1, 5, 0, body, dark);
	CHECK(body == 0 && dark > 0.4f);
	RouteDotCover(d, 1, RouteDotReach(d, 1), 0, body, dark);
	CHECK(body == 0 && dark == 0);
	d.arrow = true;
	d.angle = 0;
	RouteDotCover(d, 1, 10, 0, body, dark);
	CHECK(body == 1);
	RouteDotCover(d, 1, -10, 0, body, dark);
	CHECK(body == 0 && dark == 0);
	RouteDotCover(d, 1, RouteDotReach(d, 1), 0, body, dark);
	CHECK(body == 0 && dark == 0);
}
}

int main()
{
	StayWhileItWalks();
	Stops();
	Ends();
	Covers();
	return test::Summary("routedots");
}
