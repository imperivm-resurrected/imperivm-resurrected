// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <algorithm>

#include "game/worldwater.h"

namespace {
const uint16_t kNone = 0xffff;

uint16_t Rgb(int r, int g, int b) { return static_cast<uint16_t>(r << 10 | g << 5 | b); }

// A map of `cols` x `rows` squares of grass, flat and lit as usual.
WaterGrid Grass(int cols, int rows)
{
	WaterGrid g;
	g.cols = cols;
	g.rows = rows;
	g.fineCols = cols * 2;
	g.fineRows = rows * 2;
	g.types.assign(static_cast<size_t>(cols) * rows, 2);
	g.heights.assign(static_cast<size_t>(g.fineCols) * g.fineRows, 0);
	g.lights.assign(g.heights.size(), 16);
	return g;
}

uint8_t g_light[32];

std::vector<WorldFoam> Shores(const WaterGrid &g)
{
	std::vector<WorldFoam> out;
	FindShores(g, 2, g_light, out);
	return out;
}

const WorldFoam *FoamAt(const std::vector<WorldFoam> &list, int col, int y)
{
	for (const WorldFoam &f : list) {
		if (f.x == static_cast<float>(col * 64) && f.y == static_cast<float>(y)) return &f;
	}
	return nullptr;
}

void Decoding()
{
	// Two frames of 8 x 2: the codes of a row, four pixels each, with a byte of padding.
	const uint8_t codes[] = {0, 1, 99, 1, 0, 99, 1, 1, 99, 0, 0, 99};
	uint16_t book[256 * 4] = {};
	for (int i = 0; i < 8; i++) book[i] = static_cast<uint16_t>(i + 1);
	WorldWaterPattern p;
	CHECK(DecodeWater(codes, 3, book, 8, 2, 2, p));
	CHECK_EQ(p.texels.size(), static_cast<size_t>(32));
	CHECK_EQ(static_cast<int>(p.texels[0]), 0x8001);
	CHECK_EQ(static_cast<int>(p.texels[5]), 0x8006);
	CHECK_EQ(static_cast<int>(p.texels[8]), 0x8005);
	CHECK_EQ(static_cast<int>(p.texels[16 + 3]), 0x8008);
	CHECK(!DecodeWater(codes, 1, book, 8, 2, 2, p));
	CHECK(!DecodeWater(codes, 3, book, 6, 2, 2, p));
	CHECK(!DecodeWater(nullptr, 3, book, 8, 2, 2, p));
}

void Foam()
{
	WaterGrid g = Grass(8, 8);
	CHECK(Shores(g).empty());
	// One corner of water touches the four squares round it.
	g.types[3 * 8 + 4] = kShallowWater;
	std::vector<WorldFoam> list = Shores(g);
	CHECK_EQ(list.size(), static_cast<size_t>(4));
	// Its own square has it at its first corner (8), in an odd row.
	const WorldFoam *own = FoamAt(list, 4, 3 * 64 * 181 / 256);
	CHECK(own != nullptr);
	if (own) CHECK_EQ(static_cast<int>(own->mask), 16 + (8 ^ 15));
	if (own) CHECK_EQ(static_cast<int>(own->deep), static_cast<int>(kNoDeepWater));
	if (own) CHECK_EQ(static_cast<int>(own->light), 100);
	// The one up and left has it at its third (2), in an even row.
	const WorldFoam *before = FoamAt(list, 3, 2 * 64 * 181 / 256);
	CHECK(before != nullptr);
	if (before) CHECK_EQ(static_cast<int>(before->mask), 2 ^ 15);
	// The deep water over it: to the right (4).
	g.types[3 * 8 + 5] = kDeepWater;
	list = Shores(g);
	own = FoamAt(list, 4, 3 * 64 * 181 / 256);
	CHECK(own != nullptr);
	if (own) CHECK_EQ(static_cast<int>(own->deep), 2 * 16 + 16 + (4 ^ 15));
	// The corner squares of the map have theirs as well.
	std::fill(g.types.begin(), g.types.end(), static_cast<uint8_t>(2));
	g.types.back() = kShallowWater;
	CHECK(!Shores(g).empty());
	// None where there is only water, deep or not.
	std::fill(g.types.begin(), g.types.end(), static_cast<uint8_t>(kShallowWater));
	g.types[20] = kDeepWater;
	CHECK(Shores(g).empty());
}

void Relief()
{
	WaterGrid g = Grass(8, 8);
	g.types[3 * 8 + 4] = kShallowWater;
	const size_t all = Shores(g).size();
	// On a plain as high everywhere it is all there, higher up.
	std::fill(g.heights.begin(), g.heights.end(), static_cast<uint8_t>(40));
	std::vector<WorldFoam> list = Shores(g);
	CHECK_EQ(list.size(), all);
	CHECK(FoamAt(list, 4, 3 * 64 * 181 / 256 - 40) != nullptr);
	// A hill far enough below does not hide it; a high one does.
	std::fill(g.heights.begin(), g.heights.end(), static_cast<uint8_t>(0));
	const size_t below = static_cast<size_t>(11) * g.fineCols;
	std::fill(g.heights.begin() + below, g.heights.begin() + below + g.fineCols, static_cast<uint8_t>(60));
	CHECK_EQ(Shores(g).size(), all);
	std::fill(g.heights.begin() + below, g.heights.begin() + below + g.fineCols, static_cast<uint8_t>(90));
	CHECK(Shores(g).size() < all);
}

void Strips()
{
	WaterGrid g = Grass(64, 64);
	CHECK(!WaterInStrip(g, 0, 0, 128, 1024));
	g.types[40 * 64 + 30] = kDeepWater;
	const int y = 40 * 64 * 181 / 256;
	CHECK(WaterInStrip(g, 30 * 64, y - 500, 128, 1024));
	// As high as the land may be, it may show above.
	CHECK(WaterInStrip(g, 30 * 64, y - 200 - 100, 128, 100));
	CHECK(!WaterInStrip(g, 30 * 64, y + 400, 128, 1024));
	CHECK(!WaterInStrip(g, 40 * 64, y - 500, 128, 1024));
}

void Shrinking()
{
	std::vector<uint16_t> pixels(8 * 4, Rgb(0, 0, 0));
	std::vector<uint8_t> out;
	CHECK(!ShrinkWater(pixels.data(), 8, 4, 2, kNone, out));
	CHECK(out.empty());
	pixels[0] = pixels[1] = pixels[8] = pixels[9] = Rgb(31, 0, 0);
	pixels[2] = Rgb(0, 31, 0);
	pixels[3] = kNone;
	CHECK(ShrinkWater(pixels.data(), 8, 4, 2, kNone, out));
	CHECK_EQ(out.size(), static_cast<size_t>(4 * 2 * 2));
	CHECK_EQ(static_cast<int>(out[0]), 255);
	CHECK_EQ(static_cast<int>(out[1]), 0);
	CHECK_EQ(static_cast<int>(out[2]), 0);
	CHECK_EQ(static_cast<int>(out[3]), 64);
}

// What the presenter does, against a strip blended as the game does.
void Moving()
{
	const int w = 16, h = 8, x = 5, y = 1001;
	WorldWaterPattern s, d;
	s.w = d.w = 12;
	s.h = d.h = 5;
	s.frames = d.frames = 3;
	for (int i = 0; i < 12 * 5 * 3; i++) {
		s.texels.push_back(Rgb(i * 7 % 32, i * 11 % 32, i * 5 % 32));
		d.texels.push_back(Rgb(i * 3 % 32, i * 13 % 32, i * 17 % 32));
	}
	std::vector<uint16_t> land(w * h), water(w * h), real(w * h);
	const auto mix = [](int under, int over, int a) { return (under * (31 - a) + over * a + 15) / 31; };
	for (int j = 0; j < h; j++) {
		for (int i = 0; i < w; i++) {
			const int a = (i * 5) % 32;
			const auto shown = [&](int f) {
				const uint16_t p = s.texels[static_cast<size_t>(f * 5 + (y + j) % 5) * 12 + (x + i) % 12];
				return Rgb(mix(9, (p >> 10) & 31, a), mix(20, (p >> 5) & 31, a), mix(4, p & 31, a));
			};
			land[j * w + i] = shown(0);
			real[j * w + i] = shown(2);
			water[j * w + i] = Rgb(a, 0, 0);
		}
	}
	const WaterCheck c = CheckWater(land.data(), water.data(), real.data(), w, h, x, y, kNone, s, d, 2);
	CHECK(c.pixels > 100);
	CHECK(c.still > 3);
	CHECK(c.moved < 1);
	// A row off, it is worse.
	CHECK(CheckWater(land.data(), water.data(), real.data(), w, h, x, y + 1, kNone, s, d, 2).moved > 3);
}
}

int main()
{
	std::fill(g_light, g_light + 32, static_cast<uint8_t>(100));
	Decoding();
	Foam();
	Relief();
	Strips();
	Shrinking();
	Moving();
	return test::Summary("worldwater");
}
