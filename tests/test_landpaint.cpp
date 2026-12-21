// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "check.h"

#include <algorithm>
#include <vector>

#include "game/landpaint.h"

namespace {
const int kCols = 65, kRow = 17, kLines = 90, kW = 64, kH = 200;

// A map of 2048 units a side whose ground tells where it is: its row in the picture of the flat land, and its column.
struct Land {
	std::vector<uint8_t> heights = std::vector<uint8_t>(kRow * 4 * kLines, 0), lights = std::vector<uint8_t>(kRow * 4 * kLines, 16);
	std::vector<uint16_t> red = std::vector<uint16_t>(32 * 32), greenBlue = std::vector<uint16_t>(32 * 1024);
	int blocks = 0, across = 0;

	Land()
	{
		for (int level = 0; level < 32; level++) {
			for (int i = 0; i < 32; i++) red[level * 32 + i] = static_cast<uint16_t>(std::min(i * (level + 4) / 20, 31) << 10);
			for (int i = 0; i < 1024; i++) {
				greenBlue[level * 1024 + i] = static_cast<uint16_t>(std::min((i >> 5) * (level + 4) / 20, 31) << 5 | std::min((i & 31) * (level + 4) / 20, 31));
			}
		}
	}

	static uint16_t Ground(int x, int row) { return static_cast<uint16_t>((x & 31) << 10 | ((row * 7) & 1023)); }

	LandSource Source()
	{
		LandSource s;
		s.heights = {heights.data(), kRow};
		s.lights = {lights.data(), kRow};
		s.red = red.data();
		s.greenBlue = greenBlue.data();
		s.with = this;
		s.block = [](void *with, uint16_t *to, int x, int y, int w, int rows) {
			Land &land = *static_cast<Land *>(with);
			land.blocks++;
			if (x / 64 != (x + w - 1) / 64 || w > kLandFlatW || rows > 46) land.across++;
			for (int r = 0; r < rows; r++) {
				for (int i = 0; i < w; i++) to[r * kLandFlatW + i] = Ground(x + i, y * 0xb5 / 256 + r);
			}
		};
		return s;
	}

	std::vector<uint16_t> Paint(int x, int y, int w = kW, int h = kH)
	{
		std::vector<uint16_t> flat(static_cast<size_t>(LandFlatRows(h)) * kLandFlatW), out(static_cast<size_t>(w) * h, 0xffff);
		const int rect[4] = {x, y, x + w - 1, y + h - 1};
		CHECK(PaintLand(Source(), rect, x, y, w, h, flat.data(), out.data()));
		return out;
	}

	void Hill()
	{
		for (int r = 20; r < 30; r++) {
			for (int c = 10; c < 24; c++) {
				heights[r * kRow * 4 + c] = static_cast<uint8_t>(20 * std::min(r - 19, 30 - r));
				lights[r * kRow * 4 + c] = static_cast<uint8_t>(r < 25 ? 24 : 9);
			}
		}
	}
};
}

int main()
{
	{
		// Flat and lit as usual: the ground as it lies.
		Land land;
		const std::vector<uint16_t> out = land.Paint(96, 300);
		int wrong = 0;
		for (int y = 0; y < kH; y++) {
			for (int x = 0; x < kW; x++) wrong += out[y * kW + x] != Land::Ground(96 + x, 300 + y);
		}
		CHECK_EQ(wrong, 0);
		CHECK(land.blocks > 0);
		CHECK_EQ(land.across, 0);
	}
	{
		// A hill: no hole, and the same whether it is drawn whole or in parts, wherever they begin.
		Land land;
		land.Hill();
		const std::vector<uint16_t> whole = land.Paint(256, 200, 256, 500);
		CHECK(std::none_of(whole.begin(), whole.end(), [](uint16_t p) { return p == 0xffff; }));
		int wrong = 0, moved = 0;
		for (int y = 0; y < 500; y += 125) {
			for (int x = 0; x < 256; x += 52) {
				const int w = std::min(52, 256 - x);
				const std::vector<uint16_t> part = land.Paint(256 + x, 200 + y, w, 125);
				for (int j = 0; j < 125; j++) {
					for (int i = 0; i < w; i++) wrong += part[j * w + i] != whole[(y + j) * 256 + x + i];
				}
			}
		}
		for (int y = 0; y < 500; y++) moved += whole[y * 256 + 100] != Land::Ground(356, 200 + y);
		CHECK_EQ(wrong, 0);
		CHECK(moved > 100);
		CHECK_EQ(land.across, 0);
	}
	{
		// Only the rect is drawn; above the map, nothing.
		Land land;
		std::vector<uint16_t> flat(static_cast<size_t>(LandFlatRows(kH)) * kLandFlatW), out(kW * kH, 0xffff);
		const int rect[4] = {128, 310, 159, 319};
		CHECK(PaintLand(land.Source(), rect, 128, 300, kW, kH, flat.data(), out.data()));
		CHECK_EQ(static_cast<int>(out.size() - std::count(out.begin(), out.end(), 0xffff)), 32 * 10);
		CHECK(out[10 * kW] != 0xffff && out[9 * kW] == 0xffff && out[20 * kW] == 0xffff);
		const int above[4] = {0, -40, 63, 20};
		CHECK(!PaintLand(land.Source(), above, 0, -40, kW, kH, flat.data(), out.data()));
	}
	{
		// Shrunk: the mean of what was drawn, at every scale, against the sum done plainly.
		const int pitch = 128, rows = 64;
		std::vector<uint16_t> pixels(pitch * rows);
		unsigned seed = 5;
		for (uint16_t &p : pixels) {
			seed = seed * 1103515245 + 12345;
			p = (seed >> 16) % 9 == 0 ? 0xffff : static_cast<uint16_t>(seed >> 8 & 0x7fff);
		}
		int wrong = 0;
		for (int s : {1, 2, 4, 16}) {
			const int w = pitch / s, h = rows / s;
			std::vector<uint16_t> out(w * h);
			ShrinkLand(pixels.data(), pitch, s, 0xffff, out.data(), w, h);
			for (int y = 0; y < h; y++) {
				for (int x = 0; x < w; x++) {
					int sum[3] = {}, n = 0;
					for (int i = 0; i < s * s; i++) {
						const uint16_t p = pixels[(y * s + i / s) * pitch + x * s + i % s];
						if (p == 0xffff) continue;
						n++;
						sum[0] += p >> 10;
						sum[1] += p >> 5 & 31;
						sum[2] += p & 31;
					}
					int expected = 0;
					if (n * 2 >= s * s) expected = 0x8000 | (sum[0] + n / 2) / n << 10 | (sum[1] + n / 2) / n << 5 | (sum[2] + n / 2) / n;
					wrong += out[y * w + x] != expected;
				}
			}
		}
		CHECK_EQ(wrong, 0);
	}
	return test::Summary("landpaint");
}
