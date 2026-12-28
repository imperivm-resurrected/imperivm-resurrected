// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

// The columns of a table as the player arranged them: their order, those hidden, their widths and what sorts the rows. Nothing here
// draws; ui/tableview.h does.

struct TableColumn {
	// What the arrangement is kept under: a short word of lower-case letters, never changed once published.
	const char *id = "";
	const char *title = "";
	// The width it starts with and the least it can have, in design units; the room left over is shared out by `grow`.
	int width = 100, minWidth = 60, grow = 0;
	bool right = false;
	// Whether its header sorts, and whether the first click puts the largest first.
	bool sorts = true, descFirst = false;
	// Hidden until the player asks for it. A column with `fixed` is always there, the first of all.
	bool hidden = false, fixed = false;
};

struct TablePrefs {
	struct Column {
		int column = 0;
		// 0 while it has the width it starts with.
		int width = 0;
		bool hidden = false;
	};
	// Every column once, in the order shown.
	std::vector<Column> columns;
	// The column that sorts, or -1 for the order the table comes in.
	int sort = -1;
	bool desc = false;
};

struct TableCell {
	int column = 0, x = 0, w = 0;
};

TablePrefs TableDefaults(const std::vector<TableColumn> &spec, int sort = -1, bool desc = false);
// "room:210,host,-map;players:d": a column per piece, `-` when hidden, and what sorts after the semicolon. Unknown ids are left out and
// missing ones go where they start, so an older or damaged text always gives a whole table.
std::string TableText(const std::vector<TableColumn> &spec, const TablePrefs &prefs);
TablePrefs TableFrom(const std::vector<TableColumn> &spec, const std::string &text, const TablePrefs &fallback);

// Where each column shown goes in `width`: the widths asked for, grown to fill it, or narrowed together down to their least; past that the
// last ones do not fit and are left out.
std::vector<TableCell> TablePlace(const std::vector<TableColumn> &spec, const TablePrefs &prefs, int x, int width, int gap);

// The divider after a column moved by `dx`: the column after it gives or takes the room. `cells` is what TablePlace gave.
void TableResize(const std::vector<TableColumn> &spec, TablePrefs &prefs, const std::vector<TableCell> &cells, int column, int dx);
// Puts a column before another (-1: at the end). Nothing goes before a fixed one.
void TableMove(const std::vector<TableColumn> &spec, TablePrefs &prefs, int column, int before);
// Shows or hides a column; the last one shown and the fixed ones stay.
void TableToggle(const std::vector<TableColumn> &spec, TablePrefs &prefs, int column);
void TableSort(const std::vector<TableColumn> &spec, TablePrefs &prefs, int column);
bool TableShown(const TablePrefs &prefs, int column);
