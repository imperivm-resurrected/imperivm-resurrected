// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "check.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "ui/brandtint.h"

using namespace ui;

namespace {

uint32_t Bgra(int a, int r, int g, int b)
{
	return static_cast<uint32_t>(a) << 24 | static_cast<uint32_t>(r) << 16 | static_cast<uint32_t>(g) << 8 | static_cast<uint32_t>(b);
}

int R(uint32_t p) { return (p >> 16) & 0xff; }
int G(uint32_t p) { return (p >> 8) & 0xff; }
int B(uint32_t p) { return p & 0xff; }

// Hue in degrees and HSL saturation of a pixel, worked out apart from the code under test.
void HueSat(uint32_t p, double &hue, double &sat)
{
	const double r = R(p) / 255.0, g = G(p) / 255.0, b = B(p) / 255.0;
	const double mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn, l = (mx + mn) / 2;
	hue = sat = 0;
	if (d <= 0) return;
	sat = d / (1 - std::fabs(2 * l - 1));
	if (mx == r) hue = 60 * std::fmod((g - b) / d + 6, 6);
	else if (mx == g) hue = 60 * ((b - r) / d + 2);
	else hue = 60 * ((r - g) / d + 4);
}

double HueGap(double a, double b)
{
	return std::fabs(std::fmod(a - b + 540, 360) - 180);
}

// A pixel of the art's red at three depths (the crown's lit, mid and shaded red), and neutral ones: the bust's marble and the white lettering.
const uint32_t kReds[] = {Bgra(255, 0xc4, 0x16, 0x1c), Bgra(255, 0xe0, 0x30, 0x34), Bgra(255, 0x7a, 0x0c, 0x10), Bgra(255, 0xa0, 0x12, 0x14)};
const uint32_t kNeutrals[] = {Bgra(255, 255, 255, 255), Bgra(255, 0, 0, 0), Bgra(255, 128, 128, 128), Bgra(255, 0xea, 0xe6, 0xdc), Bgra(255, 0xb4, 0xa8, 0x98),
	Bgra(255, 0x5a, 0x50, 0x48)};

struct Accent {
	const char *name;
	uint32_t rgb;
};
const Accent kAccents[] = {{"bronze", 0xc9a05a}, {"gold", 0xd4af37}, {"blue", 0x3a6fd8}, {"green", 0x3fa34d}, {"purple", 0x8a4fd0}, {"cyan", 0x20b0c0},
	{"orange", 0xe07020}, {"pink", 0xe05a9a}};

uint32_t g_seed = 12345;
uint32_t Rand()
{
	g_seed = g_seed * 1664525u + 1013904223u;
	return g_seed >> 8;
}

}

