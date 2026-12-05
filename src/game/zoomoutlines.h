// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <utility>
#include <vector>

// The settlements' outlines of the big map, smoothed: the game's own shape as a thin even line in its owner's colour with a soft
// shadow, instead of its jagged ring with a dark edge.
void InstallZoomOutlines(bool knownExe);
// A cave of the big map whose way the player knows (gone through it or its pair): its settlement, its pair's, and whether the game
// lights it (it or its pair selected).
struct ZoomCave {
	void *settlement = nullptr, *pair = nullptr;
	bool lit = false;
};
std::vector<ZoomCave> ZoomOutlinesCaves();
