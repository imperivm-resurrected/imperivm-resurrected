// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

#include "ui/brandart.h"

namespace ui {

// Moves the brand red of the brand's art (isotype.png, logotype-light.png) to the hue of a theme's accent, so a theme that gives only an accent gets a
// logo that goes with it. It knows nothing of files or the game: pixels in, pixels out. Where the pixels come from stays in the loaders, so a vector
// original of the logo, rasterized with ui/ornaments.cpp, can take the place of the PNGs without changing this.
//
// A pixel moves by how close its hue is to the brand red's and how saturated it is, so the marble bust and the white lettering (low saturation, warm
// hue) do not move. A moving pixel keeps its lightness (HSL) and its distance in hue from the brand red, takes the accent's hue, and has its saturation
// scaled by the accent's over the brand red's. The alpha is never touched.

// The brand red of the art, as 0xRRGGBB: the default `red` of core/palette.h.
inline constexpr uint32_t kBrandRed = 0xc4161c;

// What an accent does to a pixel, worked out once.
struct BrandTint {
	// True when the accent is the brand red: nothing moves.
	bool identity = true;
	// Degrees added to the hue, and the factor of the saturation.
	float hueShift = 0.0f, satScale = 1.0f;
};

BrandTint MakeBrandTint(uint32_t accentRgb);

// 0 (stays as it is) to 1 (fully the brand red) for a colour, 8 bits a channel. Exposed for the tests and the mockups.
float BrandRedWeight(int r, int g, int b);

// One straight BGRA pixel (alpha in the top byte, kept).
uint32_t TintBrandPixel(uint32_t bgra, const BrandTint &tint);

// Every pixel of a picture. Does nothing for the brand red itself.
void TintBrandArt(Picture &pic, uint32_t accentRgb);

}
