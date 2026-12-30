// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/pager.h"

#include <algorithm>
#include <string>

#include "ui/uikit.h"

namespace ui {
namespace {
constexpr int kStep = 36, kGap = 6;
// What stands for the pages left out.
constexpr int kSkipped = -1;

// The first, the last and those around the one shown, in seven places or, with no room for them, in five: always as many while there are
// more pages than that, so the arrows stay under the mouse. With less room than that, the one shown alone.
std::vector<int> PlacesOf(const Pager &g, int room)
{
	std::vector<int> out;
	const auto fits = [room](int places) { return (places + 2) * kStep + (places + 1) * kGap <= room; };
	const int most = fits(7) ? 7 : 5;
	if (!g.pages || !fits(std::min(g.pages, most))) return {g.page};
	if (g.pages <= most) {
		for (int i = 0; i < g.pages; i++) out.push_back(i);
		return out;
	}
	const int side = (most - 5) / 2, from = std::max(1, std::min(g.page - side, g.pages - most + 2)), to = std::min(g.pages - 2, std::max(g.page + side, most - 3));
	out.push_back(0);
	if (from > 1) out.push_back(kSkipped);
	for (int i = from; i <= to; i++) out.push_back(i);
	if (to < g.pages - 2) out.push_back(kSkipped);
	out.push_back(g.pages - 1);
	return out;
}
}

void PaintPager(Painter &p, int x, int y, int w, const Pager &g, int action, const std::function<int(int)> &arg, int mx, int my, int above)
{
	if (!g.Shown()) return;
	if (p.panes) {
		PaneArea area;
		area.r = p.R(x, y - above, w, above + kPagerH);
		if (p.bounded) IntersectRect(&area.r, &area.r, &p.bounds);
		OffsetRect(&area.r, p.ox, p.oy);
		area.turn = action;
		if (!g.busy && g.page > 0) area.back = arg(g.page - 1);
		if (!g.busy && g.Next() != g.page) area.on = arg(g.page + 1);
		p.panes->push_back(area);
	}
	const std::vector<int> places = PlacesOf(g, w - 8);
	const int n = static_cast<int>(places.size()), total = (n + 2) * kStep + (n + 1) * kGap, by = y + (kPagerH - kStep) / 2;
	p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	int bx = x + (w - total) / 2;
	const auto place = [&](int to, bool on, bool enabled, const std::function<void(COLORREF)> &draw) {
		const bool hot = enabled && !on && p.Hover(bx, by, kStep, kStep, mx, my);
		if (on || hot) p.Fill(bx, by, kStep, kStep, on ? pal::wellOn : pal::wellHover);
		if (on) p.Fill(bx, by + kStep - 2, kStep, 2, pal::red);
		draw(!enabled ? pal::disabled : on || hot ? pal::text : pal::textDim);
		if (enabled && !on) p.AddHit(bx, by, kStep, kStep, action, arg(to));
		bx += kStep + kGap;
	};
	place(g.page - 1, false, g.page > 0 && !g.busy, [&](COLORREF c) { p.ArrowLeft(bx + 14, by + 11, 8, 14, c); });
	for (const int to : places) {
		if (to == kSkipped) {
			p.Font(3);
			p.Text(bx, by, kStep, kStep, "\xE2\x80\xA6", pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			bx += kStep + kGap;
			continue;
		}
		place(to, to == g.page, !g.busy, [&](COLORREF c) {
			p.Font(4);
			p.Text(bx, by, kStep, kStep, std::to_string(to + 1), c, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		});
	}
	place(g.page + 1, false, g.Next() != g.page && !g.busy, [&](COLORREF c) { p.ArrowRight(bx + 14, by + 11, 8, 14, c); });
}

namespace {
const PaneArea *TableAt(const std::vector<PaneArea> &panes, POINT at)
{
	for (auto a = panes.rbegin(); a != panes.rend(); ++a) {
		if (a->turn >= 0 && PtInRect(&a->r, at)) return &*a;
	}
	return nullptr;
}

PagerTurn Turned(const PaneArea &a, const std::vector<Hit> &hits, bool back)
{
	PagerTurn t;
	t.over = true;
	const int arg = back ? a.back : a.on;
	if (arg < 0) return t;
	for (const Hit &h : hits) {
		if (h.action != a.turn || h.arg != arg) continue;
		t.action = a.turn;
		t.arg = arg;
		break;
	}
	return t;
}
}

PagerTurn PagerWheel(const std::vector<PaneArea> &panes, const std::vector<Hit> &hits, POINT at, int delta, int &rest)
{
	const PaneArea *a = TableAt(panes, at);
	if (!a) return PagerTurn();
	PagerTurn still;
	still.over = true;
	const int steps = WheelSteps(rest, delta);
	return steps ? Turned(*a, hits, steps > 0) : still;
}

PagerTurn PagerKey(const std::vector<PaneArea> &panes, const std::vector<Hit> &hits, POINT at, WPARAM key)
{
	const PaneArea *a = TableAt(panes, at);
	for (size_t i = 0; !a && i < panes.size(); i++) {
		if (panes[i].turn >= 0) a = &panes[i];
	}
	return a ? Turned(*a, hits, key == VK_PRIOR) : PagerTurn();
}

}