int main()
{
	// The brand's own red is the identity: the same pixels, bit for bit.
	{
		const BrandTint same = MakeBrandTint(kBrandRed);
		CHECK(same.identity);
		Picture pic;
		pic.w = 64;
		pic.h = 64;
		for (int i = 0; i < 64 * 64; i++) pic.px.push_back(Bgra(Rand() & 0xff, Rand() & 0xff, Rand() & 0xff, Rand() & 0xff));
		const std::vector<uint32_t> before = pic.px;
		TintBrandArt(pic, kBrandRed);
		CHECK(pic.px == before);
		for (uint32_t p : kReds) CHECK_EQ(TintBrandPixel(p, same), p);
		// What the DLL ships as the default `red` and the brand's red are one colour (core/palette.h: X(red, 0xc4, 0x16, 0x1c)).
		CHECK_EQ(kBrandRed, 0xc4161cu);
		// The tint worked out for a colour a step away from it is a small move, not a jump.
		const BrandTint close = MakeBrandTint(0xc4161d);
		CHECK(!close.identity);
		for (uint32_t p : kReds) {
			const uint32_t q = TintBrandPixel(p, close);
			CHECK(std::abs(R(q) - R(p)) <= 2 && std::abs(G(q) - G(p)) <= 2 && std::abs(B(q) - B(p)) <= 2);
		}
	}

	// Neutral pixels stay as they are, for every accent, and so does the alpha of every pixel.
	for (const Accent &a : kAccents) {
		const BrandTint t = MakeBrandTint(a.rgb);
		CHECK(!t.identity);
		for (uint32_t p : kNeutrals) CHECK_EQ(TintBrandPixel(p, t), p);
		for (int alpha : {0, 1, 100, 254, 255}) {
			const uint32_t red = Bgra(alpha, 0xc4, 0x16, 0x1c);
			CHECK_EQ(TintBrandPixel(red, t) >> 24, static_cast<uint32_t>(alpha));
		}
	}

	// The red takes the accent's hue, within a few degrees, and a saturation in proportion.
	for (const Accent &a : kAccents) {
		const BrandTint t = MakeBrandTint(a.rgb);
		double ah, as;
		HueSat(Bgra(255, (a.rgb >> 16) & 0xff, (a.rgb >> 8) & 0xff, a.rgb & 0xff), ah, as);
		for (uint32_t p : kReds) {
			const uint32_t q = TintBrandPixel(p, t);
			double ph, ps, qh, qs;
			HueSat(p, ph, ps);
			HueSat(q, qh, qs);
			// A pixel keeps its offset from the brand red's hue (the texture), so the gap to the accent is that offset, a few degrees at most.
			CHECK(HueGap(qh, ah) <= 8.0);
			// Lightness is kept, up to the rounding of 8 bits.
			const double lp = (std::max({R(p), G(p), B(p)}) + std::min({R(p), G(p), B(p)})) / 2.0;
			const double lq = (std::max({R(q), G(q), B(q)}) + std::min({R(q), G(q), B(q)})) / 2.0;
			CHECK(std::fabs(lp - lq) <= 2.0);
		}
		// The brand red itself, in the middle of the window, lands within 2 degrees.
		double qh, qs;
		HueSat(TintBrandPixel(kReds[0], t), qh, qs);
		CHECK(HueGap(qh, ah) <= 2.0);
	}

	// A grey or white accent has no hue: the red goes grey and keeps its lightness.
	for (uint32_t grey : {0x808080u, 0xffffffu, 0x000000u, 0xd0d0d0u}) {
		const BrandTint t = MakeBrandTint(grey);
		for (uint32_t p : kReds) {
			const uint32_t q = TintBrandPixel(p, t);
			CHECK(std::abs(R(q) - G(q)) <= 1 && std::abs(G(q) - B(q)) <= 1);
		}
	}

	// A pale tint of the red (the edge where the crown meets the bust) moves less than the red does, and never out of the picture's colours.
	{
		const BrandTint t = MakeBrandTint(0x3a6fd8);
		const uint32_t pink = Bgra(255, 0xd8, 0xa0, 0xa0);
		const uint32_t q = TintBrandPixel(pink, t);
		CHECK(q != pink);
		CHECK(B(q) > R(q));
	}

	// The weight: 1 on the brand red, 0 on the neutrals and on the bust's warm hues, in between on the edges.
	CHECK(BrandRedWeight(0xc4, 0x16, 0x1c) > 0.99f);
	for (uint32_t p : kNeutrals) CHECK(BrandRedWeight(R(p), G(p), B(p)) == 0.0f);
	CHECK(BrandRedWeight(0xb0, 0x90, 0x70) == 0.0f);

	// Property: any pixel, any accent: no overflow, alpha kept, and a pixel that is not near the red does not move at all.
	for (int i = 0; i < 200000; i++) {
		const uint32_t accent = Rand() & 0xffffff;
		const BrandTint t = MakeBrandTint(accent);
		const uint32_t p = Bgra(Rand() & 0xff, Rand() & 0xff, Rand() & 0xff, Rand() & 0xff);
		const uint32_t q = TintBrandPixel(p, t);
		CHECK_EQ(q >> 24, p >> 24);
		const float w = BrandRedWeight(R(p), G(p), B(p));
		CHECK(w >= 0.0f && w <= 1.0f && w == w);
		if (w == 0.0f) CHECK_EQ(q, p);
		if (t.identity) CHECK_EQ(q, p);
		// A tinted pixel still keeps its lightness, within the rounding.
		const double lp = (std::max({R(p), G(p), B(p)}) + std::min({R(p), G(p), B(p)})) / 2.0;
		const double lq = (std::max({R(q), G(q), B(q)}) + std::min({R(q), G(q), B(q)})) / 2.0;
		if (w == 1.0f) CHECK(std::fabs(lp - lq) <= 2.0);
	}

	return test::Summary("brandtint");
}
