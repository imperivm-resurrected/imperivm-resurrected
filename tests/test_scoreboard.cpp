// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "core/keypixel.h"
#include "core/scoreboard.h"

namespace {
ScorePlayer P(int index, int team, int value, bool local = false, bool out = false)
{
	ScorePlayer p;
	p.index = index;
	p.team = team;
	p.value = value;
	p.local = local;
	p.out = out;
	return p;
}

void Order()
{
	// F4 from nothing: overall, fights, economy and nothing.
	int mode = 0;
	const ScoreFigure expected[] = {ScoreFigure::General, ScoreFigure::Combat, ScoreFigure::Economy, ScoreFigure::None};
	for (const ScoreFigure figure : expected) {
		mode = ScoreModeAfter(mode, 1);
		CHECK(ScoreFigureOf(mode) == figure);
	}
	CHECK_EQ(mode, 0);
	CHECK_EQ(ScoreModeAfter(0, -1), 3);
	CHECK_EQ(ScoreModeAfter(4, -1), 0);
	// The power of the original is shown as the overall one and goes on from there.
	CHECK(ScoreFigureOf(2) == ScoreFigure::General);
	CHECK_EQ(ScoreModeAfter(2, 1), 1);
	CHECK_EQ(ScoreModeAfter(77, 1), 4);
}

void Teams()
{
	const auto t = ScoreTeams({P(0, 0, 50), P(1, 1, 90), P(2, 0, 70), P(3, 1, 999, false, true), P(4, 1, 20, true)}, false);
	CHECK_EQ(t.size(), 2u);
	CHECK(ScoreFaceToFace(t) && !ScoreFreeForAll(t));
	CHECK(t[0].own && !t[1].own);
	CHECK_EQ(t[0].id, 1);
	CHECK_EQ(t[0].total, 110);
	CHECK_EQ(t[0].players[0].index, 1);
	CHECK_EQ(t[0].players[2].index, 3);
	CHECK_EQ(t[1].total, 120);
	CHECK_EQ(t[1].players[0].index, 2);
	CHECK_EQ(ScoreTeams({P(0, 0, 60), P(1, 0, 30), P(2, 0, 10, false, true)}, true)[0].total, 45);
	CHECK_EQ(ScoreTeams({P(0, 0, 60, true, true)}, true)[0].total, 0);
	const auto all = ScoreTeams({P(0, 0, 5), P(1, 1, 9, true), P(2, 2, 7)}, false);
	CHECK(ScoreFreeForAll(all) && !ScoreFaceToFace(all));
	CHECK_EQ(all[1].id, 2);
	CHECK(ScoreFaceToFace(ScoreTeams({P(0, 0, 5), P(1, 1, 9)}, false)));
	CHECK(!ScoreFaceToFace(ScoreTeams({P(0, 0, 5)}, false)) && ScoreTeams({}, false).empty());
}

void Pixels()
{
	const uint16_t key = 0x8421;
	CHECK_EQ(ArgbOver555(0x1234, 0), 0x1234);
	CHECK_EQ(ArgbOver555(key, 0), key);
	CHECK_EQ(ArgbOver555(key, 0xffff0000u), 0x7c00);
	CHECK_EQ(ArgbOver555(0x7fff, 0xff000000u), 0);
	// Half of white over black and over what is not drawn yet.
	const int grey = ArgbOver555(0, 0x80808080u) & 31;
	CHECK(grey >= 15 && grey <= 16);
	const uint16_t half = ArgbOver555(key, 0x80000000u);
	CHECK(half & 0x8000);
	CHECK_EQ(half >> 12 & 7, 4);
	CHECK_EQ(half & 0xfff, 0);
}
}

int main()
{
	Order();
	Teams();
	Pixels();
	return test::Summary("scoreboard");
}
