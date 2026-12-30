// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "game/worldsketch.h"
#include "game/worldwater.h"

// The land of the far view of the continuous zoom (game/worldzoom.h): the whole map as the game draws it, with its relief and its light, in
// the game's projected pixels, kept by the presenter as one texture with mipmaps (app/worldgpu.h).
// It is drawn by several threads (game/landpaint.h) while the game thread waits for them, so the game's memory does not change meanwhile,
// and as the game's own CVXTerrain::RenderRect would: some strips are compared with each map, and if they are not alike that one draws
// them all, on the game thread, on a copy of the terrain object that points at a bitmap of the mod's. The game's terrain and its cache are
// never written. The strips are tall (128 x 1024 projected pixels) and come the nearest to the camera first, within a time budget of each
// update of the game; each is shrunk to the texture's scale and handed to the presenter, which never reads the game's memory. Until the last of them is there, a sketch of the whole land (game/worldsketch.h) lies
// under it.

// The texture: w x h texels, each `scale` x `scale` projected pixels, with its top left corner at (x0, y0) of the projected space.
// `tiles` strips make it whole. id 0: no land (no match, or it cannot be drawn).
struct WorldTerrainLayout {
	uint64_t id = 0;
	int w = 0, h = 0, scale = 1;
	float x0 = 0, y0 = 0;
	int tiles = 0;
	// What moves over it (null: the water stays as the land has it).
	std::shared_ptr<const WorldWater> water;
	// What to show where its strips are not there yet (null: nothing, or all are drawn).
	std::shared_ptr<const LandSketch> sketch;
};

// A strip of the texture at (x, y), w x h texels, as A1R5G5B5 (DXGI's B5G5R5A1): the top bit is set where there is land.
struct WorldTerrainTile {
	uint64_t layout = 0;
	int x = 0, y = 0, w = 0, h = 0;
	std::vector<uint16_t> texels;
	// How much water it shows, for the texture of it (game/worldwater.h); empty: none.
	int waterX = 0, waterY = 0, waterW = 0, waterH = 0;
	std::vector<uint8_t> water;
};

// The land near the camera at 1:1, from z = kWorldNearFromZ on (below it the far land is as sharp when it is kept at 1:2 or better): the
// same strips, kept by the presenter in an array of kWorldNearSlots of them (texels as for WorldTerrainTile). The game thread decides which slot holds which strip, so the scene names the slots to draw.
constexpr int kWorldNearW = 128, kWorldNearH = 1024, kWorldNearSlots = 256;
// Whole from kWorldNearWholeZ on.
constexpr float kWorldNearFromZ = 0.47f, kWorldNearWholeZ = 0.52f;
struct WorldNearPiece {
	uint64_t serial = 0, build = 0;
	int slot = 0;
	std::vector<uint16_t> texels;
	// At 1:kWaterNearScale; empty: none.
	std::vector<uint8_t> water;
};
// A strip to draw: its slot and its top left corner in the projected space.
struct WorldNearRef {
	int slot = 0;
	float x = 0, y = 0;
	// When it was drawn (WorldCamNow's clock).
	int64_t made = 0;
};
// How many strips there are over the part of the land the camera shows, and how many of them are there.
struct WorldNearCount {
	int there = 0, needed = 0;
};

// Render thread: the largest side of a texture and the bytes of a texel the presenter keeps the land with (0: it cannot), and what the
// texture may take of the card's memory with its mips. With another budget the land is drawn again, at the scale that fits it.
void WorldTerrainSetPresenter(int maxSide, int bytesPerTexel, size_t budget);
// Game thread, with each update of a match in which the far view may be on: draws strips for up to `budgetMs`, the nearest to the
// projected point (cx, cy) first. `bounds` are the map's projected bounds (left, top, right, bottom, exclusive).
void WorldTerrainStep(const int bounds[4], float cx, float cy, double budgetMs);
// Game thread: the match is over; the land is dropped.
void WorldTerrainForget();
// Game thread: the match goes and is loaded again at another moment. A land drawn whole stays for it, if its map has the same one.
void WorldTerrainLetGo();
// Game thread: the frames of the water the game is at.
WorldWaterNow WorldTerrainWaterNow();
// Game thread: every strip of the land is drawn and the presenter has taken them all.
bool WorldTerrainWhole();
// Game thread, with each scene while the camera may show the land at 1:1: the strips over `view` (projected left, top, right, bottom)
// that are in the presenter's array for the scene `serial`, drawing those missing, the nearest to its centre first, for up to
// `budgetMs` (one at least). Only once the far land's layout is known.
// True when every strip over `view` is there; `count` is of those over `shown`, a part of it.
bool WorldTerrainNear(const float view[4], const float shown[4], uint64_t serial, double budgetMs, std::vector<WorldNearRef> &out, WorldNearCount &count);
// Render thread: the strips drawn for the scenes up to `upTo`, in order.
void WorldTerrainTakeNear(uint64_t upTo, std::vector<WorldNearPiece> &out);
// Render thread: the array was made (again) and is empty.
void WorldTerrainNearMade();
// Render thread: the texture to keep, and up to `most` of the strips drawn for it since the last call.
WorldTerrainLayout WorldTerrainTake(std::vector<WorldTerrainTile> &out, size_t most);
