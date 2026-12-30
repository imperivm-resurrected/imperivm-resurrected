// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <string>
#include <vector>

#include "core/clantext.h"
#include "ui/textedit.h"
#include "ui/uikit.h"

namespace ui {

// The front page of a clan on screen (core/clantext.h), to read or to write. It is written in the look it will have, with its markup in
// grey on the line of the caret, which whoever reads it does not see. What is chosen is told by places of the text as written, in both.
class ClanTextView {
public:
	// Set in lines `w` wide, with `clan` for the colour of the clan; how tall it comes out. While writing, `at` is where the caret is: that line
	// shows its markup, so no place of it is hidden (kNowhere: none does; kAsItWas: the one that did, so that nothing moves under a drag).
	// The work is only done again when something changed.
	enum { kNowhere = -1, kAsItWas = -2 };
	int Layout(Painter &p, const std::string &text, int w, bool writing, COLORREF clan, int at = kNowhere);
	// What Layout set, from there. `chosen` can be null; the caret only shows while writing with the keyboard on it.
	void Paint(Painter &p, int x, int y, const EditState *chosen, bool caret, int mx, int my);

	// The place of the text nearest to a point of the window, and the link under it (empty for none).
	int At(POINT at) const;
	std::string LinkAt(POINT at) const;
	// Where the keys take the caret: `lines` up or down, or the ends of its line.
	int Moved(int from, int lines);
	int Edge(int from, bool end) const;
	// Where the caret is from the top of the text, in the units of the screen.
	void CaretSpan(int at, int &top, int &h) const;

	// The colours a text can have on the page.
	static COLORREF Ink(ClanHue hue, COLORREF clan);

private:
	struct Piece {
		std::wstring text;
		// From the left of the text to where it starts and ends.
		int x = 0, w = 0;
		HFONT font = nullptr;
		COLORREF ink = 0;
		// Underlined, as a link is where it is clicked too; and struck out.
		bool under = false, struck = false;
		// A picture of the game (ClanPictureName), -1 for text.
		int picture = -1;
		std::string link;
		// Where each of its characters ends and its place in the text, one more for the end of the piece.
		std::vector<int> edges, places;
	};
	struct Row {
		int y = 0, h = 0, from = 0, to = 0, x = 0;
		ClanLine kind = ClanLine::Text;
		// The first of its line, which has the mark of the item, or its number.
		bool first = false;
		std::wstring number;
		// Its markup shows.
		bool open = false;
		std::vector<Piece> pieces;
	};
	const Row *RowOf(int at) const;
	int XOf(const Row &row, int at) const;
	int PlaceAt(const Row &row, int x) const;

	std::string m_text;
	int m_w = 0, m_h = 0;
	float m_scale = 0;
	bool m_writing = false, m_done = false;
	COLORREF m_clan = 0;
	// The line that shows its markup, -1 for none.
	int m_open = -1;
	std::vector<Row> m_rows;
	// Of the last paint, in pixels of the window.
	int m_left = 0, m_top = 0;
	RECT m_shown = {};
	// Where the caret would be while it goes through shorter lines; -1 to take it anew.
	int m_goal = -1, m_goalAt = -1;
};

}
