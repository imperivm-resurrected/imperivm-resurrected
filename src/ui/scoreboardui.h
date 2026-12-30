// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// What the scoreboard of F4 shows (game/scoreboardhooks.h): over the map, without a box, the names as the rooms have them.
void ScoreboardUiGameTick();
// The thread of the interface, on every frame: draws it when it has changed, for a picture of w x h.
void ScoreboardUiFrame(int w, int h);
