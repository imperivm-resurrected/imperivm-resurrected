// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <string>

// The animated gestures of the room's chat: units of the game, read from the player's own files. In a message each is one character
// (emojitext::PictureAt), which the lines of text show as the unit (ui::SetLinePictures).
int GestureCount();
std::wstring GestureChar(int gesture);
// How the gestures drawn from now on look: the colour of who wrote them (0xRRGGBB) and how long they have been playing, in ms.
void SetGestureLook(uint32_t player, int elapsed);
// One standing on the bottom of the box, in pixels; still unless `moving`.
void PaintGesture(HDC dc, const RECT &box, int gesture, bool moving);
