// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <climits>
#include <functional>
#include <vector>

// Which object is under the mouse, by the game's own rule (CVXVisibleMgr::PickObjectAt 00624d70, CVXMousePicker::Visit 00623ce0) but at any
// zoom: how near is near enough goes by the pixels of the screen, not by those of the map.

// An object that may be picked: the projected rectangle of its pictures, where it stands on the map and, a unit, how far from there it
// still counts (0 for the rest).
struct WorldPickable {
	int left = 0, top = 0, right = 0, bottom = 0;
	int x = 0, y = 0, radius = 0;
	bool sentry = false;
};

// No picture of the object at the point.
constexpr int kNoPick = INT_MIN;

// How far from the point, in projected pixels, an object is still picked at the zoom `z`.
float WorldPickReach(float z);

// The one of `all` under the projected point (px, py), whose place on the map is (mx, my), or -1: the picture on top there or the unit that
// stands there, whichever is nearer the viewer; with none, the nearest around as far as WorldPickReach. `hit` tells the z of the topmost
// picture of one at a projected point, or kNoPick; it is asked only within its rectangle.
int WorldPickAmong(const std::vector<WorldPickable> &all, int px, int py, int mx, int my, float z, const std::function<int(int index, int x, int y)> &hit);
