// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/emptystate.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/leagueui.h"
#include "ui/ornaments.h"
#include "ui/widgets.h"

using namespace ui;

namespace {

// The three steps of the winners, empty: second, first and third, each in its metal.
void PaintPodium(Painter &p, int cx, int y, int h)
{
	static const struct {
		LeagueMetal metal;
		const char *place;
		int tall;
	} kSteps[] = {{LeagueMetal::Silver, "2", 68}, {LeagueMetal::Gold, "1", 92}, {LeagueMetal::Bronze, "3", 50}};
	const int w = h * 48 / 100, gap = std::max(2, h / 40), left = cx - (3 * w + 2 * gap) / 2;
	for (int i = 0; i < 3; i++) {
		const int sh = h * kSteps[i].tall / 100, x = left + i * (w + gap), top = y + h - sh, edge = std::max(2, h / 32);
		const COLORREF ink = LeagueMetalInk(kSteps[i].metal);
		PaintTint(p, x, top, w, sh, ink, 70);
		p.Fill(x, top, w, edge, ink);
		SelectObject(p.dc, BrandFont(BrandFace::Display, h * 26 / 100, p.s));
		p.raw = true;
		p.TextCaps(x, top + edge, w, h * 42 / 100, kSteps[i].place, ink, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 0);
		p.raw = false;
	}
}

// Three of the game's people side by side, the one in the middle in front.
void PaintTrio(Painter &p, int cx, int y, int h, bool warriors)
{
	const char *const kWarriors[] = {"axeman", "legionary", "noble"}, *const kLeaders[] = {"gaul", "caesar", "hannibal"};
	const char *const *who = warriors ? kWarriors : kLeaders;
	const int tall = std::min(h, 152), side = tall * 80 / 100, off = GameArtWidth(tall) / 2 + GameArtWidth(side) / 2 - tall / 14;
	const int foot = y + (h + tall) / 2;
	for (const int i : {0, 2}) DrawGameArt(p, cx + (i - 1) * off - GameArtWidth(side) / 2, foot - side - tall / 20, side, who[i]);
	DrawGameArt(p, cx - GameArtWidth(tall) / 2, foot - tall, tall, who[1]);
}

void PaintEmpty(Painter &p, int x, int y, int w, int h, std::string line, int mx, int my, const EmptyButton &button, EmptyArt art, const char *picture)
{
	const std::string said = line;
	const bool raw = p.raw;
	if (!line.empty() && line.back() == '.') line.pop_back();
	const bool press = !button.label.empty(), low = h < 240;
	const int buttonH = press ? (low ? 40 : 44) : 0, buttonGap = press ? (low ? 10 : 24) : 0, room = w - 40;
	int mark = std::min({210, h * 42 / 100, w * 46 / 100});
	int size = mark >= 150 ? 46 : mark >= 90 ? 34 : 26;
	for (;; size -= 2) {
		SelectObject(p.dc, BrandFont(BrandFace::Display, size, p.s));
		if (size <= 20 || p.CapsWidth(line, 1) <= room) break;
	}
	std::vector<std::wstring> wrapped;
	if (p.CapsWidth(line, 1) > room) {
		p.Font(0);
		p.raw = true;
		wrapped = p.WrapLines(said, 0, room);
		p.raw = false;
	}
	constexpr int kWrapH = 24;
	const int lineH = wrapped.empty() ? size + (low ? 4 : 8) : static_cast<int>(wrapped.size()) * kWrapH, markPad = low ? 8 : 20;
	// What the line and the button leave of a low card.
	mark = std::min(mark, h - 16 - markPad - lineH - buttonGap - buttonH);
	if (mark < 44) mark = 0;
	const int markGap = mark ? markPad : 0;
	const bool rule = mark >= 90 && wrapped.empty();
	const int ruleGap = rule ? 14 : 0, ruleH = rule ? 9 : 0;
	const int total = mark + markGap + lineH + ruleGap + ruleH + buttonGap + buttonH, cx = x + w / 2;
	int cy = y + std::max(0, (h - total) / 2);
	if (mark) {
		// The light stays inside the card it is painted on.
		const int r = std::min({mark * 9 / 10, w / 2, cy + mark / 2 - y, y + h - cy - mark / 2});
		if (r > mark / 3) DrawClanGlow(p, cx, cy + mark / 2, r);
		if (picture) DrawGameArtAt(p, cx, cy + mark / 2, std::min(mark, 152), picture);
		else if (art == EmptyArt::Mark) PaintIsotype(p, cx, cy + mark / 2, mark, 225);
		else if (art == EmptyArt::Podium) PaintPodium(p, cx, cy, mark);
		else PaintTrio(p, cx, cy, mark, art == EmptyArt::Swords);
		cy += mark + markGap;
	}
	if (wrapped.empty()) {
		SelectObject(p.dc, BrandFont(BrandFace::Display, size, p.s));
		p.raw = true;
		p.TextCaps(x + 20, cy, room, lineH, line, mark ? pal::text : pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
		p.raw = false;
	}
	else {
		p.Font(0);
		p.raw = true;
		p.TextWrapped(x + 20, cy, room, lineH, said, pal::textDim, DT_CENTER);
		p.raw = false;
	}
	p.raw = raw;
	cy += lineH + ruleGap;
	if (rule) {
		const int rw = std::min(room, mark * 3 / 2);
		PaintOrnament(p, kOrnamentRule, cx - rw / 2, cy, rw, ruleH, pal::red);
	}
	cy += ruleH + buttonGap;
	if (!press) return;
	p.Font(4);
	const int bw = std::min(room, std::max(180, p.CapsWidth(button.label, 1) + 48));
	p.Button(cx - bw / 2, cy, bw, buttonH, button.label, button.action, button.arg, mx, my, button.enabled, false);
}

}

void PaintEmptyState(Painter &p, int x, int y, int w, int h, std::string line, int mx, int my, const EmptyButton &button, EmptyArt art)
{
	PaintEmpty(p, x, y, w, h, std::move(line), mx, my, button, art, nullptr);
}

void PaintEmptyThing(Painter &p, int x, int y, int w, int h, std::string line, const char *picture, int mx, int my, const EmptyButton &button)
{
	PaintEmpty(p, x, y, w, h, std::move(line), mx, my, button, EmptyArt::Mark, picture);
}
