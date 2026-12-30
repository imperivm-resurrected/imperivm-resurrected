// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <windows.h>

#include <cstdint>

void ControlsUiOpen();
// The same screen as the options' last tab: their header and tabs, and their Back.
void ControlsUiOpenInOptions();
// Over the main menu, once: which way of playing (ControlsModern).
void ControlsUiOpenWayChoice();
bool ControlsUiWayChoiceOpen();
// Something else took the menu's place (a room, a match): it goes, and is asked again the next time.
void ControlsUiLeaveWayChoice();
bool ControlsUiNeedsDraw();
// Open as the options' tab: it takes their place, so they are not drawn under it.
bool ControlsUiInOptions();
// As the options' tab its changes wait for their Apply or OK, as those of the others: they are tried at once, and Back takes them away.
// Whether there are any, what keeps them and what takes them away.
bool ControlsUiChanged();
void ControlsUiKeep();
void ControlsUiDiscard();
// Closes it as its Back does: as the options' last tab, with the options.
void ControlsUiClose();
void ControlsUiDraw(uint32_t *buf, int w, int h);
bool ControlsUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp);
