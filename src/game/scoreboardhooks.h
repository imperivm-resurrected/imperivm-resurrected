// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "core/scoreboard.h"

// The scoreboard of F4: the game says when it shows, where and over what, and the interface what is in it (ui/scoreboardui.h).

struct ScoreboardPicture {
	int w = 0, h = 0;
	ScoreFigure figure = ScoreFigure::None;
	// Colours multiplied by their opacity, in the top byte.
	std::vector<uint32_t> px;
};

void InstallScoreboard(bool knownExe);
// Game thread: what it shows now; None while it is off.
ScoreFigure ScoreboardFigure();
// Any thread.
void ScoreboardSetPicture(std::shared_ptr<const ScoreboardPicture> picture);
// Game thread, often: a new picture is drawn at once.
void ScoreboardTick();
// Game thread: the room it takes at the corner of the view, its margin to the right and below included. False without one.
bool ScoreboardSize(int &w, int &h);
// Game thread: over what the game has painted, the rows y0 to y1 of a bitmap from x0 to x1 (inclusive), with its corner at (left, top) of it.
void ScoreboardPaint(const std::vector<uint16_t *> &rows, int x0, int y0, int x1, int y1, int left, int top);
