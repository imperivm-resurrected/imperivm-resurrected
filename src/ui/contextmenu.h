// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "ui/uikit.h"

// The menu a right click opens where the mouse is. Whoever opens it gives its lines, and what each does.
namespace ui {

struct MenuLine {
	std::string text;
	// What it does; without it the line is only a heading, or a rule when it has no text either.
	int action = -1, arg = 0;
	bool enabled = true, bad = false;
	// A line with a tick, which leaves the menu open.
	bool ticks = false, ticked = false;
	static MenuLine Rule() { return {}; }
};

struct ContextMenu {
	bool open = false;
	// Where it was asked for, in the screen's units.
	POINT at = {};
	std::vector<MenuLine> lines;
	// Draws what it is about over its lines, `headH` tall; none when it is 0.
	int headH = 0;
	std::function<void(Painter &, int x, int y, int w)> head;
	// The line the keyboard is on, -1 for none.
	int key = -1;
};

// Over everything else: only its lines take clicks, and a click out of it closes it.
void PaintContextMenu(Painter &p, const ContextMenu &menu, int viewW, int viewH, int pickAction, int closeAction, int mx, int my);
// The arrows, Home and End.
void ContextMenuKey(ContextMenu &menu, WPARAM key);

}
