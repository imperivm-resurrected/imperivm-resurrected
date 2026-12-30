// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <windows.h>

#include <cstdint>

#include "core/clanwar.h"

namespace ui {

struct Painter;

// The map of the war of the clans: the land of the menu's backdrop with its provinces, each in the colour of the clan that holds it.
struct ProvinceLook {
	// The clan of each, 0 for a free one, and its colour (0xRRGGBB).
	int owner = 0;
	uint32_t colour = 0;
};
struct ProvinceMapSpec {
	int x = 0, y = 0, w = 0, h = 0;
	ProvinceLook looks[kProvinces];
	// The province under the mouse and the chosen one, -1 for none.
	int hot = -1, chosen = -1;
};
// Fills its box, with what does not fit left out alike on both sides.
void PaintProvinceMap(Painter &p, const ProvinceMapSpec &spec);
// Where a point of the war's map (kWarMapW x kWarMapH) falls in such a box, in the painter's units, and how many of them one of its own takes.
struct ProvinceMapPlace {
	double x = 0, y = 0, scale = 1;
	int X(double mapX) const { return static_cast<int>(x + mapX * scale + 0.5); }
	int Y(double mapY) const { return static_cast<int>(y + mapY * scale + 0.5); }
};
ProvinceMapPlace ProvinceMapIn(int x, int y, int w, int h);
// The province at a point of the map, -1 for the sea.
int ProvinceAt(double mapX, double mapY);

}
