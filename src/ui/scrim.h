// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// The scrim: the dark layer that keeps the text painted straight on a theme's picture legible, whatever the picture is. It stands behind the main
// menu's column (when a theme's backdrop is under it) and behind the header of the full screens (title, tabs, caption line), and nowhere else:
// the text on a card has the card's own fill. It never touches the brand's own backdrop, which is dark already, so the default look is the same.
//
// What it guarantees (tests/test_scrim.cpp): the text colours of the default look keep a WCAG contrast ratio of at least 4.5:1 (the 3:1 of large
// text and marks for the red accent) over any picture. Contrast is (L1 + 0.05) / (L2 + 0.05), L the relative luminance of each colour, L1 the lighter.
// The worst picture is a white one: with the shade at L = 0.006 (pal::bg), the share of the shade must put it at L <= 0.034 for the dimmest text
// (pal::caption, L = 0.33), and 86 % does it, with 4.6. That is the target of every picture: the scrim is as strong as the picture needs to get
// where a white one gets, and no stronger (ScrimNeed). A white picture gets the 86 %; a picture already at or below that luminance gets none.
namespace ui {

// The share of the picture that the shade replaces where the scrim is at full strength: what a white picture gets, the most any picture gets. The
// maintainer's taste call: the lower, the more of the picture shows and the less the dimmest text reads over a light one.
constexpr int kScrimPercent = 86;
// How far the scrim's edge takes to fade out, in pixels of a 1080p screen (they scale with it): the menu's column fades to the right, the header
// of the full screens downwards. The fade is the smootherstep curve (ScrimStrength), whose slope is nil at both ends: the picture is left at one end
// and the full strength is reached at the other with no corner. At 160 and 48 pixels, the old straight fade, its start and end were seen as a line;
// at twice that the steepest step between two pixels is 2/256 of the strength.
constexpr int kScrimFadeMenu = 320, kScrimFadeHeader = 96;
// The side, in pixels of a 1080p screen, of the squares the picture is looked at in (ScrimNeed): a text stroke is a few pixels and a letter some twenty,
// so a bright spot smaller than a square is a speck the text goes over, and one as big as a square is what the scrim protects.
constexpr int kScrimCell = 8;
// How far, in pixels of a 1080p screen, what the scrim needs at a column reaches the ones next to it (ScrimSmooth): it follows the picture, with no
// step at a bright thing's edge, and it is never less than the picture needs anywhere in that distance. With 128, a step takes 2/256 of the strength
// a pixel, as steep as the fade.
constexpr int kScrimSmooth = 128;

// The strength, 0 to 256, at `pos` pixels from the screen's edge: full up to `solid`, then falling to nothing over `fade` along the smootherstep
// curve 6t^5 - 15t^4 + 10t^3 (t, 0 to 1, how far into the fade).
constexpr int ScrimStrength(int pos, int solid, int fade)
{
	if (pos < solid) return 256;
	if (fade <= 0 || pos >= solid + fade) return 0;
	const int64_t t = (static_cast<int64_t>(pos - solid) << 16) / fade;
	const int64_t t3 = (((t * t) >> 16) * t) >> 16;
	const int64_t eased = (t3 * ((((t * 6 - 15 * 65536) * t) >> 16) + 10 * 65536)) >> 16;
	return 256 - static_cast<int>((256 * eased + 32768) >> 16);
}

// `base` pixels of a 1080p screen at the screen's scale `s`, at least 1.
inline int ScrimScaled(int base, float s) { return std::max(1, static_cast<int>(base * s + 0.5f)); }

// The strength of a column at `ramp` (ScrimStrength) for a picture that needs `need` (ScrimNeed): the ramp, scaled down.
constexpr int ScrimScale(int ramp, int need) { return ramp * need / 256; }

// How much of the picture is kept, 0 to 256, at the given strength (256: all of the shade): 256 is no change at all, which is any strength up to 1.
constexpr int ScrimKeep(int strength) { return 256 - 256 * kScrimPercent / 100 * strength / 256; }

// `px` (0x00RRGGBB) taken toward `shade` by what ScrimKeep left of it.
constexpr uint32_t ScrimMix(uint32_t px, uint32_t shade, int keep)
{
	const uint32_t k = static_cast<uint32_t>(keep);
	const uint32_t rb = ((px & 0xff00ff) * k + (shade & 0xff00ff) * (256 - k)) >> 8;
	const uint32_t g = ((px & 0x00ff00) * k + (shade & 0x00ff00) * (256 - k)) >> 8;
	return (rb & 0xff00ff) | (g & 0x00ff00);
}

// `px` taken toward `shade` by kScrimPercent at the given strength (256: all of it).
constexpr uint32_t ScrimPixel(uint32_t px, uint32_t shade, int strength) { return ScrimMix(px, shade, ScrimKeep(strength)); }

// The WCAG relative luminance of each channel's value, weighted, in tables (the weights of the red, the green and the blue).
struct ScrimLuminance {
	float r[256];
	float g[256];
	float b[256];
	ScrimLuminance()
	{
		for (int i = 0; i < 256; i++) {
			const double c = i / 255.0;
			double lin = c / 12.92;
			if (c > 0.04045) lin = pow((c + 0.055) / 1.055, 2.4);
			r[i] = static_cast<float>(0.2126 * lin);
			g[i] = static_cast<float>(0.7152 * lin);
			b[i] = static_cast<float>(0.0722 * lin);
		}
	}
	float Of(uint32_t rgb) const { return r[(rgb >> 16) & 255] + g[(rgb >> 8) & 255] + b[rgb & 255]; }
};
inline const ScrimLuminance &ScrimLuminances()
{
	static const ScrimLuminance table;
	return table;
}

// What the part [x0, x1) x [y0, y1) of the picture `px` (`stride` pixels a row, 0x00RRGGBB, any alpha is left out as it is when painted) needs, for
// each of its columns (element x - x0): the least strength, 0 to 256, for the text on it to read as well as on a white picture, that is, the least that
// brings every square of `cell` pixels in the column's own `cell` columns to the luminance a white picture has with the scrim at full strength (the share
// of the shade `shade` replaces of it, kScrimPercent). A square's luminance is the mean of its pixels' once shaded, which is what a letter's neighbourhood
// looks like to the eye: a spot at least a square big is protected, a speck smaller than that, like a star or a grain of noise, is averaged with what is
// around it. A pixel channel below the shade's is taken as the shade's, which only makes the picture lighter. A black picture needs 0 and a white one 256.
// The shade is taken toward over a pixel's own colour, so a coloured pixel is shaded channel by channel exactly as it will be painted.
// The squares are all walked once, at the cost of reading each pixel once for the strength that is the highest so far (a square that already reads well at
// it costs no more) and a bisection for the one that does not: never meant for a frame, but for the time a picture or its size is new.
inline std::vector<int> ScrimNeeds(const uint32_t *px, int stride, int x0, int y0, int x1, int y1, int cell, uint32_t shade)
{
	if (!px || cell < 1 || x1 <= x0 || y1 <= y0) return std::vector<int>(static_cast<size_t>(std::max(0, x1 - x0)), 0);
	const ScrimLuminance &lum = ScrimLuminances();
	const int sr = (shade >> 16) & 255, sg = (shade >> 8) & 255, sb = shade & 255;
	const float target = lum.Of(ScrimPixel(0xffffff, shade, 256));
	std::vector<int> out(static_cast<size_t>(x1 - x0));
	for (int cx = x0; cx < x1; cx += cell) {
		const int ex = std::min(cx + cell, x1);
		int need = 0;
		for (int cy = y0; cy < y1 && need < 256; cy += cell) {
			const int ey = std::min(cy + cell, y1);
			const float limit = target * static_cast<float>((ex - cx) * (ey - cy));
			// Whether the square, with the scrim at strength `k`, is at the target luminance.
			auto reads = [&](int k) {
				const int keep = ScrimKeep(k), other = 256 - keep;
				float sum = 0;
				for (int y = cy; y < ey; y++) {
					const uint32_t *row = px + static_cast<size_t>(y) * stride;
					for (int x = cx; x < ex; x++) {
						const int r = std::max(static_cast<int>((row[x] >> 16) & 255), sr), g = std::max(static_cast<int>((row[x] >> 8) & 255), sg), b = std::max(static_cast<int>(row[x] & 255), sb);
						sum += lum.r[(r * keep + sr * other) >> 8] + lum.g[(g * keep + sg * other) >> 8] + lum.b[(b * keep + sb * other) >> 8];
					}
				}
				return sum <= limit;
			};
			if (reads(need)) continue;
			// `need` does not read, 256 does (nothing is lighter than white): the least that does lies between.
			int lo = need, hi = 256;
			while (hi - lo > 1) {
				const int mid = (lo + hi) / 2;
				(reads(mid) ? hi : lo) = mid;
			}
			need = hi;
		}
		std::fill(out.begin() + (cx - x0), out.begin() + (ex - x0), need);
	}
	return out;
}

// The most of ScrimNeeds: what the whole part needs.
inline int ScrimNeed(const uint32_t *px, int stride, int x0, int y0, int x1, int y1, int cell, uint32_t shade)
{
	const std::vector<int> needs = ScrimNeeds(px, stride, x0, y0, x1, y1, cell, shade);
	return needs.empty() ? 0 : *std::max_element(needs.begin(), needs.end());
}

// Makes what the columns need (ScrimNeeds, joined) change slowly along them, where it must not go lower than it was: each column takes the most of
// the ones within `radius` of it, and the result is that spread out by two box blurs of half the radius each, so no column is further than `radius`
// from the ones it is the mean of. The strongest need is never lowered, and a step from 0 to 256 takes about 2 * radius columns: the steepest slope is
// 256 / (radius + 1) a column. The ends repeat their value outward.
inline void ScrimSmooth(std::vector<int> &v, int radius)
{
	const int n = static_cast<int>(v.size());
	if (n < 2 || radius < 1) return;
	std::vector<int> t(v);
	for (int i = 0; i < n; i++) {
		int most = 0;
		for (int j = std::max(0, i - radius); j <= std::min(n - 1, i + radius); j++) most = std::max(most, t[j]);
		v[i] = most;
	}
	const int half = std::max(1, radius / 2), width = 2 * half + 1;
	for (int pass = 0; pass < 2; pass++) {
		t = v;
		for (int i = 0; i < n; i++) {
			int sum = 0;
			for (int j = i - half; j <= i + half; j++) sum += t[std::max(0, std::min(n - 1, j))];
			v[i] = (sum + width - 1) / width;
		}
	}
}

// The ScrimKeep of each of the `w` columns of a screen: `needs` (one per column of the solid part, from the left, joined and smoothed: the last repeats
// to the right) under the fade of the column's edge (ScrimStrength over `solid` and `fade`).
inline std::vector<int> ScrimKeeps(const std::vector<int> &needs, int w, int solid, int fade)
{
	std::vector<int> keeps(static_cast<size_t>(std::max(0, w)), 256);
	if (needs.empty()) return keeps;
	for (int x = 0; x < w; x++) keeps[x] = ScrimKeep(ScrimScale(ScrimStrength(x, solid, fade), needs[std::min<size_t>(x, needs.size() - 1)]));
	return keeps;
}

// Shades the first columns of `rows` rows of `px` (`stride` pixels a row) by `keeps` (ScrimKeeps), up to the first that keeps all of the picture: the
// fade never rises again, so what is after it is left as it is and costs nothing.
inline void ScrimShadeColumns(uint32_t *px, int stride, int rows, const std::vector<int> &keeps, uint32_t shade)
{
	size_t shaded = 0;
	while (shaded < keeps.size() && keeps[shaded] < 256) shaded++;
	for (int y = 0; y < rows; y++) {
		uint32_t *row = px + static_cast<size_t>(y) * stride;
		for (size_t x = 0; x < shaded; x++) row[x] = ScrimMix(row[x], shade, keeps[x]);
	}
}

// Shades the first `rows` rows of `px` (`w` pixels a row, `stride` between them) for a header that needs `needs` (one per column, smoothed): the strength
// of a column at a row is its need under the fade of the band's lower edge (ScrimStrength over `solid` and `fade`).
inline void ScrimShadeBand(uint32_t *px, int stride, int w, int rows, const std::vector<int> &needs, int solid, int fade, uint32_t shade)
{
	if (needs.size() < static_cast<size_t>(w)) return;
	for (int y = 0; y < rows; y++) {
		const int ramp = ScrimStrength(y, solid, fade);
		uint32_t *row = px + static_cast<size_t>(y) * stride;
		for (int x = 0; x < w; x++) row[x] = ScrimMix(row[x], shade, ScrimKeep(ScrimScale(ramp, needs[x])));
	}
}


}
