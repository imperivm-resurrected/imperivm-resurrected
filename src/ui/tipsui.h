// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>

// The tips screen: a window over the main menu with the tips of the game and of each active package, one at a time. It belongs to the mod, not to a
// dialog of the game, so it opens outside a match, which the game's help (F1) does not.
// On the game thread: whether there are tips in the player's language, which the main menu's row asks. They are read again only when the language or
// the active packages change.
bool TipsUiAvailable();
void TipsUiOpen();
bool TipsUiIsOpen();
// On the game thread: reads the files once after it opens.
void TipsUiGameTick();
bool TipsUiNeedsDraw();
void TipsUiDraw(uint32_t *buf, int w, int h);
bool TipsUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp);
