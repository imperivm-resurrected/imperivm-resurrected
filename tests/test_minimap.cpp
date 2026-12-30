// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cmath>

#include "game/minimap.h"

namespace {
// The bars of the game over and under the map view.
const int kTopBar = 80, kBottomBar = 54;
// The scoreboard of F4 with eight players, and the team status under the top bar.
const int kScoreboard = 10 + 19 * 9, kTeamStatus = 10 + 19 * 9;

MinimapBox View(int w, int h) { return {0, kTopBar, w, h - kBottomBar}; }

void FitsEveryScreen()
{
	const int sizes[][2] = {{1024, 768}, {1280, 720}, {1366, 768}, {1280, 1024}, {1920, 1080}, {2560, 1080}, {3440, 1440}, {3840, 2160}};
	const MinimapBox maps[] = {{0, 0, 32736, 22881}, {0, 0, 8000, 5600}, {0, 0, 9000, 9000}, {0, 0, 24000, 6000}};
	for (const int (&size)[2] : sizes) {
		const MinimapBox view = View(size[0], size[1]);
		for (const MinimapBox &map : maps) {
			const MinimapPlace m = PlaceMinimap(view, map);
			CHECK(m.on);
			CHECK(m.outer.left >= view.left && m.outer.top >= view.top && m.outer.right < view.right && m.outer.bottom < view.bottom);
			CHECK(m.inner.left > m.outer.left && m.inner.top > m.outer.top && m.inner.right < m.outer.right && m.inner.bottom < m.outer.bottom);
			CHECK(m.inner.W() <= view.W() * 0.19f && m.inner.H() <= view.H() * 0.28f);
			// As the map is, to a pixel.
			CHECK(std::fabs(m.inner.H() - m.inner.W() * static_cast<float>(map.H()) / map.W()) <= 1.0f);
			// The scoreboard over it does not reach the team status.
			CHECK(m.outer.top - kScoreboard > view.top + kTeamStatus || view.H() < 720);
			CHECK(m.outer.top - kScoreboard > view.top);
		}
	}
}

void KeepsItsShareOfLargeScreens()
{
	const MinimapBox map = {0, 0, 32736, 22881};
	const MinimapPlace hd = PlaceMinimap(View(1920, 1080), map), uhd = PlaceMinimap({0, 160, 3840, 2052}, map);
	CHECK_EQ(hd.inner.W(), 300);
	CHECK_EQ(uhd.inner.W(), 600);
	CHECK(!PlaceMinimap({0, 0, 200, 100}, map).on);
	CHECK(!PlaceMinimap(View(1920, 1080), {}).on);
}

void PointsOfTheMap()
{
	const MinimapPlace m = PlaceMinimap(View(1920, 1080), {100, 200, 32836, 23081});
	float x = 0, y = 0;
	m.ToWorld(m.inner.left, m.inner.top, x, y);
	CHECK(x > 100 && x < 100 + 1 / m.z && y > 200 && y < 200 + 1 / m.z);
	m.ToWorld((m.inner.left + m.inner.right) / 2, (m.inner.top + m.inner.bottom) / 2, x, y);
	CHECK(std::fabs(x - 16468) <= 1 / m.z && std::fabs(y - 11640) <= 1 / m.z);
	// Out of it, over its frame or past it while it is dragged: the nearest edge.
	m.ToWorld(m.outer.right + 500, m.outer.top - 500, x, y);
	CHECK_EQ(static_cast<int>(x), 32836);
	CHECK_EQ(static_cast<int>(y), 200);
	CHECK(m.outer.Has(m.outer.left, m.outer.top) && !m.outer.Has(m.outer.right, m.outer.top));
}
}

