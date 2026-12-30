// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "ui/gameline.h"

#include <algorithm>

#include "net/patrons.h"
#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/gamesheet.h"
#include "ui/leaguemapthumb.h"
#include "ui/leaguemastery.h"
#include "ui/leaguerewards.h"
#include "ui/leagueui.h"
#include "ui/loading.h"
#include "ui/widgets.h"

using namespace ui;

namespace {

const UINT kLeft = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

int WidthOf(Painter &p, const std::string &text)
{
	p.raw = true;
	const int w = p.TextWidth(text) + 2;
	p.raw = false;
	return w;
}

std::string NamesOf(const std::vector<GameLine::Person> &people, bool civs)
{
	std::string out;
	for (const GameLine::Person &q : people) {
		const std::string text = civs ? LeagueCivName(q.civ) : q.name;
		if (!text.empty()) out += (out.empty() ? "" : ", ") + text;
	}
	return out;
}

// The heroes of a side's civilizations, side by side; returns how wide they came out.
int PaintHeroes(Painter &p, int x, int y, int h, const std::vector<GameLine::Person> &people, bool faded)
{
	const int step = GameArtWidth(h) + 6, count = std::min<int>(4, static_cast<int>(people.size()));
	for (int i = 0; i < count; i++) DrawGameArt(p, x + i * step, y, h, CivPortrait(people[i].civ), faded ? GameArtLook::Faded : GameArtLook::Tile);
	return count ? count * step - 6 : 0;
}

}

