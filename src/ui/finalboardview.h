// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <map>
#include <string>

#include "core/finalboard.h"
#include "ui/uikit.h"

namespace ui {

// The board of a game (core/finalboard.h): the player who did most with the hero of their civilization, the table of everybody by teams,
// and how the damage and the settlements taken were shared out. The same over the map when a game ends, in its statistics and on the
// page of a finished one.
struct FinalBoardPane {
	int x = 0, y = 0, w = 0, h = 0;
	const FinalBoard *board = nullptr;
	// The civilization of each player by their index, as the league writes them.
	const std::map<int, std::string> *civs = nullptr;
	// The Steam accounts that are known, by the same index: what each wears goes with their name, which opens their profile on Steam
	// with `action` and the index.
	const std::map<int, uint64_t> *ids = nullptr;
	int action = 0, mx = -10000, my = -10000;
	// The hits of its titles and dividers (ui/tableview.h): a click sorts, dragging arranges them.
	int table = 0;
	// With the type of the full screens, which is larger than the windows'.
	bool screen = false;
	BYTE card = 72;
};
void PaintFinalBoard(Painter &p, const FinalBoardPane &s);
// What it takes with every row at its ease; with less, the rows get closer.
int FinalBoardHeight(const FinalBoard &board, bool screen);
// "950", "12.5k", "3.2M", with the decimal mark of the player's language.
std::string ShortFigure(int value);
// The gold of the best figure of each column.
constexpr COLORREF kBoardGoldInk = RGB(0xe6, 0xbe, 0x5a);

}
