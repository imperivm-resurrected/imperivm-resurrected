// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

enum class PovSpace : uint8_t { Hidden, Map, Hud, Bar };
enum class PovClick : uint8_t { None, Left, Right };

// Map uses the game's projected map coordinates. Hud and Bar are fractions of the picture or command bar, scaled to 65535.
struct PovPoint {
	PovSpace space = PovSpace::Hidden;
	int32_t x = 0, y = 0;
	uint16_t command = 0; // One-based command registry index for a button on the command bar.
};

constexpr unsigned kPovMaxSelection = 512;
constexpr unsigned kPovClickMs = 600;
// Game thread: what is selected on this computer, into room for kPovMaxSelection handles. CSelectionManager's effective selection is also
// updated by control groups, the command bar and keyboard shortcuts.
unsigned PlayerPovSelection(uint16_t *handles);

struct PlayerPovFrame {
	uint32_t clock = 0;
	PovPoint cursor, dragStart;
	PovClick click = PovClick::None;
	bool strategicMap = false;
	bool hasSelection = false;
	std::vector<uint16_t> selection;
};

struct PlayerPovClick {
	uint32_t clock = 0;
	PovPoint point;
	PovClick button = PovClick::None;
};

struct PlayerPovView {
	int player = -1;
	uint32_t clock = 0;
	PovPoint cursor, dragStart;
	bool strategicMap = false;
	// The spectator without the continuous zoom looks at the strategic map: the player has it open, or a camera as far out.
	bool wholeMap = false;
	std::vector<PlayerPovClick> clicks;
	std::vector<uint16_t> selection;
};
