// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <windows.h>

#include <cstdint>

void ControlsUiOpen();
// The same screen as the options' last tab: their header and tabs, and their Back.
void ControlsUiOpenInOptions();
// Over the main menu, once: which way of the wheel and Space to play with.
void ControlsUiOpenWheelChoice();
bool ControlsUiWheelChoiceOpen();
// Something else took the menu's place (a room, a match): it goes, and is asked again the next time.
void ControlsUiLeaveWheelChoice();
bool ControlsUiNeedsDraw();
// Open as the options' tab: it takes their place, so they are not drawn under it.
bool ControlsUiInOptions();
// Closes it as its Back does: as the options' last tab, with the options.
void ControlsUiClose();
void ControlsUiDraw(uint32_t *buf, int w, int h);
bool ControlsUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp);
