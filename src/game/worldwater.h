// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// The water of the continuous zoom, which moves. The land (game/worldterrain.h) is drawn once, with the first frame of the game's two
// waters. With each strip of it goes how much of each water every pixel shows, its light included, which the game itself says: the same
// strip is drawn with the shallow water red, the deep one green and the rest black. The presenter adds to the land that much of what the
// frame of now differs from the first one, so where it does not know better the water stays as the land has it. The foam of the shores is
// not in the land: each square of 64 x 64 units with some has its own quad, through the game's mask of it for the frame.

// The frames of a water (or the foam), one under another: RGB555 with the top bit set. A pixel of the projected space shows the texel at
// its own x and its row of the flat land, both wrapped.
struct WorldWaterPattern {
	int w = 0, h = 0, frames = 0;
	std::vector<uint16_t> texels;
};

// The foam of a square: its projected top left, its masks (of its group of 32: 16 for each parity of its row; `deep` counts from the
// first group, kNoDeepWater without any deep water over it), its light in hundredths and how many rows of pixels it has.
struct WorldFoam {
	float x = 0, y = 0;
	uint8_t mask = 0, deep = 0, light = 100, rows = 46;
};
static_assert(sizeof(WorldFoam) == 12, "the presenter reads 12 bytes an instance");
constexpr uint8_t kNoDeepWater = 255;

// The game's masks, 32 groups of 16 (one for each set of corners): a byte a pixel, 255 all. The foam's frames are the pairs of groups from
// kFoamFirstGroup on.
constexpr int kWaterMaskW = 64, kWaterMaskH = 46, kWaterMasks = 512, kFoamFirstGroup = 4, kFoamFrames = 14;
// The strips near the camera have what they show of the water at 1:2, two bytes a texel (shallow, deep).
constexpr int kWaterNearScale = 2;

struct WorldWater {
	WorldWaterPattern shallow, deep, foam;
	std::vector<uint8_t> masks;
	std::vector<WorldFoam> shores;
	// The texture of how much water the far land shows: w x h texels, each `scale` x `scale` projected pixels.
	int w = 0, h = 0, scale = 0;
};

// What moves now: the frame of each.
struct WorldWaterNow {
	int shallow = 0, deep = 0, foam = 0;
};

// What the game knows of the map's squares: the type of the land at each corner of one (a square of 64 units; `cols` x `rows`), and the
// height and the light every 32 units. The right and the bottom edges of the map are not held: what is beside them is repeated.
struct WaterGrid {
	int cols = 0, rows = 0, fineCols = 0, fineRows = 0;
	std::vector<uint8_t> types, heights, lights;
};
constexpr int kShallowWater = 12, kDeepWater = 13;

// A CVQImage of one byte a code: each is four pixels of a row (`codebook` has 256 of them). False when the sizes make no sense.
bool DecodeWater(const uint8_t *codes, int stride, const uint16_t *codebook, int w, int h, int frames, WorldWaterPattern &out);
// The types at the corners of a square: its own, right, right below and below (the last ones of the map repeat).
void WaterCorners(const WaterGrid &grid, int col, int row, int corners[4]);
// The squares with foam (CVXTerrain::BlitBlock 0061f8a0 draws it where the shallow water meets land) that lie flat and no hill hides.
// `deepGroup`: the deep water's group of masks. `light`: how bright each of the 32 levels of light is, in hundredths.
void FindShores(const WaterGrid &grid, int deepGroup, const uint8_t light[32], std::vector<WorldFoam> &out);
// Whether the strip of the projected space (x, y, w, h) may show water.
bool WaterInStrip(const WaterGrid &grid, int x, int y, int w, int h);
// How much water a strip shows, from its picture with the waters red and green (`none` where the game drew nothing), at 1:s, two bytes a
// texel. False, and nothing, when it shows none.
bool ShrinkWater(const uint16_t *pixels, int w, int h, int s, uint16_t none, std::vector<uint8_t> &out);

// How far from the game's own picture of a strip at a frame the land as it stands is, and the land with the water moved as the presenter
// does: the mean difference of a channel (of 31) over the pixels with water.
struct WaterCheck {
	int pixels = 0;
	double still = 0, moved = 0;
};
WaterCheck CheckWater(const uint16_t *land, const uint16_t *water, const uint16_t *real, int w, int h, int x, int y, uint16_t none,
	const WorldWaterPattern &shallow, const WorldWaterPattern &deep, int frame);
