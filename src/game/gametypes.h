// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

// A game type the rooms offer with the active content: one script of data/gamescripts.
struct GameTypeChoice {
	// Its key in the game's texts ("Elimination", "[cm] competitive conquest") and its name in the player's language.
	std::string key, shown;
	// A score or time type: the room asks for its limit too.
	bool needsLimit = false;
};

// The game's types and the active content packs', in the rooms' order (the number before each script's name; a pack's script of the
// same name takes the game's place). "Alternative", elimination with its statistics, is left out: the rooms show it as elimination.
// Read once: the content changes only with a restart.
std::vector<GameTypeChoice> GameTypesOfContent();
// The name of a type by its key, the key's words when the content does not have it.
std::string GameTypeShown(const std::string &key);
