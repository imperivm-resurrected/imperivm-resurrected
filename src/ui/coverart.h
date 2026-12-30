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

// What the mod's own covers lend to other screens: the hero of each civilization, struck on a coin, and landscapes. They are read in the
// background the first time one is wanted, and until then nothing is drawn.
enum class Landscape { Hispania, Britannia, Egypt, Germania, Carthage, Rome, Legion, Alesia };
enum class LandscapeLook {
	Whole,
	Locked,  // dark and almost without colour: not won yet
	Card,  // gone at its foot, for what is written under it
	Beside,  // the same, and dark on its right
	Hall,  // the same, and dark on its left
	Faces  // dark all over, for the names and the pictures on it, and gone at its foot
};
void DrawLandscape(ui::Painter &p, int x, int y, int w, int h, Landscape which, LandscapeLook look);

// The coin of a level of mastery (0 to 4: iron, bronze, silver, gold, and gold in a purple rim), with the hero of a civilization of the
// game by its number, or an eagle for any other (-1).
void DrawCoin(ui::Painter &p, int x, int y, int size, int race, int level, bool locked = false);

// The pixels of both, premultiplied BGRA; a coin without a face is left smooth.
std::vector<uint32_t> LandscapePixels(const BattleImage &art, LandscapeLook look, int w, int h);
std::vector<uint32_t> CoinPixels(const BattleImage *face, int level, bool locked, int size);
// A symbol of the clans in relief, as the face of a coin.
BattleImage CoinSymbol(const std::vector<uint32_t> &symbol, int size);
