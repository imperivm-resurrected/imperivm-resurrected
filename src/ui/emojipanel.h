// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstddef>
#include <string>
#include <vector>

#include "ui/scrollpane.h"
#include "ui/textedit.h"
#include "ui/uikit.h"

// The panel of emojis and gestures over the field of a chat, the room's and the match's: a tab for the recent ones, one for the gestures
// and one for each category of emojis.
namespace ui {

struct EmojiPanel {
	bool open = false;
	int tab = 0;
	// What the tab of the recent ones shows: as they were when the panel opened, so nothing moves under the mouse.
	std::vector<std::wstring> recent;
};

constexpr int kPaneEmojis = kPaneIdBase + 0x50;
constexpr int kEmojiPanelW = 464, kEmojiPanelH = 336;

struct EmojiPanelSpec {
	int x = 0, y = 0;
	int mx = -10000, my = -10000;
	// How far down its list is scrolled (the pane kPaneEmojis) and the drag of its bar.
	int scroll = 0;
	ScrollDrag bar;
	// The hits it leaves: nothing under the mouse, a tab (its number), an emoji (what EmojiPanelPick takes) and a recent one to take out
	// of the recent ones (what EmojiPanelForget takes).
	int blankAction = 0, tabAction = 0, pickAction = 0, forgetAction = 0;
};

// Has the panel's first page drawn by the time it is opened.
void WarmEmojiPanel(Painter &p);
void PaintEmojiPanel(Painter &p, const EmojiPanel &panel, const EmojiPanelSpec &spec);
// The smiling face of the button that opens it, in the middle of its box.
void PaintEmojiButtonFace(Painter &p, int x, int y, int w, int h, int side);

void EmojiPanelOpen(EmojiPanel &panel);
// Puts the emoji or gesture of a hit into the text being written, whole or not at all: an emoji of several characters cut by the limit
// would be another one.
void EmojiPanelPick(const EmojiPanel &panel, int arg, std::string &text, EditState &edit, size_t maxBytes);
// Takes one out of the recent ones, or all of them.
void EmojiPanelForget(EmojiPanel &panel, int arg);

// A message without its gestures past the most one can carry: nobody fills the chat with them.
std::string WithFewGestures(const std::string &text);

}
