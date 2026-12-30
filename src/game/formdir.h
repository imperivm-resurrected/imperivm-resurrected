// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// Turning a hero's troops with a right-button drag (the game's "FormDir"). The game starts it only for a hero of the local player;
// with this also for an ally's that grants the player control (shared control), whose moves the game already takes.
void InstallFormDir(bool knownExe);
// Ends a drag of the land the game lost the release of (each frame, game thread); `bigMapUp` drops it without an order.
void FormDirGameTick(bool bigMapUp);
// The selection holds a hero the player commands: its own, or an ally's that grants it control.
bool FormDirCanTurn();
// Ends a drag as the game's on the land: the order that turns the selected heroes' troops towards (dx, dy) of the world, then their
// move to `start` (a point of the world) after it. `replace` as without Shift.
bool FormDirDragEnd(int dx, int dy, const int *start, bool replace);
