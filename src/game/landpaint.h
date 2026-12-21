// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// The game's CVXTerrain::RenderRect 00621e60 and ProjectToCache 006217f0 written again so that several threads can draw the land at once:
// theirs draw into one bitmap through the game's heap and device contexts. The land lies flat first, block by block, as the game's own
// BlitBlock draws it (it writes nothing but its block, so it can be called from any thread), and is then raised by its height and lit.
// Pixel for pixel what the game draws (game/worldterrain.cpp checks it with each map).

// The map's heights and lights: a byte every 32 units, rows of `row` dwords, as the game holds them.
struct LandGrid {
	const uint8_t *bytes = nullptr;
	int row = 0;
	int At(int col, int line) const { return bytes[static_cast<ptrdiff_t>(row) * 4 * line + col]; }
};

struct LandSource {
	LandGrid heights, lights;
	// The game's tables of the light: the red of a pixel by its 32 levels, and its green and blue.
	const uint16_t *red = nullptr, *greenBlue = nullptr;
	// Draws the flat block of w x rows pixels at (x, y) of the ground, within one square of 64 units, to `to`, whose rows are kLandFlatW apart.
	void (*block)(void *with, uint16_t *to, int x, int y, int w, int rows) = nullptr;
	void *with = nullptr;
};

constexpr int kLandFlatW = 32;
// The rows of flat land that `h` rows of the projected space need at most: `flat` below has kLandFlatW pixels a row.
constexpr int LandFlatRows(int h) { return (((h * 0x16a) >> 8) + 32 + 0x1a0) * 0xb5 / 256 + 4; }

// The projected pixels `rect` (inclusive) of the land, those in the w x h ones from (x, y), to `out` (w a row). What the land does not
// reach is left as it is. False, and nothing drawn, above the map.
bool PaintLand(const LandSource &land, const int rect[4], int x, int y, int w, int h, uint16_t *flat, uint16_t *out);

// Pixels (`pitch` a row, `none` where nothing was drawn) shrunk to w x h texels of s x s: each the mean of those drawn, with the top bit
// set, when at least half were, else 0.
void ShrinkLand(const uint16_t *pixels, int pitch, int s, uint16_t none, uint16_t *to, int w, int h);
