// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

#include "game/playerpov.h"

// Game thread. Mouse coordinates are in the logical game picture, after window scaling.
void PlayerPovMouse(unsigned msg, int x, int y);
void PlayerPovHide();
void PlayerPovReset();
void PlayerPovCollect(uint32_t clock, int width, int height, std::vector<PlayerPovFrame> &out);

// Resolve against the spectator's current simulation and camera on the game thread, before drawing the overlay.
bool PlayerPovScreenPoint(const PovPoint &point, int width, int height, int &x, int &y);
bool PlayerPovUnitScreen(uint16_t handle, int width, int height, int &x, int &y);
