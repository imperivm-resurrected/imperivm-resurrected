// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/finalboardview.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "i18n/tr.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/leaguemastery.h"
#include "ui/leaguerewards.h"
#include "ui/leagueui.h"
#include "ui/linechart.h"
#include "ui/playername.h"
#include "ui/tableview.h"
#include "ui/widgets.h"

namespace ui {
namespace {

const UINT kFit = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
constexpr int kHeadH = 36, kBandH = 28, kShareH = 60, kGap = 10, kLeastRow = 24, kColumnGap = 16;

// The fewer they are, the more each one shows.
int RowHeight(int players, bool screen) { return players <= 2 ? 88 : players <= 4 ? 48 : screen ? 42 : 36; }
int Bands(const FinalBoard &b) { return b.grouped ? static_cast<int>(b.teams.size()) * kBandH : 0; }
bool Shared(const FinalBoard &b) { return b.teams.size() > 1; }

COLORREF ColorOf(const StatsPlayerInfo &info) { return RGB(info.rgb >> 16 & 255, info.rgb >> 8 & 255, info.rgb & 255); }

// With the decimal mark of the player's language.
std::string RatioText(int hundredths)
{
	const int tenths = (hundredths + 5) / 10;
	return TrFmt("%s.%s", {std::to_string(tenths / 10), std::to_string(tenths % 10)});
}

// A figure in the middle of a bar, over any colour. The line of a font leaves more room over the digits than under them, and in a low
// bar it shows: it is the digits that are centred, not their line.
void PaintBarFigure(Painter &p, int x, int y, int w, int h, const std::string &figure)
{
	const RECT bar = p.R(x, y, w, h);
	const std::wstring text(figure.begin(), figure.end());
	const MAT2 same = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
	TEXTMETRICW tm = {};
	GLYPHMETRICS digit = {};
	GetTextMetricsW(p.dc, &tm);
	LONG top = bar.top + (bar.bottom - bar.top - tm.tmHeight) / 2;
	if (GetGlyphOutlineW(p.dc, L'0', GGO_METRICS, &digit, 0, nullptr, &same) != GDI_ERROR) {
		const LONG tall = static_cast<LONG>(digit.gmBlackBoxY);
		top = bar.top + (bar.bottom - bar.top - tall) / 2 - (tm.tmAscent - digit.gmptGlyphOrigin.y);
	}
	const auto put = [&](LONG by, COLORREF ink) {
		RECT at = {bar.left + by, top + by, bar.right + by, top + tm.tmHeight + by};
		SetTextColor(p.dc, ink);
		DrawTextW(p.dc, text.c_str(), static_cast<int>(text.size()), &at, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
	};
	put(1, pal::bg);
	put(0, pal::onRed);
}

// The columns after the player's: the units killed and lost, and the figures in their order (TableOf(kTableBoard)).
int FigureOf(int column) { return column - 2; }

struct BoardPainter {
	Painter &p;
	const FinalBoardPane &s;
	const FinalBoard &b;

	const char *HeroOf(int index) const
	{
		if (!s.civs) return CivPortrait(std::string());
		const auto it = s.civs->find(index);
		return CivPortrait(it == s.civs->end() ? std::string() : it->second);
	}
	uint64_t IdOf(int index) const
	{
		if (!s.ids) return 0;
		const auto it = s.ids->find(index);
		return it == s.ids->end() ? 0 : it->second;
	}
	int Name(const StatsPlayerInfo &info, int x, int y, int w, int h, COLORREF ink, bool center)
	{
		PlayerNameLook look;
		look.ink = ink;
		look.center = center;
		look.action = s.action;
		look.arg = info.index;
		look.mx = s.mx;
		look.my = s.my;
		return PaintPlayerName(p, x, y, w, h, info.name, IdOf(info.index), look);
	}
	std::string CivOf(int index) const
	{
		if (!s.civs) return std::string();
		const auto it = s.civs->find(index);
		return it == s.civs->end() ? std::string() : LeagueCivName(it->second);
	}

	std::string TeamName(const BoardTeam &team) const
	{
		const bool known = std::any_of(b.teams.begin(), b.teams.end(), [](const BoardTeam &t) { return t.mine; });
		std::string name = team.mine ? Tr("Your team") : known && b.teams.size() == 2 ? Tr("Rival team") : TrFmt("Team %s", {std::to_string(team.number)});
		const char *result = ResultOf(team);
		if (result) name += "  \xC2\xB7  " + Tr(result);
		return name;
	}
	const char *ResultOf(const BoardTeam &team) const { return team.won ? "Victory" : Decided() || team.out ? "Defeat" : nullptr; }
	bool Decided() const
	{
		return std::any_of(b.teams.begin(), b.teams.end(), [](const BoardTeam &t) { return t.won; });
	}
	COLORREF TeamInk(const BoardTeam &team) const { return team.won ? pal::ok : Decided() || (team.mine && team.out) ? pal::redText : team.mine ? pal::ok : pal::textDim; }

	void Best(int x, int y, int w, int h)
	{
		PaintGlassCard(p, x, y, w, h, s.card);
		const BoardPlayer *best = b.Player(b.mvp);
		if (!best) {
			DrawGameArtAt(p, x + w / 2, y + h / 2, std::min(96, h - 40), "medal", GameArtLook::Faded);
			return;
		}
		struct Line {
			const char *label;
			std::string value;
		};
		std::vector<Line> lines = {{"Kills", ShortFigure(best->killed)}, {"Damage dealt", ShortFigure(best->values[kBoardDamage])}, {"Kills per loss", RatioText(best->values[kBoardRatio])}};
		if (b.captures) lines.push_back({"Captures", std::to_string(best->values[kBoardCaptures])});
		constexpr int lineH = 24, headH = 40, nameH = 32, civH = 20;
		int art = std::min({h - headH - nameH - civH - static_cast<int>(lines.size()) * lineH - 40, 190, w - 48});
		// On a low board the figures go before the picture.
		while (art < 56 && lines.size() > 1) {
			lines.pop_back();
			art += lineH;
		}
		const int used = headH + (art >= 40 ? art + 10 : 0) + nameH + civH + 10 + static_cast<int>(lines.size()) * lineH;
		int cy = y + std::max(6, (h - used) / 2);
		SelectObject(p.dc, BrandFont(BrandFace::Display, 32, p.s));
		p.TextCaps(x + 8, cy, w - 16, headH - 4, "MVP", kBoardGoldInk, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 4);
		cy += headH;
		if (art >= 40) {
			// Whoever has a picture on Steam shows it, with the hero of their civilization on its corner.
			const uint64_t id = IdOf(best->info.index);
			const std::shared_ptr<const OnlineAvatar> picture = id ? SteamAvatar(id) : nullptr;
			if (picture && !picture->bgra.empty()) {
				const int left = x + (w - art) / 2, coin = art * 2 / 5;
				PaintFramedAvatar(p, left, cy, art, id, best->info.name, PlayerFrameOf(id));
				DrawGameArtAt(p, left + art - coin / 4, cy + art - coin / 3, coin, HeroOf(best->info.index), GameArtLook::Coin);
			}
			else DrawGameArtAt(p, x + w / 2, cy + art / 2, art, HeroOf(best->info.index));
			cy += art + 10;
		}
		SelectObject(p.dc, BrandFont(BrandFace::Display, 27, p.s));
		Name(best->info, x + 10, cy, w - 20, nameH, pal::text, true);
		cy += nameH;
		p.Font(3);
		TextAsIs(p, x + 10, cy, w - 20, civH, CivOf(best->info.index), pal::textDim, DT_CENTER | kFit);
		cy += civH + 10;
		for (const Line &line : lines) {
			p.Fill(x + 18, cy, w - 36, 1, pal::hairline);
			p.Font(3);
			p.Text(x + 18, cy, w - 36, lineH, line.label, pal::textDim, DT_LEFT | kFit);
			p.Font(1);
			TextAsIs(p, x + 18, cy, w - 36, lineH, line.value, pal::text, DT_RIGHT | kFit);
			cy += lineH;
		}
	}

	std::string TeamFigure(const BoardTeam &team, int figure) const
	{
		switch (figure) {
		case kBoardByKills: return ShortFigure(team.killed) + " / " + ShortFigure(team.lost);
		case kBoardRatio: return RatioText(BoardRatio(team.killed, team.lost));
		case kBoardDamage: return ShortFigure(team.damage);
		case kBoardCaptures: return std::to_string(team.captures);
		case kBoardGold: return ShortFigure(team.gold);
		case kBoardFood: return ShortFigure(team.food);
		default: return std::string();
		}
	}
	std::string PlayerFigure(const BoardPlayer &q, int figure) const
	{
		return figure == kBoardByKills ? ShortFigure(q.killed) + " / " + ShortFigure(q.lost) : figure == kBoardRatio ? RatioText(q.values[kBoardRatio]) : ShortFigure(q.values[figure]);
	}
	void Figure(const TableCell &c, int y, int h, const std::string &text, COLORREF ink)
	{
		TextAsIs(p, c.x, y, c.w, h, text, ink, DT_RIGHT | kFit);
		if (TableFitting(kTableBoard, c.column)) TableSaw(kTableBoard, c.column, p.TextWidth(text) + 4);
	}

	void Table(int x, int y, int w, int h)
	{
		PaintGlassCard(p, x, y, w, h, s.card);
		const std::vector<TableCell> cells = TableLayout(kTableBoard, x + 16, w - 32, kColumnGap, b.captures ? -1 : kBoardCaptures + 2);
		const TablePrefs prefs = TableOf(kTableBoard).prefs;
		FinalBoard sorted = b;
		if (prefs.sort >= 0) SortBoard(sorted, FigureOf(prefs.sort), prefs.desc);
		const int rowH = std::max(kLeastRow, std::min(RowHeight(b.players, s.screen), (h - kHeadH - Bands(b) - 6) / std::max(1, b.players)));
		PaintTableHead(p, kTableBoard, x, y, w, kHeadH, Bands(b) + b.players * rowH, s.table, s.mx, s.my);
		int ry = y + kHeadH;
		for (const BoardTeam &team : sorted.teams) {
			if (b.grouped) {
				PaintTint(p, x + 1, ry, w - 2, kBandH, TeamInk(team), 96);
				p.Font(4);
				for (const TableCell &c : cells) {
					if (c.column) {
						Figure(c, ry, kBandH, TeamFigure(team, FigureOf(c.column)), pal::text);
						continue;
					}
					p.raw = true;
					p.TextCaps(c.x, ry, c.w, kBandH, TeamName(team), pal::text, DT_LEFT | kFit, 1);
					p.raw = false;
				}
				ry += kBandH;
			}
			for (const BoardPlayer &q : team.players) {
				Row(q, team, cells, x, ry, w, rowH);
				ry += rowH;
			}
		}
	}

	// Whoever has a picture on Steam shows it; the rest, the hero of their civilization.
	void Face(const BoardPlayer &q, int x, int y, int size)
	{
		const uint64_t id = IdOf(q.info.index);
		const std::shared_ptr<const OnlineAvatar> picture = id ? SteamAvatar(id) : nullptr;
		if (!picture || picture->bgra.empty()) {
			DrawGameArt(p, x + (size - GameArtWidth(size)) / 2, y, size, HeroOf(q.info.index));
		}
		else PaintFramedAvatar(p, x, y, size, id, q.info.name, PlayerFrameOf(id));
	}

	void Row(const BoardPlayer &q, const BoardTeam &team, const std::vector<TableCell> &cells, int x, int y, int w, int h)
	{
		p.Fill(x + 14, y, w - 28, 1, pal::hairline);
		if (!b.grouped && team.won) PaintTint(p, x + 1, y + 1, w - 2, h - 1, pal::ok, 30);
		if (q.info.local) {
			PaintTint(p, x + 1, y + 1, w - 2, h - 1, pal::text, 20);
			p.Frame(x + 1, y + 1, w - 2, h - 1, pal::edgeHot);
		}
		p.Fill(x + 1, y + 1, 6, h - 1, ColorOf(q.info));
		for (const TableCell &c : cells) {
			if (!c.column) {
				const int face = h >= 30 ? h : 0;
				if (face) Face(q, c.x, y + 4, h - 8);
				// As tall as in the rooms, which gives the laurel and the clan their size.
				const int nameH = std::min(h, 24);
				p.Font(1);
				// Without the band of a team, the row itself says who won: under the name, or beside it in a low one.
				const char *result = b.grouped ? nullptr : ResultOf(team);
				const bool under = result && h >= 46;
				p.Font(3);
				const int resultW = result ? std::max(p.TextWidth(Tr("Victory")), p.TextWidth(Tr("Defeat"))) + 4 : 0, beside = result && !under ? resultW + 10 : 0;
				p.Font(1);
				const int nameY = y + (h - nameH - (under ? 20 : 0)) / 2;
				const int name = Name(q.info, c.x + face, nameY, c.w - face - beside, nameH, q.out && !Decided() && !q.info.local ? pal::textDim : pal::text, false);
				const int room = under ? std::max(name, resultW) : name + beside;
				if (result) {
					p.Font(3);
					p.Text(under ? c.x + face : c.x + c.w - resultW, under ? nameY + nameH : y, resultW, under ? 20 : h, result, team.won ? pal::ok : pal::redText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
				}
				if (TableFitting(kTableBoard, 0)) TableSaw(kTableBoard, 0, face + room);
				continue;
			}
			const int figure = FigureOf(c.column);
			const bool top = figure >= 0 && b.players > 1 && b.best[figure] > 0 && q.values[figure] == b.best[figure];
			p.Font(top ? 1 : 3);
			Figure(c, y, h, PlayerFigure(q, figure), top ? kBoardGoldInk : pal::text);
		}
	}

	// Who did how much of it: a stretch for each player in their colour, the teams apart.
	void Share(int x, int y, int w, const char *title, int column)
	{
		PaintGlassCard(p, x, y, w, kShareH, s.card);
		int64_t total = 0;
		for (const BoardTeam &team : b.teams) total += column == kBoardDamage ? team.damage : team.captures;
		p.Font(4);
		p.Text(x + 14, y + 6, w - 28, 20, title, pal::textDim, DT_CENTER | kFit);
		const int bx = x + 14, bw = w - 28, by = y + 30, bh = 18, gap = 3;
		p.Fill(bx, by, bw, bh, pal::bg);
		if (total <= 0) return;
		int64_t before = 0;
		const int room = bw - gap * (static_cast<int>(b.teams.size()) - 1);
		int shift = 0;
		for (const BoardTeam &team : b.teams) {
			const int64_t sum = column == kBoardDamage ? team.damage : team.captures;
			const int from = bx + shift + static_cast<int>(before * room / total), to = bx + shift + static_cast<int>((before + sum) * room / total);
			int64_t inside = before;
			for (const BoardPlayer &q : team.players) {
				const int a = bx + shift + static_cast<int>(inside * room / total);
				inside += q.values[column];
				p.Fill(a, by, bx + shift + static_cast<int>(inside * room / total) - a, bh, ColorOf(q.info));
			}
			p.Font(1);
			const std::string percent = std::to_string((sum * 200 + total) / (2 * total)) + " %";
			if (to - from >= p.TextWidth(percent) + 10) PaintBarFigure(p, from, by, to - from, bh, percent);
			before += sum;
			shift += gap;
		}
	}
};
}

std::string ShortFigure(int value)
{
	std::string text = StatsFormatShort(value);
	const size_t mark = text.find('.');
	return mark == std::string::npos ? text : TrFmt("%s.%s", {text.substr(0, mark), text.substr(mark + 1)});
}

int FinalBoardHeight(const FinalBoard &b, bool screen)
{
	const int table = kHeadH + Bands(b) + b.players * RowHeight(b.players, screen) + 6;
	return std::max(320, table + (Shared(b) ? kShareH + kGap : 0));
}

void PaintFinalBoard(Painter &p, const FinalBoardPane &s)
{
	if (!s.board) return;
	BoardPainter painter = {p, s, *s.board};
	const int bestW = s.w >= 760 ? (s.screen ? 260 : 220) : 0;
	const int x = s.x + (bestW ? bestW + kGap : 0), w = s.x + s.w - x;
	if (bestW) painter.Best(s.x, s.y, bestW, s.h);
	const bool shares = Shared(*s.board) && s.h >= kHeadH + Bands(*s.board) + s.board->players * kLeastRow + kShareH + kGap;
	painter.Table(x, s.y, w, s.h - (shares ? kShareH + kGap : 0));
	if (!shares) return;
	const int y = s.y + s.h - kShareH;
	if (!s.board->captures) {
		painter.Share(x, y, w, "Share of the damage", kBoardDamage);
		return;
	}
	const int half = (w - kGap) / 2;
	painter.Share(x, y, half, "Share of the damage", kBoardDamage);
	painter.Share(x + half + kGap, y, w - half - kGap, "Settlements taken", kBoardCaptures);
}

}
