// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/mapshape.h"

namespace ui {
struct Painter;
}

// The picture of a random map type where the screens name it, drawn from the shapes its template gives the game's generator, so a mod's
// own type has its picture too.

// Who reads the shapes of a type (game/randommaps.cpp): one, several for a type that can be anything, or none.
void LeagueMapThumbSetSource(std::vector<MapShape> (*source)(const std::string &type));
// 0xAARRGGBB, top row first, `px` by `px`; four shapes share the square. A type without shapes, a mod's that is not here, is the plain
// random map's, and it is empty when that has none either. It reads files and takes its time: for a thread of its own.
std::vector<uint32_t> LeagueMapThumbPixels(const std::string &type, int px);
// The picture in a square of `size` with its frame, at the painter's scale: the loading circle until it is drawn, on another thread.
void PaintLeagueMapThumb(ui::Painter &p, int x, int y, int size, const std::string &type);
// Has the picture drawn for a square of `size` before it is on screen, after the ones that are.
void LeagueMapThumbWanted(const ui::Painter &p, int size, const std::string &type);
