// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/league.h"

namespace ui {
struct Painter;
}

// One of the last games of a player or of a clan, as every screen lists them: the result, the faces of both sides, where, how long and
// when. A click opens its page (ui/gamepage.h).
struct GameLine {
	enum Result { Won, Lost, Void } result = Void;
	struct Person {
		uint64_t id = 0;
		// The civilization as the league keeps it, or the game's name of it.
		std::string name, civ;
	};
	// The side of whose list it is, them first, and the other.
	std::vector<Person> mine, theirs;
	// Between clans: the rival, whose emblem stands for its people.
	bool clans = false;
	ClanMark rival;
	// In the player's language: "Ranked 1 vs 1", the cup's name.
	std::string kind;
	// The map's type for its picture, and its name in the player's language.
	std::string mapType, map;
	uint32_t durationMs = 0;
	// In the player's language: "Yesterday".
	std::string when;
	bool hasDelta = false;
	int delta = 0;
	// -1 when they are not known.
	int64_t kills = -1, losses = -1;
};
// As tall as this at full size; a list with less room gives it less, never under kGameLineMinH.
constexpr int kGameLineH = 98, kGameLineMinH = 72;
// `action` 0: only shown.
void PaintGameLine(ui::Painter &p, int x, int y, int w, int h, const GameLine &g, int action, int arg, int mx, int my);
// The bones of `rows` of them while they are on their way.
void PaintGameLineBones(ui::Painter &p, int x, int y, int w, int h, int rows);
