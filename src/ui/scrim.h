// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// The scrim: the dark layer that keeps the text painted straight on a theme's picture legible, whatever the picture is. It stands behind the main
// menu's column (when a theme's backdrop is under it) and behind the header of the full screens (title, tabs, caption line), and nowhere else:
// the text on a card has the card's own fill. It never touches the brand's own backdrop, which is dark already, so the default look is the same.
//
// What it guarantees (tests/test_scrim.cpp): over the worst picture, a white one, the text colours of the default look keep a WCAG contrast ratio
// of at least 4.5:1 (the 3:1 of large text and marks for the red accent). Contrast is (L1 + 0.05) / (L2 + 0.05), L the relative luminance of
// each colour, L1 the lighter. With the shade at L = 0.006 (pal::bg) and a white picture (L = 1), the share of the shade must put the picture at
// L <= 0.074 for the dimmest text (pal::caption, L = 0.33): 86 % does it, with 4.6.
namespace ui {

// The share of the picture that the shade replaces where the scrim is at full strength. The maintainer's taste call: the lower, the more of the
// picture shows and the less the dimmest text reads over a light one.
constexpr int kScrimPercent = 86;
// How far the scrim's edge takes to fade out, in pixels of a 1080p screen (they scale with it): the menu's column fades to the right, the header
// of the full screens downwards.
constexpr int kScrimFadeMenu = 160, kScrimFadeHeader = 48;

// The strength, 0 to 256, at `pos` pixels from the screen's edge: full up to `solid`, then falling in a straight line to nothing over `fade`.
constexpr int ScrimStrength(int pos, int solid, int fade)
{
	return pos < solid ? 256 : fade <= 0 || pos >= solid + fade ? 0 : 256 - 256 * (pos - solid) / fade;
}

// `px` (0x00RRGGBB) taken toward `shade` by kScrimPercent at the given strength (256: all of it).
constexpr uint32_t ScrimPixel(uint32_t px, uint32_t shade, int strength)
{
	const uint32_t keep = 256 - static_cast<uint32_t>(256 * kScrimPercent / 100 * strength / 256);
	const uint32_t rb = ((px & 0xff00ff) * keep + (shade & 0xff00ff) * (256 - keep)) >> 8;
	const uint32_t g = ((px & 0x00ff00) * keep + (shade & 0x00ff00) * (256 - keep)) >> 8;
	return (rb & 0xff00ff) | (g & 0x00ff00);
}

}
