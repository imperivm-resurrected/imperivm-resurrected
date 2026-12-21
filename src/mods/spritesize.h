// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

// What "an odd sprite" means for the diagnostics of the sprites (mods/spritediag.cpp, game/matchdiag.cpp). tools/scan-sprites.js uses the same numbers.
inline constexpr int kSpriteBigSide = 400;
inline constexpr int kSpriteMaxAspect = 12;
inline constexpr int kSpriteMaxSide = 16384;

// A size the engine could really have read from a sprite (the diagnostic reads it from memory it does not own).
bool SpriteSizeReadable(int w, int h);
// A side longer than kSpriteBigSide.
bool SpriteIsBig(int w, int h);
// The longer side more than kSpriteMaxAspect times the shorter one.
bool SpriteIsThin(int w, int h);
// What the cells of a sprite descriptor (IMGRLE, see sdk/graphics.md) are, read from the RLE2 headers only, never the pixels. `read` copies n bytes from `at`
// and says whether it could. A file that does not start with IMGRLE is not a descriptor (descriptor stays false).
struct SpriteScan {
	bool descriptor = false;
	const char *damaged = nullptr; // why the cells cannot be walked to the end, or null
	unsigned cells = 0, big = 0, thin = 0, mismatch = 0;
	int bigW = 0, bigH = 0, thinW = 0, thinH = 0; // the largest big cell, the most elongated thin one
};
SpriteScan SpriteScanDescriptor(const std::function<bool(uint64_t at, void *out, size_t n)> &read, uint64_t size);
// "buildings/x/layer1.rle.mmp" -> "buildings/x" (lowercase, "/" only).
std::string SpriteFolder(const std::string &path);
// The folder of an entity file, the same way: "Buildings/X/X.ent.xml" -> "buildings/x".
std::string SpriteEntityFolder(const std::string &entityFile);
