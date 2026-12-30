// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>

#include "ui/uikit.h"

namespace ui {

// A player's name as the rooms write it, wherever the account behind it is known: the clan, the laurel with its light, the name and the
// badge of the league, in the font already chosen. With `action`, a click on the name is that action with `arg`.
struct PlayerNameLook {
	COLORREF ink = pal::text;
	bool center = false;
	int action = 0, arg = 0;
	int mx = -10000, my = -10000;
};
// Returns the room all of it asks for.
int PaintPlayerName(Painter &p, int x, int y, int w, int h, const std::string &name, uint64_t id, const PlayerNameLook &look);
// What is under the mouse of those names, over everything else.
void PaintPlayerNameTips(Painter &p, int screenW, int screenH);

}
