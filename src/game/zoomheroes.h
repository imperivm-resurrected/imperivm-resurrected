// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

// The heroes on the big map as a triangle of their player's colour ([Map] HeroSprites), larger than the units' dots and edged in white
// while selected, in place of the game's dot. Only the heroes the game itself
// plots on the map are drawn (game/zoomsharp.cpp tells which), so the fog and what allies see stay the game's. They light up under
// the mouse, as the map's buildings do, and a click on one selects it as the game's click on a building does.

// One frame, premultiplied 0xAARRGGBB, with its anchor at (ax, ay).
struct ZoomHeroFrame {
	int w = 0, h = 0, ax = 0, ay = 0;
	std::vector<uint32_t> px;
};
// A loop of frames shown `frameMs` each; `top` is how far above the anchor it reaches.
struct ZoomHeroAnim {
	std::vector<ZoomHeroFrame> frames;
	unsigned frameMs = 100;
	int top = 0;
};
// A hero where it goes on the picture handed to the screen (the game's coordinates), its triangle `size` high.
struct ZoomHeroMark {
	int x = 0, y = 0, size = 0;
	uint32_t rgb = 0;
	bool selected = false, hover = false;
	unsigned short handle = 0;
	// Not a hero: the game's arrow of a drag that turns the selected heroes' troops, at (x, y).
	bool arrow = false;
	// Heroes whose triangles cover each other: the one in front stands for them, with up to three others behind.
	int behindCount = 0;
	uint32_t behind[3] = {};
	// Fanned out of such a pile under the mouse: drawn at (x, y), tied to where it stands, (fromX, fromY).
	bool tethered = false;
	int fromX = 0, fromY = 0;
	// The arrow's picture; null for a hero.
	std::shared_ptr<const ZoomHeroAnim> anim;
};

// The game is plotting this object on the big map (game thread, while it rebuilds the map's picture); `selected` as the game colours
// it. True for a hero drawn here, whose dot the game leaves out.
bool ZoomHeroesPlotted(char *object, bool selected);
// Hooks the game's cursor, to show the order on the hero under the mouse.
void InstallZoomHeroes(bool knownExe);
// The heroes plotted last, while the big map is open; on the game thread, as the respawn timers (game/zoomview.h).
std::vector<ZoomHeroMark> ZoomHeroesMarks();
// Draws them on the picture handed to the screen (32-bit, w x h); on the render thread.
void ZoomHeroesDraw(uint32_t *buf, int w, int h, const std::vector<ZoomHeroMark> &marks);
// The hero drawn under (x, y) of the picture, the one in front; null when none. Game thread.
char *ZoomHeroesAt(int x, int y);
// A right click at (x, y) of the picture on a hero the selection does not hold: the game's order on it (attack for an enemy). False when
// there is none or the selection takes no orders. Game thread.
bool ZoomHeroesOrderAt(int x, int y);
