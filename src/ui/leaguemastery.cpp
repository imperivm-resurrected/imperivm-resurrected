// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/leaguemastery.h"

#include <algorithm>
#include <cctype>
#include <string>

#include "game/civs.h"
#include "game/gametext.h"
#include "i18n/tr.h"
#include "ui/brandart.h"
#include "ui/coverart.h"
#include "ui/leagueui.h"
#include "ui/patronui.h"
#include "ui/widgets.h"

using namespace ui;

namespace {

struct Tip {
	bool show = false;
	int x = 0, y = 0;
	std::string civ;
	LeagueMastery mastery;
};

Tip g_tip;

}

std::string LeagueCivName(const std::string &id)
{
	if (id.empty()) return std::string();
	if (const Civ *c = CivByName(id)) return CivDisplayName(*c);
	// The base civilizations are no mod civilizations: the game names them in its language.
	const int race = GameCivByName(id);
	if (race >= 0) {
		const std::string name = GameRaceText(race);
		if (!name.empty()) return name;
	}
	std::string s = id;
	std::replace(s.begin(), s.end(), '_', ' ');
	s[0] = static_cast<char>(toupper(static_cast<unsigned char>(s[0])));
	return s;
}

std::string LeagueMasteryLabel(const LeagueMastery &m)
{
	const std::string name = Tr(LeagueMasteryName(m.level));
	return m.master > 1 ? name + " " + std::to_string(m.master) : name;
}

COLORREF LeagueMasteryInk(int level)
{
	switch (std::max(0, std::min(kLeagueMasteryTop, level))) {
	case 0: return RGB(0x9a, 0x96, 0x8e);
	case 1: return LeagueMetalInk(LeagueMetal::Bronze);
	case 2: return LeagueMetalInk(LeagueMetal::Silver);
	default: return LeagueMetalInk(LeagueMetal::Gold);
	}
}

void DrawMasteryBadge(Painter &p, int x, int y, int size, const std::string &civ, const LeagueMastery &m, bool locked)
{
	DrawCoin(p, x, y, size, GameCivByName(civ), m.level, locked);
	if (m.master < 2 || size < 40) return;
	const int h = std::max(16, size * 27 / 100), text = h * 9 / 10;
	const std::string number = std::to_string(m.master);
	const HGDIOBJ old = SelectObject(p.dc, BrandFont(BrandFace::Display, text, p.s));
	const bool raw = p.raw;
	p.raw = true;
	const int w = std::max(size * 34 / 100, p.TextWidth(number) + h / 2), px = x + (size - w) / 2, py = y + size - h + size * 4 / 100, edge = std::max(1, size / 80);
	const COLORREF gold = locked ? RGB(0x5a, 0x48, 0x20) : RGB(0xe2, 0xb5, 0x50), back = locked ? RGB(0x20, 0x0e, 0x32) : RGB(0x4f, 0x1f, 0x82);
	p.Fill(px, py, w, h, gold);
	p.Fill(px + edge, py + edge, w - 2 * edge, h - 2 * edge, back);
	p.Text(px, py, w, h, number, locked ? RGB(0x7a, 0x70, 0x58) : RGB(0xff, 0xe9, 0xb8), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
	p.raw = raw;
	SelectObject(p.dc, old);
}

const char *CivPortrait(const std::string &civ)
{
	// In the order of the game's civilizations.
	static const char *const kHeroes[] = {"gaul", "caesar", "hannibal", "viriathus", "augustus", "highlander", "horus", "arminius"};
	const int race = GameCivByName(civ);
	return race >= 0 && race < 8 ? kHeroes[race] : "eagle";
}

void DrawCivLandscape(Painter &p, int x, int y, int w, int h, const std::string &civ, LandscapeLook look)
{
	// In the order of the game's civilizations.
	const Landscape lands[] = {Landscape::Alesia, Landscape::Legion, Landscape::Carthage, Landscape::Hispania, Landscape::Rome, Landscape::Britannia, Landscape::Egypt, Landscape::Germania};
	const int race = GameCivByName(civ);
	if (race >= 0 && race < 8) DrawLandscape(p, x, y, w, h, lands[race], look);
}

std::vector<LeagueCivMastery> LeagueMasteryShown(const LeagueMe &me)
{
	std::vector<LeagueCivMastery> out = me.mastery;
	if (!me.masteryKnown) return out;
	for (int race = 0; race < 8; race++) {
		if (std::any_of(me.mastery.begin(), me.mastery.end(), [&](const LeagueCivMastery &c) { return GameCivByName(c.civ) == race; })) continue;
		LeagueCivMastery rest;
		rest.civ = GameCivName(race);
		rest.mastery.nextWins = LeagueMasteryWins(1);
		out.push_back(rest);
	}
	return out;
}

void PaintMasteryBar(Painter &p, int x, int y, int w, int h, const LeagueMastery &m, int seasonWins)
{
	const COLORREF ink = LeagueMasteryInk(m.level);
	p.Fill(x, y, w, h, pal::bg);
	const int fill = static_cast<int>(w * LeagueMasteryProgress(m));
	p.Fill(x, y, fill, h, ink);
	if (m.nextWins <= m.levelWins || seasonWins <= 0) return;
	// The wins of this season that are inside the level, lighter at the end of the fill.
	const int inside = std::min(seasonWins, m.wins - m.levelWins);
	const int part = w * inside / (m.nextWins - m.levelWins);
	if (part > 0) PaintTint(p, x + fill - part, y, part, h, RGB(255, 255, 255), 70);
}

std::string LeagueMasteryNextText(const LeagueMastery &m)
{
	if (m.present && m.nextWins < 0) return m.wins == 1 ? Tr("1 ranked win") : TrFmt("%s ranked wins", {std::to_string(m.wins)});
	LeagueMastery after = m;
	if (m.Top()) after.master++;
	else after.level++;
	const int left = m.present ? LeagueMasteryWinsLeft(m) : LeagueMasteryWins(1);
	const std::string next = LeagueMasteryLabel(after);
	return left == 1 ? TrFmt("1 more win for %s", {next}) : TrFmt("%s more wins for %s", {std::to_string(left), next});
}

void HoverMastery(Painter &p, int x, int y, int size, const std::string &civ, const LeagueMastery &m, int mx, int my)
{
	if (!m.present || !p.Hover(x, y, size, size, mx, my)) return;
	g_tip.show = true;
	g_tip.x = x;
	g_tip.y = y + size + 6;
	g_tip.civ = civ;
	g_tip.mastery = m;
}

void PaintMasteryTip(Painter &p, int screenW, int screenH)
{
	if (!g_tip.show) return;
	g_tip.show = false;
	const LeagueMastery &m = g_tip.mastery;
	const COLORREF ink = LeagueMasteryInk(m.level);
	const std::string title = TrFmt("%s with %s", {LeagueMasteryLabel(m), LeagueCivName(g_tip.civ)});
	const std::string wins = m.wins == 1 ? Tr("1 ranked win") : TrFmt("%s ranked wins", {std::to_string(m.wins)});
	const std::string line = m.nextWins < 0 ? wins : wins + "  \xC2\xB7  " + LeagueMasteryNextText(m);
	p.raw = true;
	PaintTipBox(p, g_tip.x, g_tip.y, 40, title, ink, {{line, pal::caption}}, screenW, screenH);
	p.raw = false;
}
