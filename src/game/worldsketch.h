// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

#include "game/worldwater.h"

// A sketch of the whole land of the far view, shown where the game has not drawn it yet (game/worldterrain.h): its relief, its light and
// the mean colour of each type of land, worked out from the map's grids in a moment. Small: a texel is `scale` x `scale` projected pixels.
struct LandSketch {
	int w = 0, h = 0, scale = 0;
	// RGB555 with the top bit set where there is land.
	std::vector<uint16_t> texels;
};

// How far the sketch is from the land the game drew, where it did: the mean difference of a channel (of 31), over how many texels, and how
// many types of land took their colour from it.
struct LandSketchCheck {
	int texels = 0, learned = 0;
	double off = 0;
};

// The sketch with its top left at (x0, y0) of the projected space; `out` comes with its size and, in its texels, the land already drawn (0:
// none), which stays as it is and gives the types their colours. `means` are those of the types not seen in it, RGB555 at the usual light.
LandSketchCheck SketchLand(const WaterGrid &grid, int x0, int y0, const uint16_t means[256], LandSketch &out);
