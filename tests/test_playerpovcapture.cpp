// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "game/playerpov_sample.h"

int main()
{
	using namespace povcapture;
	const Rect fraction{0, 0, 65535, 65535};
	const Rect source{0, 0, 2559, 1439}, viewer{0, 0, 1279, 719};
	int fx = 0, fy = 0, x = 0, y = 0;
	CHECK(Project(source, fraction, 2559, 1439, fx, fy));
	CHECK(Project(fraction, viewer, fx, fy, x, y));
	CHECK_EQ(x, 1279);
	CHECK_EQ(y, 719);
	CHECK(!Project(source, fraction, 2560, 0, fx, fy));
	CHECK(!Project(source, fraction, 100, -1, fx, fy));

	const Rect sourceBar{40, 900, 439, 999}, viewerBar{50, 700, 849, 799};
	CHECK(Project(sourceBar, fraction, 240, 950, fx, fy));
	CHECK(Project(fraction, viewerBar, fx, fy, x, y));
	CHECK_EQ(x, 451);
	CHECK_EQ(y, 750);
	AnchorCommand({445, 730, 465, 770}, x, y);
	CHECK_EQ(x, 451);
	CHECK_EQ(y, 750);
	AnchorCommand({500, 710, 524, 740}, x, y);
	CHECK_EQ(x, 512);
	CHECK_EQ(y, 725);

	const Rect sourceMap{-100, 400, 2459, 1839}, viewerMap{540, 760, 1819, 1479};
	CHECK(Project(source, sourceMap, 1300, 600, fx, fy));
	CHECK(Project(viewerMap, viewer, fx, fy, x, y));
	CHECK_EQ(x, 660);
	CHECK_EQ(y, 240);
	CHECK(!Project(viewerMap, viewer, sourceMap.left, sourceMap.top, x, y));

	Samples samples;
	std::vector<PlayerPovFrame> out;
	PlayerPovFrame state;
	state.clock = 10000;
	state.cursor = {PovSpace::Map, 1200, 1000};
	uint16_t handles[] = {15, 2, 3, 2};
	CHECK(samples.PollDue(100));
	samples.Observe(state, handles, 4, out);
	CHECK_EQ(out.size(), size_t{1});
	CHECK(out.back().hasSelection);
	CHECK((out.back().selection == std::vector<uint16_t>{2, 3, 15}));
	CHECK(!samples.PollDue(164));
	CHECK(samples.PollDue(165));
	out.clear();
	uint16_t rearranged[] = {3, 15, 2};
	samples.Observe(state, rearranged, 3, out);
	CHECK(out.empty());

	// The game clock is paused. Native clicks and selection changes still get recorded in order.
	PlayerPovFrame click = state;
	click.cursor = {PovSpace::Bar, 6000, 500, 11};
	click.click = PovClick::Left;
	samples.Click(click);
	click.click = PovClick::Right;
	click.cursor.command = 12;
	samples.Click(click);
	samples.TakeClicks(out);
	samples.Observe(state, handles, 0, out);
	CHECK_EQ(out.size(), size_t{3});
	CHECK(out[0].click == PovClick::Left && out[1].click == PovClick::Right);
	CHECK(out[0].clock == state.clock && out[1].clock == state.clock);
	CHECK(out[2].cursor.space == PovSpace::Map && out[2].hasSelection && out[2].selection.empty());
	out.clear();
	state.cursor = click.cursor;
	samples.Observe(state, handles, 0, out);
	state.cursor.command = 13;
	samples.Observe(state, handles, 0, out);
	CHECK_EQ(out.size(), size_t{2});
	CHECK_EQ(out.back().cursor.command, 13);

	out.clear();
	state.clock += 1999;
	samples.Observe(state, handles, 0, out);
	CHECK(out.empty());
	state.clock++;
	samples.Observe(state, handles, 0, out);
	CHECK_EQ(out.size(), size_t{1});
	CHECK(out.back().hasSelection);
	state.cursor = {};
	samples.Observe(state, handles, 0, out);
	CHECK(out.back().cursor.space == PovSpace::Hidden);
	out.clear();
	state.strategicMap = true;
	samples.Observe(state, handles, 0, out);
	CHECK_EQ(out.size(), size_t{1});
	CHECK(out.back().strategicMap && !out.back().hasSelection);
	samples.Observe(state, handles, 0, out);
	CHECK_EQ(out.size(), size_t{1});
	state.strategicMap = false;
	samples.Observe(state, handles, 0, out);
	CHECK_EQ(out.size(), size_t{2});
	CHECK(!out.back().strategicMap);
	return test::Summary("playerpovcapture");
}
