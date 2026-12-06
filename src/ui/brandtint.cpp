// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/brandtint.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ui {
namespace {

// All the maintainer's knobs of the tint, measured on mod/brand/isotype.png and logotype-light.png (docs/mockups/theme-tint/README.md).
// The red is at hue -5..+5 degrees (the logotype's red lettering is -10..+5); the bust's marble and the white letters are at +20..+45, up to 58 of
// chroma (max - min of the channels), so a hue window that ends at +22 leaves them alone.
constexpr float kFullHue = 8.0f;   // degrees from the brand red's hue that move completely
constexpr float kEdgeHue = 22.0f;  // degrees from it where the move reaches zero; smooth in between
// A pixel with less chroma than this stays: grey, white and the near-black parts of the red have no colour to move, and their hue is noise.
constexpr float kFullChroma = 64.0f;  // chroma (of 255) from which a pixel moves completely
constexpr float kNoChroma = 24.0f;    // chroma at and below which it does not move at all

struct Hsl {
	float h, s, l;  // degrees 0..360, 0..1, 0..1
};

Hsl ToHsl(float r, float g, float b)
{
	const float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b)), d = mx - mn, l = (mx + mn) / 2.0f;
	Hsl o = {0.0f, 0.0f, l};
	if (d <= 0.0f) return o;
	o.s = d / (1.0f - std::fabs(2.0f * l - 1.0f));
	if (mx == r) o.h = std::fmod((g - b) / d + 6.0f, 6.0f);
	else if (mx == g) o.h = (b - r) / d + 2.0f;
	else o.h = (r - g) / d + 4.0f;
	o.h *= 60.0f;
	return o;
}

float Channel(float n, float h, float a, float l)
{
	const float k = std::fmod(n + h / 30.0f, 12.0f);
	return l - a * std::max(-1.0f, std::min(std::min(k - 3.0f, 9.0f - k), 1.0f));
}

void FromHsl(const Hsl &c, float &r, float &g, float &b)
{
	const float a = c.s * std::min(c.l, 1.0f - c.l);
	r = Channel(0.0f, c.h, a, c.l);
	g = Channel(8.0f, c.h, a, c.l);
	b = Channel(4.0f, c.h, a, c.l);
}

// Degrees to the nearest way round, -180..180.
float HueDistance(float from, float to)
{
	float d = std::fmod(to - from + 540.0f, 360.0f) - 180.0f;
	return d;
}

float Smooth(float t)
{
	t = std::max(0.0f, std::min(1.0f, t));
	return t * t * (3.0f - 2.0f * t);
}

Hsl HslOf(uint32_t rgb)
{
	return ToHsl(static_cast<float>((rgb >> 16) & 0xff) / 255.0f, static_cast<float>((rgb >> 8) & 0xff) / 255.0f, static_cast<float>(rgb & 0xff) / 255.0f);
}

uint8_t Byte(float v)
{
	return static_cast<uint8_t>(std::max(0.0f, std::min(255.0f, v * 255.0f + 0.5f)));
}

}

BrandTint MakeBrandTint(uint32_t accentRgb)
{
	BrandTint t;
	accentRgb &= 0xffffff;
	if (accentRgb == kBrandRed) return t;
	const Hsl brand = HslOf(kBrandRed), accent = HslOf(accentRgb);
	t.identity = false;
	// A grey accent has no hue: the hue stays and the saturation goes to nothing, which makes the logo grey.
	t.hueShift = accent.s > 0.0f ? HueDistance(brand.h, accent.h) : 0.0f;
	t.satScale = accent.s / brand.s;
	return t;
}

float BrandRedWeight(int r, int g, int b)
{
	const float mx = static_cast<float>(std::max(r, std::max(g, b))), mn = static_cast<float>(std::min(r, std::min(g, b)));
	const float chroma = Smooth((mx - mn - kNoChroma) / (kFullChroma - kNoChroma));
	if (chroma <= 0.0f) return 0.0f;
	const Hsl brand = HslOf(kBrandRed), px = ToHsl(r / 255.0f, g / 255.0f, b / 255.0f);
	const float away = std::fabs(HueDistance(brand.h, px.h));
	return chroma * (1.0f - Smooth((away - kFullHue) / (kEdgeHue - kFullHue)));
}

uint32_t TintBrandPixel(uint32_t bgra, const BrandTint &tint)
{
	if (tint.identity) return bgra;
	const int r = (bgra >> 16) & 0xff, g = (bgra >> 8) & 0xff, b = bgra & 0xff;
	const float w = BrandRedWeight(r, g, b);
	if (w <= 0.0f) return bgra;
	Hsl c = ToHsl(r / 255.0f, g / 255.0f, b / 255.0f);
	c.h = std::fmod(c.h + tint.hueShift + 720.0f, 360.0f);
	c.s = std::max(0.0f, std::min(1.0f, c.s * tint.satScale));
	float nr, ng, nb;
	FromHsl(c, nr, ng, nb);
	const float keep = 1.0f - w;
	const uint32_t or_ = Byte(nr * w + (r / 255.0f) * keep), og = Byte(ng * w + (g / 255.0f) * keep), ob = Byte(nb * w + (b / 255.0f) * keep);
	return (bgra & 0xff000000u) | or_ << 16 | og << 8 | ob;
}

void TintBrandArt(Picture &pic, uint32_t accentRgb)
{
	const BrandTint tint = MakeBrandTint(accentRgb);
	if (tint.identity) return;
	for (uint32_t &px : pic.px) px = TintBrandPixel(px, tint);
}

}
