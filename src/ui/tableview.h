// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <string>
#include <vector>

#include "core/tablelayout.h"
#include "ui/contextmenu.h"
#include "ui/uikit.h"

// The tables of the multiplayer (rooms, clans and their members, tournaments and the league) and the board of a game. All are used the same way: a click on a title sorts, dragging
// it moves the column, dragging a divider sizes it and a double click fits it, and the right button chooses the columns. Each keeps how
// the player left it in the ini. The drawing and the window's thread both come here: each call takes the lock, and what it gives is a copy.
namespace ui {

// Between two columns: a number at the right of its own never touches the words of the next.
constexpr int kTableGap = 26;

enum TableId { kTableRooms, kTableClans, kTableCups, kTableLeague, kTableMembers, kTableBoard, kTables };

struct TableView {
	std::vector<TableColumn> spec;
	TablePrefs prefs, start;
	std::vector<TableCell> cells;
};

// The table as it is now, and as the painter is to draw it: with the columns asked for, sharing `w` from `x`.
TableView TableOf(TableId id);
// `without`: a column there is nothing for.
std::vector<TableCell> TableLayout(TableId id, int x, int w, int gap, int without = -1);
// A number that changes with the arrangement of any table.
unsigned TableSerial();

// Titles, dividers and what is being dragged. `action` is the hits' (their argument is this file's); `rowsH` how far down the dividers go
// while one is held.
void PaintTableHead(Painter &p, TableId id, int x, int y, int w, int h, int rowsH, int action, int mx, int my);
// The titles of a table whose columns are fixed, with the same look and nothing to click.
struct TableTitle {
	std::string title;
	int x = 0, w = 0;
	bool right = false, centred = false;
};
void PaintTableTitles(Painter &p, const std::vector<TableTitle> &titles, int x, int y, int w, int h);
// How wide what a cell shows is, for a double click on its divider; only asked for while one waits (TableFitting).
bool TableFitting(TableId id, int column);
void TableSaw(TableId id, int column, int width);
// After the rows: applies the width seen.
void TablePainted(TableId id);

// The mouse on a hit with that action, in the screen's units.
void TableDown(int arg, int x, bool twice);
bool TableHeld();
void TableMoved(int x);
// The release; returns the table whose order changed, or -1.
int TableUp();
// The keyboard on a title.
int TablePress(int arg);
// The columns to choose from, for the menu of the right button; `action` as in PaintTableHead.
std::vector<MenuLine> TableMenu(TableId id, int action);
// Which table a hit's argument is of.
TableId TableOfArg(int arg);

}