void PaintGameLine(Painter &p, int x, int y, int w, int h, const GameLine &g, int action, int arg, int mx, int my)
{
	const bool hot = action && p.Hover(x, y, w, h, mx, my), won = g.result == GameLine::Won, lost = g.result == GameLine::Lost;
	const COLORREF ink = won ? pal::ok : lost ? pal::redText : pal::textDim;
	if (hot) p.Fill(x, y, w, h, pal::raised);
	PaintTint(p, x, y, std::min(w, 260), h, won ? pal::ok : lost ? pal::red : pal::edge, hot ? 34 : 22);
	p.Fill(x, y, 5, h, ink);
	if (action) p.AddHit(x, y, w, h, action, arg);

	const int pad = 14, mid = y + h / 2, art = h - 2 * pad;
	int left = x + 5 + pad, right = x + w - pad;
	if (action) {
		p.ArrowRight(right - 8, mid - 7, 8, 14, hot ? pal::text : pal::caption);
		right -= 24;
	}
	// The result, and what it gave.
	const int resultW = w < 700 ? 104 : 134;
	SelectObject(p.dc, BrandFont(BrandFace::Display, w < 700 ? 24 : 30, p.s));
	p.TextCaps(left, g.hasDelta ? mid - 34 : mid - 18, resultW, 36, won ? "Victory" : lost ? "Defeat" : "Void", ink, kLeft, 1);
	if (g.hasDelta) {
		p.Font(1);
		p.raw = true;
		p.Text(left, mid + 4, resultW, 24, TrFmt("%s Glory", {GameDeltaText(g.delta)}), g.delta > 0 ? pal::ok : g.delta < 0 ? pal::redText : pal::textDim, kLeft);
		p.raw = false;
	}
	left += resultW + 10;

	// When and what it was, at the right end. These columns have the same width in every line, so that they stand in line.
	p.Font(3);
	const int whenW = std::max(96, std::min(170, w * 16 / 100));
	p.raw = true;
	p.Text(right - whenW, mid - 24, whenW, 24, g.kind, pal::body, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	p.Text(right - whenW, mid, whenW, 24, g.when, pal::caption, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	p.raw = false;
	right -= whenW + 22;

	// Where and for how long.
	if (w >= (g.clans ? 560 : 860)) {
		const int textW = std::min(130, w * 13 / 100), thumb = std::min(art, 72), total = textW + thumb + 12;
		const std::string length = g.durationMs ? GameLengthText(g.durationMs) : std::string();
		if (!g.mapType.empty()) PaintLeagueMapThumb(p, right - total, mid - thumb / 2, thumb, g.mapType);
		p.raw = true;
		p.Text(right - textW, g.map.empty() ? mid - 12 : mid - 24, textW, 24, length, pal::body, kLeft);
		p.Text(right - textW, length.empty() ? mid - 12 : mid, textW, 24, g.map, pal::caption, kLeft);
		p.raw = false;
		right -= total + 26;
	}
	if (w >= 1060 && g.kills >= 0 && g.losses >= 0) {
		for (const auto &count : {std::make_pair("ruins", g.losses), std::make_pair("skull", g.kills)}) {
			const std::string text = std::to_string(count.second);
			p.Font(1);
			const int tw = 48, coin = 30;
			right -= tw;
			p.Text(right, mid - 14, tw, 28, text, pal::text, kLeft);
			right -= coin + 8;
			DrawGameArt(p, right, mid - coin / 2, coin, count.first, GameArtLook::Coin);
			right -= 18;
		}
		right -= 8;
	}

	// Who against whom: the heroes of both sides, with the faces and the names of the rivals.
	if (right - left < 80) return;
	if (g.clans) {
		const int eh = std::min(art + 8, 72), ew = ClanEmblemWidth(eh);
		DrawClanEmblem(p, left, mid - eh / 2, eh, g.rival.emblem);
		left += ew + 14;
		p.Font(1);
		p.raw = true;
		p.Text(left, mid - 24, right - left, 26, g.rival.name.empty() ? g.rival.tag : g.rival.name, pal::text, kLeft);
		p.Font(3);
		p.Text(left, mid + 2, right - left, 22, "[" + g.rival.tag + "]", pal::caption, kLeft);
		p.raw = false;
		return;
	}
	const int heroesW = GameArtWidth(art) + 6, vsW = 44;
	const bool bothFit = right - left >= static_cast<int>(g.mine.size() + g.theirs.size()) * heroesW + vsW + 120;
	if (bothFit || g.theirs.empty()) left += PaintHeroes(p, left, y + pad, art, g.mine, lost);
	if (g.theirs.empty()) {
		p.Font(1);
		p.raw = true;
		p.Text(left + 14, mid - 14, right - left - 14, 28, NamesOf(g.mine, true), pal::text, kLeft);
		p.raw = false;
		return;
	}
	if (bothFit && !g.mine.empty()) {
		SelectObject(p.dc, BrandFont(BrandFace::Display, 24, p.s));
		p.TextCaps(left, y, vsW, h, "VS", pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
		left += vsW;
	}
	if (right - left >= static_cast<int>(g.theirs.size()) * heroesW + 90) left += PaintHeroes(p, left, y + pad, art, g.theirs, won) + 14;
	const int face = g.theirs.size() == 1 ? 40 : 30;
	if (right - left >= static_cast<int>(g.theirs.size()) * (face + 4) + 110) {
		for (const GameLine::Person &q : g.theirs) {
			if (!q.id) continue;
			PaintFramedAvatar(p, left, mid - face / 2, face, q.id, q.name, PlayerFrameOf(q.id));
			left += face + 4;
		}
		left += 8;
	}
	p.Font(1);
	p.raw = true;
	p.Text(left, mid - 24, right - left, 26, NamesOf(g.theirs, false), pal::text, kLeft);
	p.Font(3);
	p.Text(left, mid + 2, right - left, 22, NamesOf(g.theirs, true), pal::caption, kLeft);
	p.raw = false;
}

void PaintGameLineBones(Painter &p, int x, int y, int w, int h, int rows)
{
	for (int i = 0; i < rows; i++) {
		const int ry = y + i * (h + 8);
		p.Fill(x, ry, 5, h, pal::edge);
		PaintSkeleton(p, x + 20, ry + h / 2 - 12, 100, 24);
		for (int k = 0; k < 2; k++) PaintSkeleton(p, x + 170 + k * 110, ry + 14, GameArtWidth(h - 28), h - 28);
		PaintSkeleton(p, x + 380, ry + h / 2 - 8, std::max(40, std::min(260, w - 560)), 16);
	}
}
