// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "core/rlesprite.h"
#include "mods/pak.h"

// The game's pictures for the mod's own screens, read from the player's files off the threads of the game and the screens: the game's
// own file system is not for other threads.
struct GameFile {
	FILE *f = nullptr;
	explicit GameFile(const std::string &path) { if (fopen_s(&f, path.c_str(), "rb") != 0) f = nullptr; }
	~GameFile() { if (f) fclose(f); }
	GameFile(const GameFile &) = delete;
	GameFile &operator=(const GameFile &) = delete;
	bool Read(uint32_t offset, uint32_t size, std::vector<uint8_t> &out);
};

// The entry whose path ends in `name` ("Units\\Hen\\idle.rle.mmp"), without regard to case; null without one.
const PakEntry *FindGameFile(const std::vector<PakEntry> &entries, const std::string &name);
// A picture of a sheet read whole in `file`; `pixels` is rle.mmp.
bool ReadSpriteCell(const SpriteCell &cell, const std::vector<uint8_t> &file, GameFile &pixels, SpritePixels &out);
