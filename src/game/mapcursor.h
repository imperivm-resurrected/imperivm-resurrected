// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// The mouse's cursor over the map: what a click there would do with what is selected. The game works it out (CSelectionManager::
// UpdateCursorAtMouse 005e4ff0) from the object and the point under the mouse; here
//   - the object is the one the camera shows there (WorldZoomPick), for the cursor, the hint, the clicks and the orders alike;
//   - the point is the one under the mouse too, though the game's own view is elsewhere (it cuts the point to that view);
//   - when nothing can be done there the cursor goes back to the plain one: the game left the last one it had put. One put by something
//     else (an item that is dragged, a wait) stays;
//   - a selected building is not a place to send its own resources to;
//   - an object that died since is under the mouse no more (a double click on it crashed the game).
// The game works it out only every 400 ms, whatever the mouse does; game/worldzoom.cpp has it done (MapCursorRefresh) as soon as what is
// under the mouse or MapCursorState changes.

// The hooks. False when one failed: what it does stays as the game does it.
bool InstallMapCursor();

// Game thread: a number that changes with the selection, with the order that waits for its target and when something else puts a cursor.
uint64_t MapCursorState();

// Game thread: the game's own look at the cursor, now. Without `hint` the text of the order is not left on the screen: the game takes it
// away with every move of the mouse, and it would blink.
void MapCursorRefresh(bool hint);
