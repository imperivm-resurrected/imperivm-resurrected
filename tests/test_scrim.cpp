// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "check.h"

#include <cmath>

#include "ui/scrim.h"
#include "ui/uikit.h"

using namespace ui;

namespace {

double Channel(uint32_t v)
{
	const double c = v / 255.0;
	return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

// WCAG relative luminance of 0x00RRGGBB.
double Luminance(uint32_t rgb)
{
	return 0.2126 * Channel((rgb >> 16) & 255) + 0.7152 * Channel((rgb >> 8) & 255) + 0.0722 * Channel(rgb & 255);
}

// WCAG contrast ratio: (lighter + 0.05) / (darker + 0.05).
double Contrast(uint32_t a, uint32_t b)
{
	const double la = Luminance(a), lb = Luminance(b);
	return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// The same, with the second given as a luminance.
double ContrastOver(uint32_t text, double luminance)
{
	const double lt = Luminance(text);
	return (std::max(lt, luminance) + 0.05) / (std::min(lt, luminance) + 0.05);
}

struct Pic {
	int w, h;
	std::vector<uint32_t> px;
	Pic(int w_, int h_, uint32_t fill) : w(w_), h(h_), px(static_cast<size_t>(w_) * h_, fill) {}
	uint32_t &At(int x, int y) { return px[static_cast<size_t>(y) * w + x]; }
};

// A deterministic noise, for the pictures nobody drew.
uint32_t Next(uint32_t &state)
{
	state = state * 1664525u + 1013904223u;
	return state >> 8;
}

Pic Solid(uint32_t rgb) { return Pic(128, 96, rgb); }

Pic Ramp(bool across)
{
	Pic p(128, 96, 0);
	for (int y = 0; y < p.h; y++) {
		for (int x = 0; x < p.w; x++) {
			const uint32_t v = across ? x * 255 / (p.w - 1) : y * 255 / (p.h - 1);
			p.At(x, y) = v * 0x010101u;
		}
	}
	return p;
}

Pic Spot(int x0, int y0, int side, uint32_t on, uint32_t off)
{
	Pic p(128, 96, off);
	for (int y = y0; y < y0 + side; y++) {
		for (int x = x0; x < x0 + side; x++) p.At(x, y) = on;
	}
	return p;
}

Pic Noise(uint32_t seed, uint32_t mask)
{
	Pic p(128, 96, 0);
	for (uint32_t &v : p.px) v = Next(seed) & mask;
	return p;
}

Pic Checker()
{
	Pic p(128, 96, 0);
	for (int y = 0; y < p.h; y++) {
		for (int x = 0; x < p.w; x++) p.At(x, y) = (x + y) & 1 ? 0xffffffu : 0x000000u;
	}
	return p;
}

std::vector<Pic> Pictures()
{
	std::vector<Pic> all;
	for (uint32_t rgb : {0x000000u, 0x101010u, 0x303030u, 0x606060u, 0x8a7d6bu, 0xc0c0c0u, 0xffffffu, 0xff0000u, 0x00ff00u, 0x0000ffu, 0xffff00u, 0x00ffffu, 0xff00ffu}) all.push_back(Solid(rgb));
	all.push_back(Ramp(true));
	all.push_back(Ramp(false));
	// A white spot on black, bigger than a square and aligned with the squares, and not aligned, and one at the very edge of the part that is looked at.
	all.push_back(Spot(24, 24, 16, 0xffffff, 0));
	all.push_back(Spot(27, 31, 17, 0xffffff, 0));
	all.push_back(Spot(88, 70, 8, 0xffffff, 0x202020));
	all.push_back(Noise(1, 0xffffff));
	all.push_back(Noise(7, 0x7f7f7f));
	all.push_back(Noise(9, 0x3f3f3f));
	all.push_back(Checker());
	return all;
}

// The luminance of the pictures' squares as they are painted: the mean over the `cell` x `cell` square at (cx, cy), with the pixel at column x shaded by `keeps[x]`.
double SquareLuminance(const Pic &p, const std::vector<int> &keeps, uint32_t shade, int cx, int cy, int cell)
{
	double sum = 0;
	int n = 0;
	for (int y = cy; y < std::min(p.h, cy + cell); y++) {
		for (int x = cx; x < std::min(static_cast<int>(keeps.size()), cx + cell); x++) {
			sum += Luminance(ScrimMix(p.px[static_cast<size_t>(y) * p.w + x] & 0xffffff, shade, keeps[x]));
			n++;
		}
	}
	return sum / n;
}

// What the main menu makes of a picture: the needs of its solid columns, smoothed, under the fade.
std::vector<int> MenuKeeps(const Pic &p, int solid, int fade, int cell, int smooth, uint32_t shade)
{
	std::vector<int> needs = ScrimNeeds(p.px.data(), p.w, 0, 0, solid, p.h, cell, shade);
	ScrimSmooth(needs, smooth);
	return ScrimKeeps(needs, p.w, solid, fade);
}

void TextReadsOverTheWhitestPicture()
{
	const uint32_t white = 0xffffff, shade = PixelOf(pal::bg);
	const uint32_t over = ScrimPixel(white, shade, 256);
	// What a picture does without the scrim, so the check means something.
	CHECK(Contrast(PixelOf(pal::caption), white) < 3.0);
	// The text of the menu and of the header, on the scrim at full strength, the 4.5:1 of normal text.
	CHECK(Contrast(PixelOf(pal::text), over) >= 4.5);
	CHECK(Contrast(PixelOf(pal::textDim), over) >= 4.5);
	CHECK(Contrast(PixelOf(pal::caption), over) >= 4.5);
	// The red accent (the chevron, the name of a theme with no logo) is a mark or large text: 3:1.
	CHECK(Contrast(PixelOf(pal::redText), over) >= 3.0);
}

void TheFullStrengthIsWhatItAlwaysWas()
{
	const uint32_t shade = PixelOf(pal::bg);
	// 86 % of a white picture replaced by the shade, as before the scrim followed the picture: the same bytes.
	const uint32_t keep = 256 - static_cast<uint32_t>(256 * 86 / 100 * 256 / 256);
	CHECK_EQ(ScrimKeep(256), static_cast<int>(keep));
	CHECK_EQ(ScrimKeep(0), 256);
	CHECK_EQ(ScrimKeep(1), 256);
	const uint32_t rb = ((0xffffffu & 0xff00ff) * keep + (shade & 0xff00ff) * (256 - keep)) >> 8, g = ((0xffffffu & 0x00ff00) * keep + (shade & 0x00ff00) * (256 - keep)) >> 8;
	CHECK_EQ(ScrimPixel(0xffffff, shade, 256), (rb & 0xff00ff) | (g & 0x00ff00));
	// No strength leaves the picture as it is; a dark picture only gets darker, never lighter than it was.
	CHECK_EQ(ScrimPixel(0x8a7d6b, shade, 0), 0x8a7d6bu);
	for (uint32_t px : {0x000000u, 0x303030u, 0x8a7d6bu, 0xffffffu}) {
		for (int strength : {64, 128, 256}) CHECK(Luminance(ScrimPixel(px, shade, strength)) <= std::max(Luminance(px), Luminance(shade)) + 1e-9);
	}
	// More strength, darker.
	CHECK(Luminance(ScrimPixel(0xffffff, shade, 256)) < Luminance(ScrimPixel(0xffffff, shade, 128)));
}

void TheFadeIsSmoothAndEndsAtBothSides()
{
	CHECK_EQ(ScrimStrength(0, 100, 50), 256);
	CHECK_EQ(ScrimStrength(99, 100, 50), 256);
	CHECK_EQ(ScrimStrength(100, 100, 50), 256);
	CHECK_EQ(ScrimStrength(125, 100, 50), 128);
	CHECK_EQ(ScrimStrength(150, 100, 50), 0);
	CHECK_EQ(ScrimStrength(1000, 100, 50), 0);
	CHECK_EQ(ScrimStrength(120, 100, 0), 0);
	// Never rises, and no pixel is more than a few 256ths from the next: a straight 160-pixel fade steps 2 at a time and the curve's steepest is 1.875 times
	// the straight one over the same width. Both of the fades in use, at 1080p and at the smallest and the largest scale.
	for (int fade : {kScrimFadeMenu, kScrimFadeHeader, kScrimFadeMenu / 2, kScrimFadeMenu * 4, kScrimFadeHeader * 4}) {
		const int steepest = (256 * 15 / 8 + fade - 1) / fade + 1;
		int prev = 256;
		for (int pos = 0; pos < 100 + fade + 10; pos++) {
			const int now = ScrimStrength(pos, 100, fade);
			CHECK(now <= prev);
			CHECK(prev - now <= steepest);
			prev = now;
		}
		CHECK_EQ(prev, 0);
	}
	// At 1080p the menu's fade steps at most 2/256 a pixel, the header's 5.
	int most = 0;
	for (int pos = 0; pos < 1000; pos++) most = std::max(most, ScrimStrength(pos, 0, kScrimFadeMenu) - ScrimStrength(pos + 1, 0, kScrimFadeMenu));
	CHECK(most <= 2);
	most = 0;
	for (int pos = 0; pos < 1000; pos++) most = std::max(most, ScrimStrength(pos, 0, kScrimFadeHeader) - ScrimStrength(pos + 1, 0, kScrimFadeHeader));
	CHECK(most <= 5);
	// The fade is longer than it was (the straight 160 and 48).
	CHECK(kScrimFadeMenu >= 2 * 160 && kScrimFadeHeader >= 2 * 48);
	// A column's strength is the picture's need under the fade: the need where the fade is whole, none where it is out.
	CHECK_EQ(ScrimScale(256, 200), 200);
	CHECK_EQ(ScrimScale(128, 200), 100);
	CHECK_EQ(ScrimScale(0, 200), 0);
	CHECK_EQ(ScrimScale(256, 0), 0);
}

void ADarkPictureNeedsNoneAndAWhiteOneAllOfIt()
{
	const uint32_t shade = PixelOf(pal::bg);
	const Pic black = Solid(0), white = Solid(0xffffff);
	CHECK_EQ(ScrimNeed(black.px.data(), black.w, 0, 0, black.w, black.h, 8, shade), 0);
	CHECK_EQ(ScrimNeed(white.px.data(), white.w, 0, 0, white.w, white.h, 8, shade), 256);
	// Whatever is as dark as a white picture is with the scrim at full strength is dark enough as it is.
	const double target = Luminance(ScrimPixel(0xffffff, shade, 256));
	int lastDark = -1, firstLight = 256;
	for (int v = 0; v < 256; v++) {
		const Pic grey = Solid(v * 0x010101u);
		const int need = ScrimNeed(grey.px.data(), grey.w, 0, 0, grey.w, grey.h, 8, shade);
		if (Luminance(v * 0x010101u) <= target * 0.999) {
			CHECK_EQ(need, 0);
			lastDark = v;
		}
		else if (Luminance(v * 0x010101u) > target * 1.001) {
			CHECK(need > 0);
			firstLight = std::min(firstLight, v);
		}
	}
	CHECK(lastDark >= 40 && firstLight <= 60);
	// A picture that needs something, with that on it, is at the target: not lighter (it would not read) and not much darker (more shade than it needs).
	for (int v : {80, 128, 200}) {
		const Pic grey = Solid(v * 0x010101u);
		const int need = ScrimNeed(grey.px.data(), grey.w, 0, 0, grey.w, grey.h, 8, shade);
		CHECK(Luminance(ScrimPixel(v * 0x010101u, shade, need)) <= target * 1.001);
		CHECK(Luminance(ScrimPixel(v * 0x010101u, shade, need - 2)) > target);
	}
	// Alpha is not part of what is painted, so it is not part of what is looked at.
	Pic clear = Ramp(true), opaque = Ramp(true);
	for (uint32_t &px : clear.px) px |= 0x00000000u;
	for (uint32_t &px : opaque.px) px |= 0xff000000u;
	CHECK_EQ(ScrimNeed(clear.px.data(), clear.w, 0, 0, clear.w, clear.h, 8, shade), ScrimNeed(opaque.px.data(), opaque.w, 0, 0, opaque.w, opaque.h, 8, shade));
}

void TheNeedGrowsWithTheLightOfThePicture()
{
	const uint32_t shade = PixelOf(pal::bg);
	// Greys, from black to white: never less than the one before.
	int prev = 0;
	for (int v = 0; v < 256; v++) {
		const Pic grey = Solid(v * 0x010101u);
		const int need = ScrimNeed(grey.px.data(), grey.w, 0, 0, grey.w, grey.h, 8, shade);
		CHECK(need >= prev);
		prev = need;
	}
	// A picture with a lighter part needs at least what the same picture without it does, and one with a darker part no less than the lightest part.
	const Pic dim = Spot(0, 0, 0, 0, 0x404040), brighter = Spot(24, 24, 16, 0x808080, 0x404040), whiter = Spot(24, 24, 16, 0xffffff, 0x404040);
	const int a = ScrimNeed(dim.px.data(), dim.w, 0, 0, dim.w, dim.h, 8, shade), b = ScrimNeed(brighter.px.data(), brighter.w, 0, 0, brighter.w, brighter.h, 8, shade),
		c = ScrimNeed(whiter.px.data(), whiter.w, 0, 0, whiter.w, whiter.h, 8, shade);
	CHECK(a <= b && b <= c);
	CHECK_EQ(c, 256);
	// A coloured picture is shaded channel by channel as it is painted: pure blue is darker than grey, so it needs less than the grey of the same value.
	const Pic blue = Solid(0x0000ff), grey = Solid(0xffffff);
	CHECK(ScrimNeed(blue.px.data(), blue.w, 0, 0, blue.w, blue.h, 8, shade) < ScrimNeed(grey.px.data(), grey.w, 0, 0, grey.w, grey.h, 8, shade));
}

void TheTextReadsOverEveryPicture()
{
	const uint32_t shade = PixelOf(pal::bg);
	// The guarantee, from scratch: the squares as the menu paints them (the column's strength it is given, the fade after it), measured here with the
	// luminance this file computes, not the one the scrim does. Over every one of them the text of the default look reads as it does over the white one.
	const int cell = 8, solid = 96, fade = 32;
	for (const Pic &p : Pictures()) {
		for (int smooth : {0, 16, 40}) {
			const std::vector<int> keeps = MenuKeeps(p, solid, fade, cell, smooth, shade);
			for (int cy = 0; cy < p.h; cy += cell) {
				for (int cx = 0; cx < solid; cx += cell) {
					const double lum = SquareLuminance(p, keeps, shade, cx, cy, cell);
					CHECK(ContrastOver(PixelOf(pal::text), lum) >= 4.5);
					CHECK(ContrastOver(PixelOf(pal::textDim), lum) >= 4.5);
					CHECK(ContrastOver(PixelOf(pal::caption), lum) >= 4.5);
					CHECK(ContrastOver(PixelOf(pal::redText), lum) >= 3.0);
				}
			}
		}
	}
	// And for a header: the strength of each column under the rows' fade, the rows where the text is.
	for (const Pic &p : Pictures()) {
		const int rows = 48;
		std::vector<int> needs = ScrimNeeds(p.px.data(), p.w, 0, 0, p.w, rows, cell, shade);
		ScrimSmooth(needs, 24);
		Pic shaded = p;
		ScrimShadeBand(shaded.px.data(), shaded.w, shaded.w, p.h, needs, rows, 16, shade);
		for (int cy = 0; cy < rows; cy += cell) {
			for (int cx = 0; cx < p.w; cx += cell) {
				double sum = 0;
				for (int y = cy; y < cy + cell; y++) {
					for (int x = cx; x < cx + cell; x++) sum += Luminance(shaded.px[static_cast<size_t>(y) * p.w + x] & 0xffffff);
				}
				CHECK(ContrastOver(PixelOf(pal::caption), sum / (cell * cell)) >= 4.5);
				CHECK(ContrastOver(PixelOf(pal::text), sum / (cell * cell)) >= 4.5);
			}
		}
	}
}

void ABrightSpotUnderOneItemIsProtected()
{
	const uint32_t shade = PixelOf(pal::bg);
	// A white spot as big as a square, on black: the strength where it is must be the full one, whatever the rest.
	for (int x0 : {24, 27, 80}) {
		const Pic p = Spot(x0, 40, 16, 0xffffff, 0);
		const std::vector<int> needs = ScrimNeeds(p.px.data(), p.w, 0, 0, 96, p.h, 8, shade);
		int atSpot = 0;
		for (int x = x0; x < x0 + 16; x++) atSpot = std::max(atSpot, needs[x]);
		CHECK_EQ(atSpot, 256);
		// And away from it, with the spot further than the smoothing reaches, none.
		CHECK_EQ(needs[(x0 + 48) % 96], 0);
	}
	// A speck much smaller than a square (a star, a grain) is averaged with what is around it: it does not ask for the full strength of a spot.
	const Pic star = Spot(40, 40, 2, 0xffffff, 0);
	CHECK(ScrimNeed(star.px.data(), star.w, 0, 0, star.w, star.h, 8, shade) < 200);
}

void TheNeedChangesSlowlyAlongTheColumns()
{
	const uint32_t shade = PixelOf(pal::bg);
	// Whatever the raw needs, one random cell to the next, smoothed they never take a step bigger than the radius allows and never fall under what was needed.
	std::vector<int> raw(400);
	uint32_t state = 3;
	for (size_t i = 0; i < raw.size(); i++) raw[i] = (i / 8 % 2 == 0) ? static_cast<int>(Next(state) % 257) : 0;
	for (int radius : {4, 16, 64, 128}) {
		std::vector<int> v = raw;
		ScrimSmooth(v, radius);
		int steepest = 0;
		for (size_t i = 0; i < v.size(); i++) {
			CHECK(v[i] >= raw[i]);
			CHECK(v[i] <= 256);
			if (i) steepest = std::max(steepest, std::abs(v[i] - v[i - 1]));
		}
		CHECK(steepest <= 256 / (radius + 1) + 2);
	}
	// A 0 to 256 step at the radius the menu uses: no pixel changes more than 2/256.
	std::vector<int> step(800, 0);
	for (size_t i = 400; i < step.size(); i++) step[i] = 256;
	ScrimSmooth(step, kScrimSmooth);
	int steepest = 0;
	for (size_t i = 1; i < step.size(); i++) steepest = std::max(steepest, step[i] - step[i - 1]);
	CHECK(steepest <= 2);
	CHECK_EQ(step.front(), 0);
	CHECK_EQ(step.back(), 256);
	// A flat need stays as it is, edges included; none and all stay none and all.
	for (int level : {0, 77, 256}) {
		std::vector<int> flat(200, level);
		ScrimSmooth(flat, 32);
		for (int v : flat) CHECK_EQ(v, level);
	}
	// The picture's own step, a bright half next to a dark one, comes out smooth and as strong as the bright half needs where it is.
	const Pic p = Spot(0, 0, 0, 0, 0);
	Pic half = p;
	for (int y = 0; y < half.h; y++) {
		for (int x = 0; x < 64; x++) half.At(x, y) = 0xffffff;
	}
	const std::vector<int> keeps = MenuKeeps(half, 128, 16, 8, 24, shade);
	CHECK_EQ(keeps[0], ScrimKeep(256));
	CHECK_EQ(keeps[63], ScrimKeep(256));
	CHECK_EQ(keeps[127], 256);
	// A step of 0 to 256 over a radius of 24 is 256 / 25 a column of strength, 86 % of it a column of what is kept.
	for (size_t x = 1; x < keeps.size(); x++) CHECK(std::abs(keeps[x] - keeps[x - 1]) <= (256 / 25 + 2) * 86 / 100 + 1);
}

void TheKeepsAndTheBandFollowTheNeed()
{
	const uint32_t shade = PixelOf(pal::bg);
	const std::vector<int> all(100, 256), none(100, 0);
	const std::vector<int> keeps = ScrimKeeps(all, 160, 100, 40);
	CHECK_EQ(keeps.size(), static_cast<size_t>(160));
	CHECK_EQ(keeps[0], ScrimKeep(256));
	CHECK_EQ(keeps[99], ScrimKeep(256));
	CHECK_EQ(keeps[159], 256);
	// A dark picture: nothing to shade, so nothing is touched, and the per-frame loop has no columns to walk.
	for (int keep : ScrimKeeps(none, 160, 100, 40)) CHECK_EQ(keep, 256);
	Pic dark = Solid(0x101010);
	const Pic before = dark;
	ScrimShadeColumns(dark.px.data(), dark.w, dark.h, ScrimKeeps(none, dark.w, 96, 32), shade);
	CHECK(dark.px == before.px);
	// A white one: the first columns are the old white shaded 86 %, then the fade, then it is as it was.
	Pic white = Solid(0xffffff);
	ScrimShadeColumns(white.px.data(), white.w, white.h, ScrimKeeps(std::vector<int>(96, 256), white.w, 96, 32), shade);
	CHECK_EQ(white.At(0, 0), ScrimPixel(0xffffff, shade, 256));
	CHECK_EQ(white.At(95, 95), ScrimPixel(0xffffff, shade, 256));
	CHECK_EQ(white.At(127, 0), 0xffffffu);
	CHECK(Luminance(white.At(112, 10)) > Luminance(white.At(96, 10)) && Luminance(white.At(112, 10)) < Luminance(white.At(127, 10)));
	// The band: the rows under the line the need says, none below the fade, and the picture's other columns' rows are the same.
	Pic band = Solid(0xffffff);
	ScrimShadeBand(band.px.data(), band.w, band.w, band.h, std::vector<int>(band.w, 256), 40, 24, shade);
	CHECK_EQ(band.At(5, 0), ScrimPixel(0xffffff, shade, 256));
	CHECK_EQ(band.At(5, 39), ScrimPixel(0xffffff, shade, 256));
	CHECK_EQ(band.At(5, 64), 0xffffffu);
	CHECK_EQ(band.At(5, 95), 0xffffffu);
	Pic bandDark = Solid(0x101010);
	ScrimShadeBand(bandDark.px.data(), bandDark.w, bandDark.w, bandDark.h, std::vector<int>(bandDark.w, 0), 40, 24, shade);
	CHECK(bandDark.px == before.px);
}

void TheResultIsTheSameEveryTime()
{
	const uint32_t shade = PixelOf(pal::bg);
	for (const Pic &p : Pictures()) {
		Pic copy = p;
		CHECK(ScrimNeeds(p.px.data(), p.w, 0, 0, 96, p.h, 8, shade) == ScrimNeeds(copy.px.data(), copy.w, 0, 0, 96, copy.h, 8, shade));
		CHECK(MenuKeeps(p, 96, 32, 8, 16, shade) == MenuKeeps(copy, 96, 32, 8, 16, shade));
	}
}

void TheEdgesOfThePictureAreHandled()
{
	const uint32_t shade = PixelOf(pal::bg);
	// Tiny pictures, a cell bigger than the picture, an empty part and no picture at all.
	const uint32_t one[1] = {0xffffff}, none[1] = {0};
	CHECK_EQ(ScrimNeed(one, 1, 0, 0, 1, 1, 8, shade), 256);
	CHECK_EQ(ScrimNeed(none, 1, 0, 0, 1, 1, 8, shade), 0);
	CHECK_EQ(ScrimNeed(one, 1, 0, 0, 0, 1, 8, shade), 0);
	CHECK_EQ(ScrimNeed(nullptr, 1, 0, 0, 1, 1, 8, shade), 0);
	CHECK_EQ(ScrimNeed(one, 1, 0, 0, 1, 1, 0, shade), 0);
	CHECK(ScrimNeeds(one, 1, 0, 0, 0, 1, 8, shade).empty());
	// A part that is not a whole number of cells, and one that starts inside the picture: the same as the cells of the part.
	const Pic p = Spot(70, 10, 16, 0xffffff, 0);
	CHECK_EQ(ScrimNeed(p.px.data(), p.w, 65, 3, 93, 41, 8, shade), 256);
	CHECK_EQ(ScrimNeed(p.px.data(), p.w, 0, 0, 60, p.h, 8, shade), 0);
	// An empty vector of needs (no column) shades nothing.
	const std::vector<int> keeps = ScrimKeeps({}, 10, 5, 5);
	CHECK_EQ(keeps.size(), static_cast<size_t>(10));
	for (int keep : keeps) CHECK_EQ(keep, 256);
	std::vector<int> nothing;
	ScrimSmooth(nothing, 16);
	CHECK(nothing.empty());
}

}

int main()
{
	TextReadsOverTheWhitestPicture();
	TheFullStrengthIsWhatItAlwaysWas();
	TheFadeIsSmoothAndEndsAtBothSides();
	ADarkPictureNeedsNoneAndAWhiteOneAllOfIt();
	TheNeedGrowsWithTheLightOfThePicture();
	TheTextReadsOverEveryPicture();
	ABrightSpotUnderOneItemIsProtected();
	TheNeedChangesSlowlyAlongTheColumns();
	TheKeepsAndTheBandFollowTheNeed();
	TheResultIsTheSameEveryTime();
	TheEdgesOfThePictureAreHandled();
	return test::Summary("scrim");
}
