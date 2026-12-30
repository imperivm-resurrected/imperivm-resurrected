// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>

void GameMenuUiGameTick(bool rendererAvailable);
void GameMenuUiSyncStatisticsControls();
bool GameMenuUiNeedsDraw();
// Whether it is the board of the end of a game or its statistics, which take the whole screen: what the mod keeps over the map goes away.
bool GameMenuUiShowsBoard();
// `cleared`: where the frame has nothing because the map goes under it on the card; null when the frame has the map.
void GameMenuUiDraw(uint32_t *buf, int w, int h, void *coveredStats, const RECT *cleared);
bool GameMenuUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp);
