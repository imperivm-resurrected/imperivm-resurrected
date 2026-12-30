// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <vector>

#include "game/routedots.h"

void InstallZoomView(bool knownExe);
// A respawn timer of the big map: its time left, centred on (x, y) of the game's picture (the bottom of the text).
struct ZoomMapTimer {
	int x = 0, y = 0;
	unsigned seconds = 0;
	bool approximate = false;
};
// The timers of the picture of the big map drawn last; on the game thread, when the picture is handed to the screen.
std::vector<ZoomMapTimer> ZoomViewTimers();
// Writes the timers on the picture handed to the screen (32-bit, w x h, the game's coordinates) in the typeface `face`; on the render
// thread.
void ZoomViewDrawTimers(uint32_t *buf, int w, int h, const std::vector<ZoomMapTimer> &timers, const wchar_t *face);
// A short text on the picture of the big map, lettered as the timers. `align` -1 starts it at x, 0 centres it there and 1 ends it there;
// y is the bottom of its figures, or their middle when `middle`.
struct ZoomMapText {
	int x = 0, y = 0, align = 0;
	bool middle = false;
	char text[16] = {};
};
// The height of those letters on a picture `h` high.
int ZoomViewTextPx(int h);
// Writes them on the picture handed to the screen (32-bit, w x h) in the typeface `face`; on the render thread.
void ZoomViewDrawTexts(uint32_t *buf, int w, int h, const std::vector<ZoomMapText> &texts, const wchar_t *face);
// A supply route of the big map: from the settlement that sends to the one supplied, in the picture's coordinates, in the colour of the
// sender's owner (0xRRGGBB).
struct ZoomRoute {
	float ax = 0, ay = 0, bx = 0, by = 0;
	uint32_t rgb = 0;
	// Both ways (two connected caves): a head at each end, and dots that do not flow.
	bool twoWay = false;
	// Mules are leaving; else it is set and nothing is sent, and it shows grey and still.
	bool flows = true;
};
// The routes of the picture of the big map drawn last; on the game thread, as the timers.
std::vector<ZoomRoute> ZoomViewRoutes();
// Draws them on the picture handed to the screen, as the modern way of playing does (app/shaders/route.hlsl), moving with `nowMs`; on the
// render thread.
void ZoomViewDrawRoutes(uint32_t *buf, int w, int h, const std::vector<ZoomRoute> &routes, unsigned nowMs);
// The dots of the routes of what is selected (game/routedots.h), on the picture of the big map drawn last; on the game thread, as the
// timers.
std::vector<RouteDot> ZoomViewUnitDots();
// Draws them on the picture handed to the screen; on the render thread.
void ZoomViewDrawUnitDots(uint32_t *buf, int w, int h, const std::vector<RouteDot> &dots);
bool ZoomViewHandleMouse(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
void ZoomViewGameTick();
// The point of the open zoom map under (x, y), in the view coordinates the game's location messages carry.
bool ZoomViewScreenPoint(int x, int y, int *point);
// The other way: where a point in those coordinates is on the open zoom map's picture. False when the map is closed or the point is
// outside the picture.
bool ZoomViewPointOnScreen(int px, int py, int *x, int *y);
bool ZoomViewOpen();
// The right-button drag that turns the selected heroes' troops, from (ax, ay) to (bx, by) of the picture; false when there is none.
bool ZoomViewTurnArrow(int *ax, int *ay, int *bx, int *by);
// Where the mouse was last over the game's window, in the picture's coordinates (as ZoomViewBitmap's).
void ZoomViewMouse(int *x, int *y);
// Whether the open map can receive mouse input, with native dialogs taken into account.
bool ZoomViewAcceptsMouse();
bool ZoomViewContains(int x, int y);
// The shape of a class's picture on the big map at the screen's size (w x h, its alpha from 0 to 1), centred on where the game blends it:
// the place's projected position. False when it is not known yet. On the game thread, while the big map draws.
bool ZoomViewSilhouette(void *cls, std::vector<float> &inside, int &w, int &h);
// The big map's picture on screen: left, top, right, bottom (exclusive).
bool ZoomViewBitmap(int *rect);
// The key of the box selection (Ctrl) is held.
bool ZoomViewBoxHeld();
