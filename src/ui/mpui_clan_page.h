// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <mutex>
#include <string>

#include "ui/clantextview.h"
#include "ui/mpui_clans.h"

// The front page of a clan under the mouse and the keyboard, to read and to write (its painter: mpui_paint_clan_page.cpp).
namespace mpui_impl {

// What the last frame set on screen, which the mouse and the keys ask where things are. The painter holds the lock while it paints.
struct ClanTextShown {
	std::mutex mx;
	ui::ClanTextView view;
};
ClanTextShown &ClanTextOnScreen();
// Around the text in its pane.
const int kClanTextPad = 28;

// The draft starts as the page is.
void ClanWriteBegin();
void ClanWriteTool(int tool);
// What the text of the draft gives in place of the emoji panel's room chat.
void ClanWriteEmoji(int arg);
// The colour of what is chosen, a picture of the game at the caret, and the page to begin with, whose text is ClanTemplateText.
void ClanWriteColour(int hue);
void ClanWritePicture(int picture);
void ClanWriteTemplate(int which);
std::string ClanTemplateText(int which);
// False, and why on screen, for a page the server would not take.
bool ClanWriteFits();
void ClanWriteSend();
// WM_CHAR and WM_KEYDOWN with the keyboard on the text; false for what a field of one line does as well.
bool ClanWriteKey(UINT msg, WPARAM key);
// Copying and choosing in the text being read.
bool ClanReadKey(WPARAM key, bool ctrl);

void ClanTextDown(POINT at, bool twice);
void ClanTextMove(POINT at);
void ClanTextUp(POINT at);
// Before each frame: the text scrolls with a choice taken past its edge and with the caret.
void ClanTextFrame();
}
