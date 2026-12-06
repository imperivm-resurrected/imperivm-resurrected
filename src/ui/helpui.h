// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>

// The help screen. In a match (F1) it is drawn over the game's help, which stays open under it and closes it; from the main menu there is no
// dialog of the game: the screen reads help.xml itself and closes itself. Both show the same pages, and the tips as one more.
// From the main menu, on the game thread's side of the lock: asks for the screen; HelpUiGameTick reads the files on its next tick.
void HelpUiOpen();
bool HelpUiMenuOpen();
void HelpUiGameTick();
bool HelpUiNeedsDraw();
void HelpUiDraw(uint32_t *buf, int w, int h);
bool HelpUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp);
