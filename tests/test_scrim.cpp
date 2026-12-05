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

void TheScrimFadesOutAndKeepsAnyPixelBelowTheWhite()
{
	const uint32_t shade = PixelOf(pal::bg);
	CHECK_EQ(ScrimStrength(0, 100, 50), 256);
	CHECK_EQ(ScrimStrength(99, 100, 50), 256);
	CHECK_EQ(ScrimStrength(100, 100, 50), 256);
	CHECK_EQ(ScrimStrength(125, 100, 50), 128);
	CHECK_EQ(ScrimStrength(150, 100, 50), 0);
	CHECK_EQ(ScrimStrength(1000, 100, 50), 0);
	CHECK_EQ(ScrimStrength(120, 100, 0), 0);
	// No strength leaves the picture as it is; a dark picture only gets darker, never lighter than it was.
	CHECK_EQ(ScrimPixel(0x8a7d6b, shade, 0), 0x8a7d6bu);
	for (uint32_t px : {0x000000u, 0x303030u, 0x8a7d6bu, 0xffffffu}) {
		for (int strength : {64, 128, 256}) CHECK(Luminance(ScrimPixel(px, shade, strength)) <= std::max(Luminance(px), Luminance(shade)) + 1e-9);
	}
	// More strength, darker.
	CHECK(Luminance(ScrimPixel(0xffffff, shade, 256)) < Luminance(ScrimPixel(0xffffff, shade, 128)));
}

}

int main()
{
	TextReadsOverTheWhitestPicture();
	TheScrimFadesOutAndKeepsAnyPixelBelowTheWhite();
	return test::Summary("scrim");
}
