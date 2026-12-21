// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <algorithm>
#include <cstdlib>

#include "game/worldsketch.h"

namespace {
uint16_t Rgb(int r, int g, int b) { return static_cast<uint16_t>(r << 10 | g << 5 | b); }

WaterGrid Map(int cols, int rows, int type)
{
	WaterGrid g;
	g.cols = cols;
	g.rows = rows;
	g.fineCols = cols * 2;
	g.fineRows = rows * 2;
	g.types.assign(static_cast<size_t>(cols) * rows, static_cast<uint8_t>(type));
	g.heights.assign(static_cast<size_t>(g.fineCols) * g.fineRows, 0);
	g.lights.assign(g.heights.size(), 16);
	return g;
}

LandSketch Empty(int w, int h, int scale)
{
	LandSketch s;
	s.w = w;
	s.h = h;
	s.scale = scale;
	s.texels.assign(static_cast<size_t>(w) * h, 0);
	return s;
}

int Red(uint16_t p) { return p >> 10 & 31; }

uint16_t At(const LandSketch &s, int x, int y) { return s.texels[static_cast<size_t>(y) * s.w + x]; }

bool Whole(const LandSketch &s)
{
	return std::all_of(s.texels.begin(), s.texels.end(), [](uint16_t p) { return (p & 0x8000) != 0; });
}
}

int main()
{
	uint16_t means[256] = {};
	means[2] = Rgb(10, 20, 4);
	means[3] = Rgb(28, 24, 12);
	// 32 x 32 squares: 2048 units, 1448 projected rows.
	const int w = 128, h = 90, scale = 16;
	{
		// Flat grass: all of it, in the colour of its type.
		LandSketch s = Empty(w, h, scale);
		const LandSketchCheck c = SketchLand(Map(32, 32, 2), 0, 0, means, s);
		CHECK(Whole(s));
		CHECK_EQ(s.texels[500] & 0x7fff, static_cast<int>(Rgb(10, 20, 4)));
		CHECK_EQ(c.texels, 0);
		CHECK_EQ(c.learned, 0);
	}
	{
		// More light, a brighter colour; a slope goes from one to the other.
		WaterGrid g = Map(32, 32, 2);
		for (int y = 0; y < g.fineRows; y++) {
			for (int x = 32; x < g.fineCols; x++) g.lights[static_cast<size_t>(y) * g.fineCols + x] = 26;
		}
		LandSketch s = Empty(w, h, scale);
		SketchLand(g, 0, 0, means, s);
		CHECK_EQ(Red(At(s, 10, 40)), 10);
		CHECK_EQ(Red(At(s, 100, 40)), 15);
	}
	{
		// Two types: each on its side, a mix between them.
		WaterGrid g = Map(32, 32, 2);
		for (int y = 0; y < g.rows; y++) std::fill_n(g.types.begin() + static_cast<ptrdiff_t>(y) * g.cols + 16, 16, static_cast<uint8_t>(3));
		LandSketch s = Empty(w, h, scale);
		SketchLand(g, 0, 0, means, s);
		CHECK_EQ(Red(At(s, 20, 40)), 10);
		CHECK_EQ(Red(At(s, 90, 40)), 28);
		const int between = Red(At(s, 62, 40));
		CHECK(between > 12 && between < 26);
	}
	{
		// A hill of 200 reaches up over what is behind it, and leaves no hole.
		WaterGrid g = Map(32, 32, 2);
		for (int y = 30; y < 34; y++) {
			for (int x = 20; x < 40; x++) g.heights[static_cast<size_t>(y) * g.fineCols + x] = 200;
		}
		for (int y = 14; y < 18; y++) std::fill_n(g.types.begin() + static_cast<ptrdiff_t>(y) * g.cols, g.cols, static_cast<uint8_t>(3));
		LandSketch s = Empty(w, h, scale);
		SketchLand(g, 0, 0, means, s);
		CHECK(Whole(s));
		// The row 32 of the fine grid lies at 724 projected, and at 524 on the hill.
		CHECK_EQ(Red(At(s, 60, 524 / scale)), 28);
		CHECK_EQ(Red(At(s, 8, 524 / scale)), 10);
		CHECK_EQ(Red(At(s, 8, 724 / scale)), 28);
	}
	{
		// What the game drew stays, and its types take their colour from it.
		LandSketch s = Empty(w, h, scale);
		for (int y = 0; y < h; y++) std::fill_n(s.texels.begin() + static_cast<ptrdiff_t>(y) * w, 20, static_cast<uint16_t>(0x8000 | Rgb(5, 6, 7)));
		const LandSketchCheck c = SketchLand(Map(32, 32, 2), 0, 0, means, s);
		CHECK_EQ(c.learned, 1);
		CHECK_EQ(c.texels, 20 * h);
		CHECK(c.off < 0.01);
		CHECK_EQ(At(s, 100, 40) & 0x7fff, static_cast<int>(Rgb(5, 6, 7)));
	}
	{
		// The origin moves it; past the map there is nothing.
		LandSketch s = Empty(w, h, scale);
		SketchLand(Map(32, 32, 2), 0, -160, means, s);
		CHECK_EQ(At(s, 60, 9), 0);
		CHECK(At(s, 60, 10) != 0);
		LandSketch wrong = Empty(w, h, scale);
		wrong.texels.pop_back();
		CHECK_EQ(SketchLand(Map(32, 32, 2), 0, 0, means, wrong).texels, 0);
		LandSketch none = Empty(w, h, scale);
		SketchLand(WaterGrid(), 0, 0, means, none);
		CHECK_EQ(At(none, 60, 40), 0);
	}
	return test::Summary("worldsketch");
}
