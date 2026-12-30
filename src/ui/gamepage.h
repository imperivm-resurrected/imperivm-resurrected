// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>

#include "ui/gamesheet.h"

// The page of one finished game, over the screen it is opened from: who played against whom and the statistics of the end of a game, the
// same for a ranked game, a cup's, a battle between clans and a game this computer kept. Any thread may open it.

// By the league's own number of the match, of the battle or of the game.
void GamePageOpenMatch(int64_t matchId);
void GamePageOpenBattle(int64_t battleId);
void GamePageOpenGame(int64_t gameId);
// One already at hand.
void GamePageShow(const GameSheet &sheet);
bool GamePageIsOpen();

void GamePageGameTick();
bool GamePageNeedsDraw();
void GamePageDraw(uint32_t *buf, int w, int h);
bool GamePageHandleMessage(UINT msg, WPARAM wp, LPARAM lp);