namespace {
void LargerSizes()
{
	const int sizes[][2] = {{1024, 768}, {1280, 720}, {1366, 768}, {1920, 1080}, {3440, 1440}};
	const MinimapBox maps[] = {{0, 0, 32736, 22881}, {0, 0, 9000, 9000}};
	for (const int (&size)[2] : sizes) {
		const MinimapBox view = View(size[0], size[1]);
		for (const MinimapBox &map : maps) {
			const MinimapPlace one = PlaceMinimap(view, map);
			for (int k = 0; k < kMinimapSizeCount; k++) {
				const MinimapPlace m = PlaceMinimap(view, map, k);
				CHECK(std::abs(m.inner.W() - static_cast<int>(std::lround(one.inner.W() * kMinimapSizes[k]))) <= 1);
				CHECK(m.outer.right == one.outer.right && m.outer.bottom == one.outer.bottom && m.outer.left > view.left && m.outer.top > view.top);
				// The scoreboard still has its room over it.
				CHECK(MinimapClears(view, m.outer, 300, kScoreboard, 4) == view.bottom - m.outer.top + 4);
			}
		}
	}
	// A size of another version, or a hand in the file.
	CHECK_EQ(PlaceMinimap(View(1920, 1080), maps[0], 9).inner.W(), 450);
	CHECK_EQ(PlaceMinimap(View(1920, 1080), maps[0], -9).inner.W(), 300);
}

void GoesWhereItIsPut()
{
	const MinimapBox view = View(1920, 1080), map = {0, 0, 32736, 22881};
	const MinimapPlace home = PlaceMinimap(view, map);
	for (int x = -200; x < 2200; x += 37) {
		for (int y = -200; y < 1300; y += 41) {
			const MinimapPlace m = PlaceMinimap(view, map, 0, MinimapSpotAt(view, home.outer, x, y));
			CHECK(m.outer.left >= view.left + 8 && m.outer.top >= view.top + 8 && m.outer.right <= view.right - 8 && m.outer.bottom <= view.bottom - 8);
			CHECK(m.outer.W() == home.outer.W() && m.outer.H() == home.outer.H());
			// Where it is left, but for the edges.
			if (x > view.left + 30 && x < home.outer.left - 20) CHECK(std::abs(m.outer.left - x) <= 1);
			if (y > view.top + 30 && y < home.outer.top - 20) CHECK(std::abs(m.outer.top - y) <= 1);
		}
	}
	// Near an edge, on it; and it stays on it in another size and in another resolution.
	const MinimapSpot spot = MinimapSpotAt(view, home.outer, view.left + 15, home.outer.top - 10);
	CHECK(spot.x == 0 && spot.y == kMinimapSpotParts);
	const MinimapBox other = View(1366, 768);
	const MinimapPlace m = PlaceMinimap(other, map, 2, spot);
	CHECK(m.outer.left == other.left + 8 && m.outer.bottom == other.bottom - 8);
	// Out of the scoreboard's corner, it goes to its own place. Under it with no room over, too.
	CHECK_EQ(MinimapClears(other, m.outer, 300, kScoreboard, 4), 0);
	const MinimapPlace top = PlaceMinimap(view, map, 0, {kMinimapSpotParts, 0});
	CHECK_EQ(MinimapClears(view, top.outer, 300, kScoreboard, 4), 0);
	CHECK_EQ(MinimapClears(view, {1600, 100, 1900, 1000}, 300, kScoreboard, 4), 0);
}

void Alerts()
{
	CHECK_EQ(MinimapAlertOf("unit attacked"), kAlertAttack);
	CHECK_EQ(MinimapAlertOf("building attacked"), kAlertAttack);
	CHECK_EQ(MinimapAlertOf("army starving"), kAlertHunger);
	CHECK_EQ(MinimapAlertOf("location message"), kAlertPing);
	CHECK_EQ(MinimapAlertOf("mod ping regroup"), kAlertPing);
	CHECK_EQ(MinimapAlertOf("train completed"), kAlertNone);
	CHECK_EQ(MinimapAlertOf("settlement captured"), kAlertNone);
	CHECK_EQ(MinimapAlertOf(""), kAlertNone);
}

void Marks()
{
	const auto red = [](uint32_t c) { return (c >> 16 & 255) > 150 && (c >> 16 & 255) > 2 * (c >> 8 & 255); };
	int last = 0;
	for (const uint8_t kind : {kDotVillage, kDotFort, kDotCity}) {
		std::vector<uint32_t> px(40 * 40);
		PutMinimapMark(px, 40, 40, 20, 20, kind, 1.5f, 0xd02020);
		int own = 0;
		for (const uint32_t c : px) {
			own += red(c);
			// Premultiplied: no colour is more than its alpha.
			for (int k = 0; k < 24; k += 8) CHECK((c >> k & 255) <= (c >> 24));
		}
		CHECK(own > last);
		last = own;
		CHECK(px[0] == 0 && px[40 * 40 - 1] == 0);
		// Its top is the lighter, and it has a door.
		CHECK((px[18 * 40 + 20] >> 8 & 255) > (px[21 * 40 + 20] >> 8 & 255));
		CHECK_EQ(red(px[24 * 40 + 20]), false);
		// Nobody's is smaller and lets the land through.
		std::vector<uint32_t> grey(40 * 40);
		PutMinimapMark(grey, 40, 40, 20, 20, kind, 1.5f, 0xd02020, true);
		int covered = 0, all = 0;
		uint32_t most = 0;
		for (size_t i = 0; i < px.size(); i++) {
			covered += grey[i] != 0;
			all += px[i] != 0;
			most = (std::max)(most, grey[i] >> 24);
		}
		CHECK(covered > 0 && covered < all && most < 255);
	}
	// A hero's fits the square it is drawn in, at any size.
	for (const float unit : {1.0f, 1.4f, 2.0f, 3.5f}) {
		const int half = MinimapMarkReach(unit), side = 2 * half;
		std::vector<uint32_t> px(static_cast<size_t>(side) * side);
		PutMinimapMark(px, side, side, static_cast<float>(half), static_cast<float>(half), kDotHero, unit, 0xd02020);
		for (int i = 0; i < side; i++) CHECK(!px[i] && !px[static_cast<size_t>(side - 1) * side + i] && !px[static_cast<size_t>(i) * side] && !px[static_cast<size_t>(i) * side + side - 1]);
	}
	// Nothing is written out of the picture.
	std::vector<uint32_t> px(20 * 20);
	for (int x = -30; x <= 50; x += 5) {
		for (int y = -30; y <= 50; y += 5) PutMinimapMark(px, 20, 20, static_cast<float>(x), static_cast<float>(y), kDotCity, 2, 0x00ff00);
	}
	PutMinimapRoute(px, 20, 20, -500, -500, 900, 40, 2, 0x00ff00);
	PutMinimapRoute(px, 20, 20, 5, 5, 5, 5, 2, 0x00ff00);
}

void Routes()
{
	std::vector<uint32_t> px(40 * 40);
	PutMinimapRoute(px, 40, 40, 5, 20.5f, 35, 20.5f, 1, 0x20d020);
	for (int x = 6; x < 34; x++) {
		CHECK((px[20 * 40 + x] >> 8 & 255) > 150);
		CHECK((px[17 * 40 + x]) == 0 && px[23 * 40 + x] == 0);
	}
	CHECK(px[20 * 40 + 1] == 0 && px[20 * 40 + 38] == 0);
}
}

int main()
{
	LargerSizes();
	GoesWhereItIsPut();
	Alerts();
	Marks();
	Routes();
	FitsEveryScreen();
	KeepsItsShareOfLargeScreens();
	PointsOfTheMap();
	return test::Summary("minimap");
}
