// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/league.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "ui/emptystate.h"
#include "ui/leaguemastery.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/scrollpane.h"

namespace mpui_impl {
namespace {

const UINT kLeft = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, kMiddle = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

std::string WinsText(int wins) { return wins == 1 ? Tr("1 win") : TrFmt("%s wins", {std::to_string(wins)}); }

// The name in the big type, smaller when it does not fit.
void Title(Painter &p, int x, int y, int w, int h, const std::string &text, int size, COLORREF ink)
{
	p.raw = true;
	for (;; size -= 2) {
		Display(p, size);
		if (size <= 26 || p.CapsWidth(text, 1) <= w) break;
	}
	p.TextCaps(x, y, w, h, text, ink, kLeft, 1);
	p.raw = false;
}

}

void PaintMasteryGrid(Painter &p, const State &st, const LeagueMeView &me, int x, int y, int w, int h)
{
	const int mx = st.mouseX, my = st.mouseY;
	const std::vector<LeagueCivMastery> list = LeagueMasteryShown(me.me);
	if (list.empty()) {
		if (!me.loaded) return;
		PaintEmptyState(p, x, y, w, h, Tr("The league server does not count the mastery yet."), -1, -1, {}, EmptyArt::Crown);
		return;
	}
	const int columns = w >= 520 ? 4 : 3, rows = (static_cast<int>(list.size()) + columns - 1) / columns, rowH = std::max(116, std::min(168, h / std::min(rows, 2)));
	PaneSpec spec;
	spec.id = kPaneMastery;
	spec.x = x + 1;
	spec.y = y;
	spec.w = w - 2;
	spec.h = h;
	spec.contentH = rows * rowH > h + 2 ? rows * rowH : h;
	spec.drag = &st.dropBar;
	spec.mx = mx;
	spec.my = my;
	ScrollPane pane(p, spec, st.scrolls.Of(kPaneMastery));
	for (size_t i = 0; i < list.size(); i++) {
		const LeagueCivMastery &c = list[i];
		const LeagueMastery &m = c.mastery;
		const int col = static_cast<int>(i) % columns, row = static_cast<int>(i) / columns;
		const int cx = x + 1 + (w - 2) * col / columns, cw = x + 1 + (w - 2) * (col + 1) / columns - cx, cy = pane.Top() + row * rowH;
		if (!pane.Shows(cy, rowH)) continue;
		if (p.Hover(cx, cy, cw, rowH, mx, my)) p.Fill(cx, cy, cw, rowH, pal::raised);
		if (col) p.Fill(cx, cy, 1, rowH, pal::hairline);
		if (row) p.Fill(cx, cy, cw, 1, pal::hairline);
		const int coin = std::min(rowH - 56, cw - 24), top = cy + (rowH - coin - 42) / 2;
		DrawMasteryBadge(p, cx + (cw - coin) / 2, top, coin, c.civ, m, !m.present);
		Body(p, 16, true);
		const std::string name = LeagueCivName(c.civ);
		p.raw = true;
		if (p.TextWidth(name) > cw - 12) Body(p, 14, true);
		p.raw = false;
		RawText(p, cx + 5, top + coin + 6, cw - 10, 22, name, m.present ? pal::text : pal::caption, kMiddle);
		const int bw = std::min(cw - 32, 128);
		PaintMasteryBar(p, cx + (cw - bw) / 2, top + coin + 34, bw, 5, m, c.seasonWins);
		HoverMastery(p, cx + (cw - coin) / 2, top, coin, c.civ, m, mx, my);
		p.AddHit(cx, cy, cw, rowH, kRankedAct, kRkMastery + static_cast<int>(i));
	}
}

void PaintMasteryDialog(Painter &p, const State &st)
{
	const std::string &civ = st.ranked.masteryCiv;
	const auto me = LeagueMeShared();
	LeagueCivMastery c;
	for (const LeagueCivMastery &o : LeagueMasteryShown(me->me)) {
		if (o.civ == civ) c = o;
	}
	const LeagueMastery &m = c.mastery;
	const int mx = st.mouseX, my = st.mouseY;
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, std::min(1100, st.viewW - 60), std::min(612, st.viewH - 60), std::string());
	// Outside of it a click closes it.
	p.AddHit(0, 0, st.viewW, st.viewH, kRankedAct, kRkMasteryClose);
	p.AddHit(d.x, d.y, d.w, d.h, kNone);
	const int heroH = d.h * 54 / 100;
	DrawCivLandscape(p, d.x + 1, d.y + 1, d.w - 2, heroH, civ);
	const int coin = std::min(heroH - 94, d.w * 22 / 100), left = d.x + 52;
	DrawMasteryBadge(p, left, d.y + (heroH - coin) / 2, coin, civ, m, !m.present);

