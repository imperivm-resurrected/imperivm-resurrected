// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <functional>
#include <vector>

namespace ui {
struct Painter;
struct Hit;
struct PaneArea;

// The pages of a table, the same at the foot of every one of the mod: the numbers, with an arrow at each side.
constexpr int kPagerH = 52;
// What it takes from rows that end in a hairline of their own: that of the last one falls on the pager's.
constexpr int kPagerUnderRows = kPagerH - 1;

struct Pager {
	// From 0. `pages` is 0 when only the next one is known (`more`), as in a list the league gives by parts.
	int page = 0, pages = 1;
	bool more = false;
	// Its rows are on their way: nothing to click.
	bool busy = false;
	bool Shown() const { return pages > 1 || (!pages && (page > 0 || more)); }
	int Next() const { return pages ? (page + 1 < pages ? page + 1 : page) : (more ? page + 1 : page); }
};

// Over the last kPagerH of a table's card, from (x, y) and `w` wide, with a hairline above. A click gives `action` with what `arg`
// makes of the page. Nothing when there is a single page. `above` is how tall
// the table over it is: the wheel turns the pages anywhere on it, and Page Up and Page Down do too (PagerWheel, PagerKey).
void PaintPager(Painter &p, int x, int y, int w, const Pager &pager, int action, const std::function<int(int)> &arg, int mx, int my, int above = 0);

// What the wheel or a key does to the table with pages under `at`, of those the last frame left with its hits: the action to run, -1 for
// none. An arrow that is no longer among the hits, under a dialog or while the rows are on their way, turns nothing.
struct PagerTurn {
	// Whether the mouse is over a table with pages: the wheel is then its own.
	bool over = false;
	int action = -1, arg = 0;
};
PagerTurn PagerWheel(const std::vector<PaneArea> &panes, const std::vector<Hit> &hits, POINT at, int delta, int &rest);
// VK_PRIOR or VK_NEXT; with the mouse on none of them, the first table of the screen turns.
PagerTurn PagerKey(const std::vector<PaneArea> &panes, const std::vector<Hit> &hits, POINT at, WPARAM key);

}
