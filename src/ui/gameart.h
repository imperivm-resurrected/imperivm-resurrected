// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

#include "game/battlelist.h"

namespace ui {
struct Painter;
}

// The game's own painted pictures (portraits, skills, relics, buildings) as the icons of the mod's screens, read from the player's
// UI.pak and named by what they stand for: "battle", "standard", "cup"... An unknown name shows nothing.
enum class GameArtLook {
	Tile,  // upright, in a gold frame
	Faded,  // the same without its colour: not won yet, or not there
	Coin,  // round, in a gold rim
	CoinBad,  // round, in a red rim
	Cut,  // the thing alone, without background: only for the ones painted that way
	CutFaded
};
// `h`: how tall, its frame included. A coin is as wide as tall.
void DrawGameArt(ui::Painter &p, int x, int y, int h, const char *name, GameArtLook look = GameArtLook::Tile);
// Centred on a point.
void DrawGameArtAt(ui::Painter &p, int cx, int cy, int h, const char *name, GameArtLook look = GameArtLook::Tile);
int GameArtWidth(int h, GameArtLook look = GameArtLook::Tile);

// The pixels of one, premultiplied BGRA: `art` with its pure green see-through, over a light of the colour `back` (0xRRGGBB).
std::vector<uint32_t> GameArtPixels(const BattleImage &art, uint32_t back, GameArtLook look, int w, int h);

// The pictures there are, by number: null past the last one. `Back` is the colour of the light behind one.
const char *GameArtName(int i);
const char *GameArtFile(int i);
uint32_t GameArtBack(int i);
