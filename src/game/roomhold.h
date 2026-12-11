// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// A network room kept open behind the main menu. The menu frame hides the room instead of destroying it, the game's menu loop keeps
// its network going, and the room comes back as it was. The room's own ways out (a kick, a cancelled game, its Leave) still close it,
// and so does the lobby or another room coming on screen. A game started from the menus leaves it, as it ends a ranked search.
void RoomHoldInstall(bool knownExe);
// Game thread: carries out what was asked and forgets a room that is gone.
void RoomHoldTick();
// From any thread; done at the next RoomHoldTick.
void RoomHoldLeave();
void RoomHoldReturn();
// The room is kept behind another screen.
bool RoomHeld();
// Called on the game thread when the menus close for something else than the room's game (a game of one's own, a saved game, the
// editor, quitting): the kept room goes with them, as if left.
void RoomHoldSetLeftHandler(void (*onLeft)());
