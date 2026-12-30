// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/landpaint.h"

#include <algorithm>
#include <cstring>

namespace {
const int kStep = 32;

int Flat(int y) { return y * 0xb5 / 256; }

// The ground from (left, top) to (right, bottom), inclusive and within one column of kStep units, lying flat.
void DrawFlat(const LandSource &land, int left, int top, int right, int bottom, uint16_t *flat)
{
	const int first = Flat(top);
	for (int y = top; y <= bottom;) {
		const int next = std::min((y & ~63) + 64, bottom + 1);
		land.block(land.with, flat + static_cast<ptrdiff_t>(Flat(y) - first) * kLandFlatW, left, y, right - left + 1, Flat(next) - Flat(y));
		y = next;
	}
}

// A side of a square of kStep units: how high its two corners stand on the screen (in 1/256 of a pixel) and their light, and what each
// adds a pixel to the right.
struct Edge {
	int at = 0, light = 0, atStep = 0, lightStep = 0;
	Edge(const LandSource &land, int x, int y, int ground)
	{
		const int c = x / kStep, r = y / kStep, height = land.heights.At(c, r), lit = land.lights.At(c, r);
		atStep = (height - land.heights.At(c + 1, r)) * 8;
		lightStep = (land.lights.At(c + 1, r) - lit) * 8;
		at = ground - height * 256 + x % kStep * atStep;
		light = lit * 256 + x % kStep * lightStep;
	}
	bool Level() const { return !atStep && !lightStep && light >> 8 == 16; }
};
}

bool PaintLand(const LandSource &land, const int rect[4], int x, int y, int w, int h, uint16_t *flat, uint16_t *out)
{
	const int left = std::max(rect[0] & ~3, x), right = std::min(rect[2] | 3, x + w - 1);
	const int top = std::max(rect[1], y), bottom = std::min(rect[3], y + h - 1);
	if (left < 0 || top < 0) return false;
	const int from = ((top * 0x16a) >> 8) & ~(kStep - 1);
	int last = (((bottom * 0x16a) >> 8) & ~(kStep - 1)) + 0x19f;
	for (int x0 = left; x0 <= right && top <= bottom;) {
		const int c = x0 / kStep, x1 = std::min(c * kStep + kStep - 1, right);
		// The ground that shows in those rows: what is above them or hidden below is left out.
		int first = from;
		do {
			const int next = first + kStep, at = Flat(next) - top;
			if (at >= land.heights.At(c, next / kStep) || at >= land.heights.At(c + 1, next / kStep)) break;
			first = next;
		} while (first < last);
		last = (((bottom * 0x16a) >> 8) & ~(kStep - 1)) + 0x19f;
		do {
			const int line = last - (kStep - 1), at = Flat(line) - bottom;
			if (at <= land.heights.At(c, line / kStep) || at <= land.heights.At(c + 1, line / kStep)) break;
			last -= kStep;
		} while (first < last);

		DrawFlat(land, x0, first, x1, last, flat);
		const int origin = first * 0xb5 & ~255;
		for (int line = first; line <= last; line += kStep) {
			const int ground = line * 0xb5 & ~255, below = (line + kStep) * 0xb5 & ~255;
			Edge upper(land, x0, line, ground), lower(land, x0, line + kStep, below);
			if (upper.Level() && lower.Level() && land.heights.At(c, line / kStep) == land.heights.At(c, line / kStep + 1)) {
				// Flat and lit as usual: copied, with the row its lower side lies on.
				int row = upper.at >> 8, from8 = ground - origin;
				const int end = lower.at >> 8, until = std::min(end, bottom);
				if (row < top) {
					from8 += (below - ground) / (end - row) * (top - row);
					row = top;
				}
				const uint16_t *source = flat + static_cast<ptrdiff_t>(from8 >> 8) * kLandFlatW;
				uint16_t *to = out + static_cast<ptrdiff_t>(row - y) * w + (x0 - x);
				for (; row <= until; row++, source += kLandFlatW, to += w) memcpy(to, source, (x1 - x0 + 1) * sizeof(uint16_t));
				continue;
			}
			for (int i = x0; i <= x1; i++, upper.at += upper.atStep, lower.at += lower.atStep, upper.light += upper.lightStep, lower.light += lower.lightStep) {
				int row = upper.at >> 8;
				const int end = lower.at >> 8;
				if (row >= end) continue;
				const int step = (below - ground) / (end - row), lightStep = (lower.light - upper.light) / (end - row);
				int at = ground - origin, light = upper.light;
				if (row < top) {
					at += (top - row) * step;
					light += (top - row) * lightStep;
					row = top;
				}
				const uint16_t *source = flat + (i - x0);
				uint16_t *to = out + static_cast<ptrdiff_t>(row - y) * w + (i - x);
				for (const int until = std::min(end, bottom + 1); row < until; row++, at += step, light += lightStep, to += w) {
					const unsigned p = source[static_cast<ptrdiff_t>(at >> 8) * kLandFlatW], level = static_cast<unsigned>(light >> 8);
					*to = land.red[(p >> 10) + level * 32] | land.greenBlue[level * 1024 + (p & 1023)];
				}
			}
		}
		x0 = x1 + 1;
	}
	return true;
}

void ShrinkLand(const uint16_t *pixels, int pitch, int s, uint16_t none, uint16_t *to, int w, int h)
{
	for (int j = 0; j < h; j++) {
		const uint16_t *from = pixels + static_cast<ptrdiff_t>(j) * s * pitch;
		for (int i = 0; i < w; i++, from += s, to++) {
			if (s == 2) {
				const unsigned a = from[0], b = from[1], c = from[pitch], d = from[pitch + 1];
				if (!((a | b | c | d) & 0x8000)) {
					// The red and the blue at once: they are 10 bits apart, and four of them carry 2.
					const unsigned redBlue = (a & 0x7c1f) + (b & 0x7c1f) + (c & 0x7c1f) + (d & 0x7c1f) + 0x0802;
					const unsigned green = (a & 0x3e0) + (b & 0x3e0) + (c & 0x3e0) + (d & 0x3e0) + 0x40;
					*to = static_cast<uint16_t>(0x8000 | (redBlue >> 2 & 0x7c1f) | (green >> 2 & 0x3e0));
					continue;
				}
			}
			unsigned sum[3] = {}, k = 0;
			for (int y = 0; y < s; y++) {
				const uint16_t *row = from + static_cast<ptrdiff_t>(y) * pitch;
				for (int x = 0; x < s; x++) {
					if (row[x] == none) continue;
					for (int c = 0; c < 3; c++) sum[c] += row[x] >> (10 - 5 * c) & 31;
					k++;
				}
			}
			unsigned out = 0;
			if (k * 2 >= static_cast<unsigned>(s * s)) {
				out = 0x8000;
				for (int c = 0; c < 3; c++) out |= (sum[c] + k / 2) / k << (10 - 5 * c);
			}
			*to = static_cast<uint16_t>(out);
		}
	}
}
