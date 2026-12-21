// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The game's own big map (CVXZoomMap), which opens only where the continuous zoom (game/worldzoom.h) is off. The mod adds nothing to it:
// only two faults of the game are avoided, centring the view before that map exists and its fog on screens wider than 2048 pixels.

void InstallBigMap(bool knownExe);
// Game thread: the game shows it now.
bool BigMapShown();
// Game thread: a native menu or modal dialog of the game is open (the pause notice aside).
bool GameDialogOpen();
