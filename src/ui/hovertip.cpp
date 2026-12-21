// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/hovertip.h"

#include "core/uiport.h"
#include "ui/widgets.h"

using namespace ui;

namespace {
// How long the mouse rests on an option before its box, and how long without the option is another visit.
const DWORD kRestMs = 350, kAwayMs = 200;

struct Tip {
	bool show = false, raw = false;
	int x = 0, y = 0, h = 0;
	std::string title, text;
};
Tip g_tip;
Tip g_last;
DWORD g_since = 0;
// When the screens began to be painted with no option under the mouse; 0 while there is one.
DWORD g_left = 0;
}

void HoverTip(Painter &p, int x, int y, int w, int h, int mx, int my, const std::string &title, const std::string &text)
{
	if (text.empty() || !p.Hover(x, y, w, h, mx, my)) return;
	g_tip = {true, p.raw, x, y, h, title, text};
}

void ClearHoverTip() { g_tip.show = false; }

void PaintHoverTip(Painter &p, int screenW, int screenH)
{
	const DWORD now = GetTickCount();
	if (!g_tip.show) {
		if (!g_left) g_left = now | 1;
		return;
	}
	g_tip.show = false;
	const bool same = g_last.x == g_tip.x && g_last.y == g_tip.y && g_last.title == g_tip.title && (!g_left || now - g_left < kAwayMs);
	if (!same) g_since = now;
	g_last = g_tip;
	g_left = 0;
	if (now - g_since < kRestMs) {
		// With the menu and the mouse still the game paints no frame of its own.
		UiWakeGameThread();
		return;
	}
	const bool raw = p.raw;
	p.raw = g_tip.raw;
	PaintTipBox(p, g_tip.x, g_tip.y + g_tip.h + 6, g_tip.h + 12, g_tip.title, pal::redText, {{g_tip.text, pal::body}}, screenW, screenH);
	p.raw = raw;
}
