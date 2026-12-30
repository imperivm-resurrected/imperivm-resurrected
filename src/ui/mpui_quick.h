// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <string>

namespace ui {
struct Painter;
}

// The two buttons beside "Back" in the multiplayer screens: the search that goes to any player, clan, room, tournament or screen (Ctrl+K),
// and the notices of what waits for the player. Both look only at what is already read.
namespace mpui_impl {
struct State;

enum QuickOpen { kQuickClosed, kQuickFind, kQuickNews };
// The argument of kQuickAct: a button, or a row of what is open from kQkRow on.
enum QuickClick { kQkFind, kQkNews, kQkClose, kQkRow };

struct QuickScreen {
	int open = kQuickClosed;
	std::string text;
	// The row the keyboard is on.
	int row = 0;
};

// Under g_lock.
void QuickAction(int arg);
// The arrows, Return and Escape while one is open, and Ctrl+K at any time; false for a key that is not its own.
bool QuickKey(WPARAM key, bool ctrl);
void QuickEdited();
// Before each frame: what is open closes when the screen under it is no longer the lobby's.
void QuickFrame();

// Between the buttons of the header, "Back" included.
constexpr int kQuickGap = 8;
// The buttons, left of `right`: returns where they start. `room` is what they can take.
int PaintQuickButtons(ui::Painter &p, const State &st, int right, int y, int room);
void PaintQuick(ui::Painter &p, const State &st);
}
