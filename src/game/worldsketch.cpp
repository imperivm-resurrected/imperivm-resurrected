// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldsketch.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {
const int kFine = 32;
const float kFlat = 0xb5 / 256.0f;
// Texels of a type alone, at least, for its colour to be taken from them.
const int kLearnFrom = 32;

int Channel(uint16_t p, int c) { return (p >> (10 - 5 * c)) & 31; }

// Calls visit(texel, types, shares, light) for each texel that shows land: the types at the four corners of its square, how much there is of
// each, and what the light multiplies its colour by. What is further down is in front and comes later.
template <typename Visit>
void EachTexel(const WaterGrid &g, int x0, int y0, int w, int h, int scale, Visit visit)
{
	for (int i = 0; i < w; i++) {
		const float fx = std::clamp((x0 + (i + 0.5f) * scale) / kFine, 0.0f, static_cast<float>(g.fineCols));
		const int left = std::min(static_cast<int>(fx), g.fineCols - 1), right = std::min(left + 1, g.fineCols - 1);
		const float tx = fx - left;
		const auto across = [&](const std::vector<uint8_t> &grid, int row, int mask) {
			const uint8_t *line = &grid[static_cast<size_t>(std::min(row, g.fineRows - 1)) * g.fineCols];
			return (line[left] & mask) * (1 - tx) + (line[right] & mask) * tx;
		};
		const int col = std::min(left / 2, g.cols - 1), next = std::min(col + 1, g.cols - 1);
		const float tc = std::clamp(fx / 2 - col, 0.0f, 1.0f);
		float top = -across(g.heights, 0, 255), light = across(g.lights, 0, 31);
		for (int row = 0; row < g.fineRows; row++) {
			const float bottom = (row + 1) * kFine * kFlat - across(g.heights, row + 1, 255), after = across(g.lights, row + 1, 31);
			const int from = std::max(0, static_cast<int>(std::ceil((top - y0) / scale - 0.5f)));
			const int to = std::min(h - 1, static_cast<int>(std::ceil((bottom - y0) / scale - 0.5f)) - 1);
			for (int j = from; j <= to; j++) {
				const float t = (y0 + (j + 0.5f) * scale - top) / (bottom - top), fy = (row + t) / 2;
				const int r = std::min(static_cast<int>(fy), g.rows - 1), below = std::min(r + 1, g.rows - 1);
				const float tr = std::clamp(fy - r, 0.0f, 1.0f);
				const uint8_t *here = &g.types[static_cast<size_t>(r) * g.cols], *under = &g.types[static_cast<size_t>(below) * g.cols];
				const int types[4] = {here[col], here[next], under[col], under[next]};
				const float shares[4] = {(1 - tc) * (1 - tr), tc * (1 - tr), (1 - tc) * tr, tc * tr};
				visit(static_cast<size_t>(j) * w + i, types, shares, (light + (after - light) * t + 4) / 20);
			}
			top = bottom;
			light = after;
		}
	}
}
}

LandSketchCheck SketchLand(const WaterGrid &grid, int x0, int y0, const uint16_t means[256], LandSketch &out)
{
	LandSketchCheck check;
	const size_t size = static_cast<size_t>(std::max(out.w, 0)) * std::max(out.h, 0);
	if (!size || out.scale <= 0 || out.texels.size() != size || grid.cols <= 0 || grid.rows <= 0 || grid.fineCols <= 0 || grid.fineRows <= 0 ||
		grid.types.size() != static_cast<size_t>(grid.cols) * grid.rows || grid.heights.size() != static_cast<size_t>(grid.fineCols) * grid.fineRows ||
		grid.lights.size() != grid.heights.size())
		return check;

	struct Seen {
		double sum[3] = {}, light = 0;
		int texels = 0;
	};
	std::vector<Seen> seen(256);
	EachTexel(grid, x0, y0, out.w, out.h, out.scale, [&](size_t at, const int types[4], const float *, float light) {
		const uint16_t p = out.texels[at];
		if (!(p & 0x8000) || types[0] != types[1] || types[0] != types[2] || types[0] != types[3]) return;
		Seen &s = seen[types[0]];
		for (int c = 0; c < 3; c++) s.sum[c] += Channel(p, c);
		s.light += light;
		s.texels++;
	});
	float colours[256][3];
	for (int i = 0; i < 256; i++) {
		const bool learned = seen[i].texels >= kLearnFrom && seen[i].light > 0;
		check.learned += learned;
		for (int c = 0; c < 3; c++) colours[i][c] = learned ? static_cast<float>(seen[i].sum[c] / seen[i].light) : static_cast<float>(Channel(means[i], c));
	}

	std::vector<uint16_t> drawn(size, 0);
	EachTexel(grid, x0, y0, out.w, out.h, out.scale, [&](size_t at, const int types[4], const float *shares, float light) {
		// 5 bits a channel are few for a slope: neighbours round at different points.
		static const float kRound[4] = {0.125f, 0.625f, 0.875f, 0.375f};
		const float round = kRound[(at / out.w & 1) * 2 + (at % out.w & 1)];
		unsigned p = 0x8000;
		for (int c = 0; c < 3; c++) {
			float v = 0;
			for (int k = 0; k < 4; k++) v += colours[types[k]][c] * shares[k];
			p |= static_cast<unsigned>(std::clamp(v * light + round, 0.0f, 31.0f)) << (10 - 5 * c);
		}
		drawn[at] = static_cast<uint16_t>(p);
	});
	int64_t off = 0;
	for (size_t i = 0; i < size; i++) {
		if (!(out.texels[i] & 0x8000)) {
			out.texels[i] = drawn[i];
			continue;
		}
		if (!drawn[i]) continue;
		check.texels++;
		for (int c = 0; c < 3; c++) off += std::abs(Channel(out.texels[i], c) - Channel(drawn[i], c));
	}
	if (check.texels) check.off = static_cast<double>(off) / (3.0 * check.texels);
	return check;
}
