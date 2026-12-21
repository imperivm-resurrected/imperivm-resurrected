// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// The pictures of the objects of the continuous zoom's world (game/worldobjects.h), kept on the card in the game's own terms: each cell of
// a sheet (a CRLE of a CVXRLEImage) once, whoever it is drawn for, as palette indices, as a mask or as RGB555 pixels, trimmed to what it
// shows. Its colours come from a texture of palettes, a row for each palette with the tint it is drawn with (the owner's shades, the light
// of what is selected, the greys of a veteran), which the game's own CPaletteShaderCache::ComputePalette makes.
//
// A cell is loaded once and kept for the whole match: all the sheets of every entity met are asked for ahead (WorldSpritesPreload), so a
// picture is there before it is drawn. The game thread copies the cell's packed rows out of the game's memory; a thread of this file
// unpacks and places them; the presenter puts them on the card and says so, and only then does a scene draw with them. Nothing is thrown
// out while there is room; without it, the page of the atlas no scene has drawn from for the longest is emptied.

// The atlas: pages of kWorldAtlasSide texels a side, a byte each, in up to kWorldAtlasArrays texture arrays of kWorldAtlasArrayPages pages.
constexpr int kWorldAtlasSide = 2048;
constexpr int kWorldAtlasArrayPages = 32;
constexpr int kWorldAtlasArrays = 6;
constexpr int kWorldAtlasPages = kWorldAtlasArrayPages * kWorldAtlasArrays;
// The palettes: rows of 256 colours.
constexpr int kWorldPaletteRows = 4096;
constexpr int kWorldPaletteUnreadable = -2;

// What a cell's texels are: a palette index (or an opacity) a byte, with `clear` where it shows nothing; a bit a pixel, eight to a byte,
// the lowest first; or two bytes a pixel, the low one first: RGB555, its top bit set where it shows something.
enum : uint8_t { kWorldTexelsIndexed = 0, kWorldTexelsMask = 1, kWorldTexelsRgb = 2 };

// Where a cell is: its page and top left texel, the part of it that shows (w x h pixels, at (dx, dy) of the cell; w 0: nothing does).
struct WorldAtlasCell {
	int16_t dx = 0, dy = 0, w = 0, h = 0;
	uint16_t page = 0, x = 0, y = 0;
	uint8_t texels = kWorldTexelsIndexed, clear = 0;
};

// A cell of the game: its CRLE, and the CRLE's data as it was read (another one there is another picture).
struct WorldSpriteKey {
	const void *rle = nullptr, *data = nullptr;
};

// The tint a layer is drawn with: the first 0x18 bytes of the game's CPaletteShaderKey (a byte for the kind of each effect, their
// parameters and how many there are).
struct WorldTint {
	uint32_t kinds = 0;
	int32_t params[4] = {};
	int32_t count = 0;
};

// A cell unpacked, for the card.
struct WorldSpriteBlob {
	uint32_t id = 0, generation = 0;
	// 1 to upload or uploaded, 0 there was no room for it, -1 it cannot be drawn.
	int result = 1;
	WorldAtlasCell cell;
	std::vector<uint8_t> texels;
};
struct WorldPaletteBlob {
	int row = 0;
	uint32_t bgra[256] = {};
};
struct WorldSpriteUploads {
	// Changes when every picture is dropped: what the card holds is then nobody's.
	uint64_t epoch = 0;
	std::vector<WorldSpriteBlob> blobs;
	std::vector<WorldPaletteBlob> palettes;
};

struct WorldSpritesStats {
	int asked = 0, loaded = 0, unsupported = 0, noRoom = 0, pagesFreed = 0;
	int cells = 0, pages = 0, palettes = 0;
	size_t toPreload = 0, waitingBytes = 0;
	int64_t copyTicks = 0;
};

// Game thread: a scene begins; `game` is the match (the players' shades are read from it). What the presenter has uploaded is known from
// here on.
void WorldSpritesBeginFrame(const void *game);
// Game thread: 1 with the cell's place, 0 while it is not on the card (with `want` it is asked for, ahead of everything), -1 when it
// cannot be drawn.
int WorldSpritesCell(const WorldSpriteKey &key, bool want, WorldAtlasCell &cell);
// Game thread: the row of `palette` (a CPalette) with `tint`; `shades` for a sheet that takes its owner's shades. -1
// while every row is in use, kWorldPaletteUnreadable when it cannot be read.
int WorldSpritesPalette(const void *palette, const WorldTint &tint, bool shades);
// Game thread: these cells will be needed; `first` before those asked for already.
void WorldSpritesPreload(const std::vector<WorldSpriteKey> &keys, bool first);
// Game thread: copies cells asked for ahead, for up to `ms`.
void WorldSpritesPreloadStep(double ms);
// Game thread: the match is over or another map is loaded.
void WorldSpritesForget();
// Any thread: changes when every picture is dropped.
uint64_t WorldSpritesEpoch();
// Game thread: what was done since the last call.
WorldSpritesStats WorldSpritesTakeStats();

// Render thread: how many pages the card can hold (0: none, until it is known or when the atlas cannot be made).
void WorldSpritesSetRoom(int pages);
// Render thread: the cells to upload (about `most` bytes) and every palette made; then what became of them.
void WorldSpritesTake(size_t most, WorldSpriteUploads &out);
void WorldSpritesUploaded(WorldSpriteUploads &done);