	const int tx = left + coin + 42, tw = std::min(600, d.x + d.w - 90 - tx);
	int y = d.y + (heroH - 222) / 2;
	const COLORREF ink = LeagueMasteryInk(m.level);
	Title(p, tx, y, tw, 84, LeagueCivName(civ), 78, pal::text);
	y += 88;
	if (m.present) Title(p, tx, y, tw, 44, LeagueMasteryLabel(m), 40, ink);
	y += 66;
	Body(p, 18);
	RawText(p, tx, y, tw / 2, 26, WinsText(m.wins), pal::text, kLeft);
	if (!m.present || m.nextWins >= 0) RawText(p, tx + tw / 3, y, tw - tw / 3, 26, LeagueMasteryNextText(m), pal::text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	PaintMasteryBar(p, tx, y + 34, tw, 12, m, c.seasonWins);

	// The way up: every level with the wins it takes, and the Maestro that comes next.
	const int steps = kLeagueMasteryTop + 2, ix = d.x + 40, iw = d.w - 80, foot = d.y + heroH, footH = d.y + d.h - foot;
	const int size = std::min({98, footH - 96, iw / steps - 24}), cy = foot + (footH - size - 62) / 2;
	const auto wins = [&](int i) {
		if (i <= kLeagueMasteryTop) return LeagueMasteryWins(i);
		return m.Top() && m.nextWins > 0 ? m.nextWins : LeagueMasteryWins(kLeagueMasteryTop) + kLeagueMasterStep;
	};
	const auto has = [&](int i) { return m.present && (i ? m.wins >= wins(i) : true); };
	const auto middle = [&](int i) { return ix + iw * (2 * i + 1) / (2 * steps); };
	for (int i = 0; i + 1 < steps; i++) {
		// From this one to the next, gold as far as the wins have come.
		const int from = middle(i), span = middle(i + 1) - from, low = i == kLeagueMasteryTop && m.Top() ? m.levelWins : wins(i), high = wins(i + 1);
		const double part = has(i + 1) ? 1 : has(i) && high > low ? std::max(0.0, std::min(1.0, static_cast<double>(m.wins - low) / (high - low))) : 0;
		p.Fill(from + size / 2, cy + size / 2 - 2, span - size, 4, pal::lineStrong);
		p.Fill(from + size / 2, cy + size / 2 - 2, static_cast<int>((span - size) * part), 4, LeagueMasteryInk(kLeagueMasteryTop));
	}
	for (int i = 0; i < steps; i++) {
		LeagueMastery step;
		step.present = true;
		step.level = std::min(i, kLeagueMasteryTop);
		step.master = i < kLeagueMasteryTop ? 0 : i == kLeagueMasteryTop ? 1 : std::max(1, m.master) + 1;
		const int cx = middle(i), cw = iw / steps;
		DrawMasteryBadge(p, cx - size / 2, cy, size, civ, step, !has(i));
		Body(p, 17, true);
		RawText(p, cx - cw / 2, cy + size + 12, cw, 24, LeagueMasteryLabel(step), has(i) ? pal::text : pal::caption, kMiddle);
		Body(p, 16);
		RawText(p, cx - cw / 2, cy + size + 36, cw, 24, i ? WinsText(wins(i)) : Tr("The first game"), pal::caption, kMiddle);
	}
	const int bx = d.x + d.w - 62, by = d.y + 18;
	const bool hot = p.Hover(bx, by, 44, 44, mx, my);
	p.Fill(bx, by, 44, 44, hot ? pal::red : pal::bg);
	PaintStrokes(p, bx + 10, by + 10, 24, {{6, 6, 18, 18}, {18, 6, 6, 18}}, 2, pal::text);
	p.AddHit(bx, by, 44, 44, kRankedAct, kRkMasteryClose);
}

}
