// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/playerpov.h"

// All positions are pixels of this frame. Hidden or off-screen points have x == -1.
struct SpectatorPovPicture {
	struct Point { int x = -1, y = -1; };
	struct Click { Point at; PovClick button; uint32_t age; std::wstring command; };
	int width = 0, height = 0;
	uint32_t rgb = 0;
	Point cursor, dragStart;
	std::vector<Point> units;
	std::vector<Click> clicks;
};

// Resolve handles and project against the camera of the frame on the game thread, then draw the snapshot on the render thread.
SpectatorPovPicture SpectatorPovPrepare(int width, int height);
void SpectatorPovDraw(uint32_t *buf, int width, int height, const SpectatorPovPicture &picture);
