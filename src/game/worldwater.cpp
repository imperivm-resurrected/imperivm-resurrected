// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldwater.h"

#include <algorithm>
#include <cmath>

namespace {
const int kSquare = 64, kFine = 32;
// The highest the land is.
const int kHighest = 255;

bool Water(int type) { return type == kShallowWater || type == kDeepWater; }

int Flat(int y) { return (y * 0xb5) >> 8; }

uint8_t At(const std::vector<uint8_t> &grid, int cols, int rows, int x, int y)
{
	return grid[static_cast<size_t>(std::clamp(y, 0, rows - 1)) * cols + std::clamp(x, 0, cols - 1)];
}

// The set of corners of `type`, as the masks are numbered.
int MaskOf(const int corners[4], int type)
{
	int m = 0;
	for (int i = 0; i < 4; i++) m |= corners[i] == type ? 8 >> i : 0;
	return m;
}

int Wrap(int v, int n)
{
	v %= n;
	return v < 0 ? v + n : v;
}

int Channel(uint16_t p, int c) { return (p >> (10 - 5 * c)) & 31; }
}

bool DecodeWater(const uint8_t *codes, int stride, const uint16_t *codebook, int w, int h, int frames, WorldWaterPattern &out)
{
	if (!codes || !codebook || w <= 0 || (w & 3) || w > 2048 || h <= 0 || h > 2048 || frames <= 0 || frames > 64 || stride < w / 4) return false;
	out.w = w;
	out.h = h;
	out.frames = frames;
	out.texels.resize(static_cast<size_t>(w) * h * frames);
	for (int y = 0; y < h * frames; y++) {
		const uint8_t *row = codes + static_cast<ptrdiff_t>(stride) * y;
		uint16_t *to = &out.texels[static_cast<size_t>(y) * w];
		for (int x = 0; x < w; x++) to[x] = static_cast<uint16_t>(codebook[row[x >> 2] * 4 + (x & 3)] | 0x8000);
	}
	return true;
}

void WaterCorners(const WaterGrid &grid, int col, int row, int corners[4])
{
	for (int i = 0; i < 4; i++) corners[i] = At(grid.types, grid.cols, grid.rows, col + (i == 1 || i == 2), row + (i >= 2));
}

void FindShores(const WaterGrid &grid, int deepGroup, const uint8_t light[32], std::vector<WorldFoam> &out)
{
	out.clear();
	const auto height = [&](int x, int y) { return static_cast<int>(At(grid.heights, grid.fineCols, grid.fineRows, x, y)); };
	for (int row = 0; row < grid.rows; row++) {
		for (int col = 0; col < grid.cols; col++) {
			int corners[4];
			WaterCorners(grid, col, row, corners);
			const int shallow = MaskOf(corners, kShallowWater);
			if (!shallow || (Water(corners[0]) && Water(corners[1]) && Water(corners[2]) && Water(corners[3]))) continue;
			const int fx = col * 2, fy = row * 2, h = height(fx, fy);
			bool shown = true;
			int lit = 0;
			for (int y = 0; y <= 2 && shown; y++) {
				for (int x = 0; x <= 2; x++) {
					shown = shown && height(fx + x, fy + y) == h;
					lit += light[At(grid.lights, grid.fineCols, grid.fineRows, fx + x, fy + y) & 31];
				}
			}
			// The land in front of it (further down) that stands high enough covers it.
			const int bottom = Flat((row + 1) * kSquare) - h;
			for (int d = 1; shown && Flat(d * kFine) <= kHighest; d++) {
				if (fy + 2 + d >= grid.fineRows) break;
				for (int x = 0; x <= 2; x++) shown = shown && Flat((fy + 2 + d) * kFine) - height(fx + x, fy + 2 + d) >= bottom;
			}
			if (!shown) continue;
			const int parity = (row & 1) * 16, deep = MaskOf(corners, kDeepWater);
			WorldFoam f;
			f.x = static_cast<float>(col * kSquare);
			f.y = static_cast<float>(Flat(row * kSquare) - h);
			f.mask = static_cast<uint8_t>(parity + (shallow ^ 15));
			f.deep = deep && deepGroup >= 0 && deepGroup < 14 ? static_cast<uint8_t>(deepGroup * 16 + parity + (deep ^ 15)) : kNoDeepWater;
			f.light = static_cast<uint8_t>(std::min(lit / 9, 255));
			f.rows = static_cast<uint8_t>(Flat((row + 1) * kSquare) - Flat(row * kSquare));
			out.push_back(f);
		}
	}
}

