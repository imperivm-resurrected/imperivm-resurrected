// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// The game's sprite sheets (.rle and .rle.mmp files): a grid of pictures, the directions across and the frames down. Only the kinds the
// units use, with one byte per pixel, and the shadows, which are only a shape. A .rle.mmp file keeps in rle.mmp, the file of all the pixels, what a .rle has inside.
struct SpriteCell {
	int x = 0, y = 0, w = 0, h = 0;
	uint32_t size = 0;
	uint32_t offset = 0;
	bool wideRows = false;
	// The pixels are at `offset` of rle.mmp, not of the sheet's own file.
	bool outside = false;
	// Only a shape, without pixels: its index is 0 where there is something.
	bool mask = false;
	bool Empty() const { return w <= 0 || h <= 0; }
};

struct SpriteSheet {
	int cols = 0, rows = 0;
	// The first 64 entries of the palette are shades of the player's colour.
	bool playerColor = false;
	std::vector<SpriteCell> cells;
	// 0xRRGGBB.
	std::vector<uint32_t> palette;
};

struct SpritePixels {
	int w = 0, h = 0;
	// The palette entry of each pixel, or -1 where there is nothing.
	std::vector<int16_t> index;
};

bool ParseSpriteSheet(const uint8_t *data, size_t size, SpriteSheet &out);
// `data` is the cell's own block: its `size` bytes from its `offset`.
bool DecodeSprite(const SpriteCell &cell, const uint8_t *data, size_t size, SpritePixels &out);
// 0xRRGGBB of a palette entry, for a player of colour `player`.
uint32_t SpriteColor(const SpriteSheet &sheet, int index, uint32_t player);
