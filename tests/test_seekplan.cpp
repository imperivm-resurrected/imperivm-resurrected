// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/seekplan.h"

using seekplan::Choose;
using seekplan::Costs;
using seekplan::Way;

namespace {
void TestForward()
{
	const Costs costs;
	CHECK(Choose(costs, 600000, 600000, true, 590000, true) == Way::Play);
	CHECK(Choose(costs, 600000, 610000, true, 590000, true) == Way::Play);
	// A copy just before the target is not worth its load for a minute, and is for five.
	CHECK(Choose(costs, 600000, 660000, true, 655000, false) == Way::Play);
	CHECK(Choose(costs, 600000, 900000, true, 895000, false) == Way::Load);
	// The only copy is behind: nothing to win.
	CHECK(Choose(costs, 600000, 900000, true, 590000, false) == Way::Play);
	CHECK(Choose(costs, 600000, 900000, false, 0, false) == Way::Play);
}

void TestBack()
{
	const Costs costs;
	CHECK(Choose(costs, 600000, 599000, true, 590000, true) == Way::Load);
	CHECK(Choose(costs, 600000, 20000, false, 0, true) == Way::Load);
	// Before this spectator came in there is no copy near.
	CHECK(Choose(costs, 1800000, 1200000, false, 0, true) == Way::Ask);
	CHECK(Choose(costs, 1800000, 1200000, false, 0, false) == Way::Load);
	CHECK(Choose(costs, 1800000, 1200000, true, 1190000, true) == Way::Load);
}

void TestSlowComputer()
{
	Costs costs;
	costs.second = 60;
	CHECK(Choose(costs, 600000, 660000, true, 655000, false) == Way::Load);
	CHECK(Choose(costs, 600000, 800000, true, 590000, true) == Way::Ask);
}

void TestLearn()
{
	double cost = 15;
	for (int i = 0; i < 40; i++) seekplan::Learn(cost, 40, 1, 200);
	CHECK(cost > 39 && cost <= 40);
	seekplan::Learn(cost, 100000, 1, 200);
	CHECK(cost < 90);
	seekplan::Learn(cost, -5, 1, 200);
	CHECK(cost > 1);
}
}

int main()
{
	TestForward();
	TestBack();
	TestSlowComputer();
	TestLearn();
	return test::Summary("seekplan");
}