bool WaterInStrip(const WaterGrid &grid, int x, int y, int w, int h)
{
	const auto square = [](int projected) { return projected * 256 / 0xb5 / kSquare; };
	const int c0 = std::max(0, x / kSquare - 1), c1 = std::min(grid.cols - 1, (x + w) / kSquare + 1);
	const int r0 = std::max(0, square(y) - 1), r1 = std::min(grid.rows - 1, square(y + h + kHighest) + 1);
	for (int r = r0; r <= r1; r++) {
		for (int c = c0; c <= c1; c++) {
			if (Water(grid.types[static_cast<size_t>(r) * grid.cols + c])) return true;
		}
	}
	return false;
}

bool ShrinkWater(const uint16_t *pixels, int w, int h, int s, uint16_t none, std::vector<uint8_t> &out)
{
	const int tw = w / s, th = h / s, full = 31 * s * s;
	out.assign(static_cast<size_t>(tw) * th * 2, 0);
	bool any = false;
	std::vector<int> sums;
	for (int y = 0; y < th * s; y++) {
		if (y % s == 0) sums.assign(static_cast<size_t>(tw) * 2, 0);
		const uint16_t *row = pixels + static_cast<size_t>(y) * w;
		for (int x = 0; x < tw * s; x++) {
			if (row[x] == none) continue;
			sums[static_cast<size_t>(x / s) * 2] += Channel(row[x], 0);
			sums[static_cast<size_t>(x / s) * 2 + 1] += Channel(row[x], 1);
		}
		if (y % s != s - 1) continue;
		uint8_t *to = &out[static_cast<size_t>(y / s) * tw * 2];
		for (size_t i = 0; i < sums.size(); i++) {
			to[i] = static_cast<uint8_t>((sums[i] * 255 + full / 2) / full);
			any = any || to[i];
		}
	}
	if (!any) out.clear();
	return any;
}

WaterCheck CheckWater(const uint16_t *land, const uint16_t *water, const uint16_t *real, int w, int h, int x, int y, uint16_t none,
	const WorldWaterPattern &shallow, const WorldWaterPattern &deep, int frame)
{
	WaterCheck r;
	const auto texel = [](const WorldWaterPattern &p, int px, int py, int f) {
		return p.texels[static_cast<size_t>(f % p.frames * p.h + Wrap(py, p.h)) * p.w + Wrap(px, p.w)];
	};
	for (int j = 0; j < h; j++) {
		for (int i = 0; i < w; i++) {
			const size_t k = static_cast<size_t>(j) * w + i;
			const int ws = Channel(water[k], 0), wd = Channel(water[k], 1);
			if (land[k] == none || water[k] == none || real[k] == none || (!ws && !wd)) continue;
			r.pixels++;
			const uint16_t s0 = texel(shallow, x + i, y + j, 0), sf = texel(shallow, x + i, y + j, frame);
			const uint16_t d0 = texel(deep, x + i, y + j, 0), df = texel(deep, x + i, y + j, frame);
			for (int c = 0; c < 3; c++) {
				const double by = (ws * (Channel(sf, c) - Channel(s0, c)) + wd * (Channel(df, c) - Channel(d0, c))) / 31.0;
				const double was = Channel(land[k], c), is = Channel(real[k], c);
				r.still += std::abs(was - is);
				r.moved += std::abs(std::clamp(was + by, 0.0, 31.0) - is);
			}
		}
	}
	if (r.pixels) {
		r.still /= 3.0 * r.pixels;
		r.moved /= 3.0 * r.pixels;
	}
	return r;
}
