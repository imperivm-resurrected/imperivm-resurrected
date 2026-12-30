// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/contextmenu.h"

#include <algorithm>

namespace ui {
namespace {

const int kLineH = 34, kRuleH = 11, kHeadingH = 28, kPad = 6, kSide = 16, kTickW = 26;

int HeightOf(const MenuLine &l) { return l.action >= 0 ? kLineH : l.text.empty() ? kRuleH : kHeadingH; }

bool Usable(const MenuLine &l) { return l.action >= 0 && l.enabled; }

}

void PaintContextMenu(Painter &p, const ContextMenu &menu, int viewW, int viewH, int pickAction, int closeAction, int mx, int my)
{
	if (!menu.open || menu.lines.empty()) return;
	p.noHover = false;
	bool ticks = false;
	int w = menu.headH ? 260 : 220, h = 2 * kPad + menu.headH;
	p.raw = true;
	for (const MenuLine &l : menu.lines) {
		p.Font(l.action >= 0 ? 0 : 4);
		w = std::max(w, p.TextWidth(l.text) + 2 * kSide + (l.ticks ? kTickW : 0) + 12);
		ticks = ticks || l.ticks;
		h += HeightOf(l);
	}
	w = std::min(w, 420);
	const int x = std::max(8, std::min<int>(menu.at.x, viewW - 8 - w));
	// Above the mouse when there is no room under it.
	const int y = std::max<int>(8, menu.at.y + h > viewH - 8 ? std::min<int>(menu.at.y, viewH - 8) - h : menu.at.y);
	p.hits->clear();
	if (p.panes) p.panes->clear();
	p.AddHit(0, 0, viewW, viewH, closeAction, 0);
	p.Fill(x + 4, y + 4, w, h, pal::shadow);
	p.Fill(x, y, w, h, pal::panel);
	p.Frame(x, y, w, h, pal::edge);
	p.AddHit(x, y, w, h, -1, 0);
	int ly = y + kPad;
	if (menu.headH && menu.head) {
		p.raw = false;
		menu.head(p, x + kSide, ly, w - 2 * kSide);
		p.raw = true;
		p.Fill(x + 1, ly + menu.headH - 6, w - 2, 1, pal::hairline);
		ly += menu.headH;
	}
	for (size_t i = 0; i < menu.lines.size(); i++) {
		const MenuLine &l = menu.lines[i];
		const int lh = HeightOf(l);
		if (l.action < 0) {
			if (l.text.empty()) p.Fill(x + kSide, ly + lh / 2, w - 2 * kSide, 1, pal::hairline);
			else {
				p.Font(4);
				p.TextCaps(x + kSide, ly, w - 2 * kSide, lh, l.text, pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
			}
			ly += lh;
			continue;
		}
		const bool hot = l.enabled && (p.Hover(x + 1, ly, w - 2, lh, mx, my) || menu.key == static_cast<int>(i));
		if (hot) p.Fill(x + 1, ly, w - 2, lh, pal::raised);
		if (hot) p.Fill(x + 1, ly, 3, lh, pal::red);
		const COLORREF ink = !l.enabled ? pal::disabled : l.bad ? pal::redText : hot ? pal::text : pal::body;
		if (l.ticks) {
			const int side = 16, tx = x + kSide, ty = ly + (lh - side) / 2;
			p.Fill(tx, ty, side, side, l.ticked ? pal::red : pal::field);
			p.Frame(tx, ty, side, side, l.ticked ? pal::red : pal::edge);
			if (l.ticked) {
				p.Line(tx + 3, ty + 8, tx + 7, ty + 12, pal::onRed, 2);
				p.Line(tx + 6, ty + 12, tx + 13, ty + 4, pal::onRed, 2);
			}
		}
		p.Font(0);
		const int in = ticks ? kTickW : 0;
		p.Text(x + kSide + in, ly, w - 2 * kSide - in, lh, l.text, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		if (l.enabled) p.AddHit(x + 1, ly, w - 2, lh, pickAction, static_cast<int>(i));
		ly += lh;
	}
	p.raw = false;
}

void ContextMenuKey(ContextMenu &menu, WPARAM key)
{
	const int n = static_cast<int>(menu.lines.size());
	if (key != VK_UP && key != VK_DOWN && key != VK_HOME && key != VK_END) return;
	const int step = key == VK_UP || key == VK_END ? -1 : 1;
	int at = key == VK_HOME || (key == VK_DOWN && menu.key < 0) ? -1 : key == VK_END || (key == VK_UP && menu.key < 0) ? n : menu.key;
	for (int i = 0; i < n; i++) {
		at = ((at + step) % n + n) % n;
		if (Usable(menu.lines[at])) {
			menu.key = at;
			return;
		}
	}
}

}
