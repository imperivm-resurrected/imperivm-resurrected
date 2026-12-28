// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "core/clanlife.h"
#include "core/clans.h"
#include "i18n/tr.h"
#include "net/leagueclient_clans.h"
#include "ui/clanframeart.h"
#include "ui/coverart.h"
#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/hovertip.h"
#include "ui/leagueui.h"
#include "ui/mpui_clans.h"
#include "ui/mpui_clans_kit.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/scrollpane.h"

using namespace mpui_impl;
using namespace mpui_impl::clans_kit;

// The levels of a clan: how far it is from the next one, and what each of them gives, on show or to try on.
namespace mpui_impl {
namespace {

const COLORREF kGold = RGB(0xd9, 0xb0, 0x4a);
const int kNameH = 34;

bool Mine(const ClansView &v, const ClanRow &r) { return v.mine.clan.Present() && r.id == v.mine.clan.row.id; }

// The picture of a prize in a box, as the clan would wear it.
void PaintPrize(Painter &p, const ClanRow &r, int level, int x, int y, int w, int h, bool locked)
{
	if (level == kClanWarPrize) {
		DrawClanFramed(p, x + (w - ClanFramedWidth(h)) / 2, y, h, ClanDressed(r), ClanFrame::Conqueror, r.level);
		return;
	}
	const ClanPrize &prize = ClanPrizeOf(level);
	switch (prize.look) {
	case ClanLook::Backdrop: DrawLandscape(p, x, y, w, h, ClanLandscape(level), locked ? LandscapeLook::Locked : LandscapeLook::Whole); break;
	case ClanLook::Frame: {
		const int fh = std::min(h - 4, (w - 8) * kClanFrameH / kClanFrameW);
		DrawClanFramed(p, x + (w - ClanFramedWidth(fh)) / 2, y + (h - fh) / 2, fh, ClanDressed(r), ClanFrameFrom(prize.id), level);
		break;
	}
	case ClanLook::Ink: BigName(p, x + 10, y, w - 20, h, r.name, std::min(32, h / 2), kMiddle, ClanInkOf(level)); break;
	case ClanLook::Metal: {
		const int eh = std::min(h - 18, 92);
		DrawClanEmblem(p, x + (w - ClanEmblemWidth(eh)) / 2, y + (h - eh) / 2, eh, ClanEmblemIn(r.emblem, ClanMetalOf(level)));
		break;
	}
	}
}

void PaintTile(Painter &p, const State &st, const ClanPage &page, int level, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const ClanRow &r = page.row;
	const bool mine = Mine(v, r), has = r.level >= level, next = level == r.level + 1, on = ClanWears(r, level), tried = mine && st.clans.trying == level;
	const bool hot = mine && !v.busy && p.Hover(x, y, w, h, st.mouseX, st.mouseY);
	if (on || hot) p.Fill(x, y, w, h, on ? pal::selected : pal::raised);
	PaintPrize(p, r, level, x, y, w, h - kNameH, !has && !next);
	if (!has && !next && ClanPrizeOf(level).look != ClanLook::Backdrop) PaintVeil(p, x, y, w, h - kNameH, pal::panel, 158);
	const std::string number = std::to_string(level);
	p.Fill(x, y, 32, 28, pal::bg);
	Display(p, 21);
	RawText(p, x, y, 32, 28, number, has || next ? kGold : pal::caption, kMiddle);
	Body(p, 15, true);
	const std::string name = Tr(ClanPrizeOf(level).name);
	p.raw = true;
	if (p.TextWidth(name) > w - 22 - (on ? 24 : 0)) Body(p, 13, true);
	p.raw = false;
	RawText(p, x + 12, y + h - kNameH, w - 18 - (on ? 24 : 0), kNameH, name, next ? kGold : has ? pal::text : pal::caption, kLeft);
	if (on) {
		PaintStrokes(p, x + w - 30, y + h - kNameH + 6, 20, {{4, 13, 10, 19}, {10, 19, 21, 7}}, 3, pal::ok);
		p.Fill(x, y + h - 3, w, 3, pal::red);
	}
	if (next) {
		p.Frame(x, y, w, h, kGold);
		p.Frame(x + 1, y + 1, w - 2, h - 2, kGold);
	}
	if (tried) {
		p.Frame(x, y, w, h, pal::text);
		p.Frame(x + 1, y + 1, w - 2, h - 2, pal::text);
	}
	if (mine && !v.busy) p.AddHit(x, y, w, h, kClanAct, ClanArg(kClPrize, level));
}

// After the last prize: that there is no end, and the frame that only a month's war gives.
void PaintBeyond(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const ClanRow &r = page.row;
	const bool mine = Mine(v, r), on = ClanWears(r, kClanWarPrize), tried = mine && st.clans.trying == kClanWarPrize;
	const int from = std::max(kClanPrizes, r.level) + 1, ww = std::min(w / 2, 330), wx = x + w - ww;
	const std::string numbers = std::to_string(from) + " \xC2\xB7 " + std::to_string(from + 1) + " \xC2\xB7 " + std::to_string(from + 2) + " ...";
	Display(p, 28);
	p.raw = true;
	const int nw = p.TextWidth(numbers) + 6;
	p.raw = false;
	RawText(p, x + 24, y, nw, h, numbers, kGold, kLeft);
	Body(p, 16);
	RawText(p, x + 24 + nw + 12, y, wx - (x + 24 + nw + 12) - 12, h, Tr("The level keeps rising"), pal::caption, kLeft);
	const bool hot = mine && !v.busy && p.Hover(wx, y, ww, h, st.mouseX, st.mouseY);
	if (on || hot) p.Fill(wx, y, ww, h, on ? pal::selected : pal::raised);
	p.Fill(wx, y, 1, h, pal::hairline);
	PaintPrize(p, r, kClanWarPrize, wx + 12, y + 3, 64, h - 6, false);
	if (!page.champion) PaintVeil(p, wx + 12, y + 1, 64, h - 2, pal::panel, 130);
	Body(p, 15, true);
	RawText(p, wx + 86, y + h / 2 - 21, ww - 120, 22, Tr("Frame of the conqueror"), page.champion ? pal::text : pal::caption, kLeft);
	p.Font(3);
	RawText(p, wx + 86, y + h / 2, ww - 120, 20, Tr("Win a month of the war"), pal::caption, kLeft);
	if (on) {
		PaintStrokes(p, wx + ww - 32, y + h / 2 - 10, 20, {{4, 13, 10, 19}, {10, 19, 21, 7}}, 3, pal::ok);
		p.Fill(wx, y + h - 3, ww, 3, pal::red);
	}
	if (tried) p.Frame(wx, y, ww, h, pal::text);
	if (mine && !v.busy) p.AddHit(wx, y, ww, h, kClanAct, ClanArg(kClPrize, kClanWarPrize));
}

}

ClanRow ClanTrying(const State &st, const ClanRow &r)
{
	ClanRow out = r;
	const int level = st.clans.trying;
	if (!level || !st.clans.view || !Mine(*st.clans.view, r)) return out;
	if (level == kClanWarPrize) {
		out.frame = ClanFrame::Conqueror;
		return out;
	}
	const ClanPrize &prize = ClanPrizeOf(level);
	switch (prize.look) {
	case ClanLook::Frame: out.frame = ClanFrameFrom(prize.id); break;
	case ClanLook::Backdrop: out.backdrop = level; break;
	case ClanLook::Ink: out.ink = level; break;
	case ClanLook::Metal: out.metal = level; break;
	}
	return out;
}

namespace clans_kit {

int PaintLevelStrip(Painter &p, const State &st, const ClanPage &page, int x, int y, int w)
{
	const ClanRow &r = page.row;
	const int h = kLevelStripH, mid = y + h / 2, span = page.levelTo - page.levelFrom, got = std::max(0, std::min(span, r.xp - page.levelFrom)), next = r.level + 1;
	const std::string name = TrFmt("Level %s", {std::to_string(r.level)});
	Display(p, 58);
	p.raw = true;
	const int nw = p.CapsWidth(name, 1) + 4;
	p.TextCaps(x + 24, y, nw, h, name, pal::text, kLeft, 1);
	p.raw = false;
	const bool prize = next <= kClanPrizes;
	const int rightW = w < 640 ? 0 : prize ? 300 : 110, bx = x + 24 + nw + 26, bw = x + w - 24 - rightW - bx;
	Body(p, 17);
	const int artH = 34, artW = GameArtWidth(artH) + 2;
	DrawGameArt(p, bx - 3, mid - 21 - artH / 2, artH, "experience", GameArtLook::Cut);
	RawText(p, bx + artW, mid - 34, bw / 2 - artW, 26, Thousands(got) + " / " + Thousands(span), pal::text, kLeft);
	RawText(p, bx + bw / 2, mid - 34, bw - bw / 2, 26, TrFmt("%s more", {Thousands(span - got)}), pal::textDim, kRight);
	p.Fill(bx, mid, bw, 12, pal::shadow);
	p.Fill(bx, mid, span > 0 ? static_cast<int>(static_cast<int64_t>(bw) * got / span) : bw, 12, kGold);
	HoverTip(p, x, y, w - rightW, h, st.mouseX, st.mouseY, Tr("Level of the clan"), Tr("The league and cup games of its members, its battles and the errands of the week make it grow."));
	if (!rightW) return h;
	const int rx = x + w - rightW;
	p.Fill(rx, y + 20, 1, h - 40, pal::hairline);
	if (!prize) {
		Display(p, 52);
		RawText(p, rx, y, rightW, h, std::to_string(next), kGold, kMiddle);
		return h;
	}
	PaintPrize(p, r, next, rx + 20, y + 14, 96, h - 28, false);
	Caps(p, rx + 130, mid - 25, rightW - 134, 22, TrFmt("Level %s", {std::to_string(next)}), kGold, kLeft, 1);
	Body(p, 16);
	RawText(p, rx + 130, mid - 1, rightW - 138, 24, Tr(ClanPrizeOf(next).name), pal::text, kLeft);
	return h;
}

void PaintLevels(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h)
{
	const int columns = w >= 700 ? 5 : 4, rows = kClanPrizes / columns, footH = 66;
	const int rowH = std::max(112, (h - kLevelStripH - footH) / rows), need = kLevelStripH + rows * rowH + footH;
	PaneSpec spec;
	spec.id = kPaneClanLevels;
	spec.x = x + 1;
	spec.y = y;
	spec.w = w - 2;
	spec.h = h;
	spec.contentH = need > h ? need : h;
	spec.drag = &st.dropBar;
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanLevels));
	const int top = pane.Top() + PaintLevelStrip(p, st, page, x, pane.Top(), w);
	for (int i = 0; i < kClanPrizes; i++) {
		const int col = i % columns, cx = x + 1 + (w - 2) * col / columns, cw = x + 1 + (w - 2) * (col + 1) / columns - cx, cy = top + i / columns * rowH;
		if (!pane.Shows(cy, rowH)) continue;
		PaintTile(p, st, page, i + 1, cx + (col ? 1 : 0), cy + 1, cw - (col ? 1 : 0), rowH - 1);
		p.Fill(cx, cy, cw, 1, pal::hairline);
		if (col) p.Fill(cx, cy, 1, rowH, pal::hairline);
	}
	p.Fill(x + 1, top + rows * rowH, w - 2, 1, pal::hairline);
	PaintBeyond(p, st, page, x + 1, top + rows * rowH + 1, w - 2, std::max(footH, y + h - (top + rows * rowH) - 2));
}

}
}
