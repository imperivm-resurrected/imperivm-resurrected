// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

// What the local player has explored, for the far view of the continuous zoom (game/worldzoom.h): a grid over the map's projected bounds,
// `cell` projected pixels a cell, 255 where the ground under the cell's centre is explored (CVXExploration::IsExplored) and 0 where it is
// not. It is read on the game thread a few rows with each update of the match, all of it over and over, and handed over whole each time.
struct WorldFogGrid {
	uint64_t id = 0;
	int cols = 0, rows = 0;
	float x0 = 0, y0 = 0, cell = 1;
	std::vector<uint8_t> explored;
};

// Game thread, with each update of a match in which the far view may be on. `bounds` are the map's projected bounds (left, top, right,
// bottom, exclusive). Without `farView` a new pass waits a few seconds after the last one.
void WorldFogStep(const int bounds[4], bool farView);
// Game thread: whether the match shades what the local player has not explored (true when that cannot be read): the far view then shows
// nothing where it has no grid.
bool WorldFogShaded();
// Game thread: the grid read last whole, or null when the whole map counts as explored (the match does not shade what is unexplored, or
// the grid is not read yet).
std::shared_ptr<const WorldFogGrid> WorldFogExplored();
// Game thread: the match is over.
void WorldFogForget();
