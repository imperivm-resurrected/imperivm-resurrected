// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/gamemenuui_view.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>

#include "ui/finalboardview.h"
#include "ui/fullscreen.h"
#include "ui/leagueui.h"
#include "ui/widgets.h"

using namespace ui;

namespace gamemenuui {

namespace {
constexpr int kMarginX = 40, kButtonH = 42, kButtonGap = 8, kGroupGap = 18, kBottomPad = 26, kNoteH = 44;
constexpr int kPad = 24, kFooterY = kStatsH - 62;
// The board lets the battlefield through; the charts need a darker ground.
constexpr BYTE kBoardOpacity = 150, kStatsWindowOpacity = 185, kBoardCard = 70;

void DrawCentered(Painter &p, RECT area, const std::string &text, COLORREF color)
{
	const std::wstring wide = W(Tr(text));
	RECT measured = area;
	DrawTextW(p.dc, wide.c_str(), -1, &measured, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
	const int textH = measured.bottom - measured.top;
	if (textH < area.bottom - area.top) area.top += (area.bottom - area.top - textH) / 2;
	SetTextColor(p.dc, color);
	SetBkMode(p.dc, TRANSPARENT);
	DrawTextW(p.dc, wide.c_str(), -1, &area, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
}

// How tall a note is: the game's end messages can run longer than the two lines kNoteH holds, and the window grows with them.
int NoteHeight(const std::string &note)
{
	HDC dc = CreateCompatibleDC(nullptr);
	if (!dc) return kNoteH;
	// The window's small type at scale 1, without touching the shared fonts the frame is being painted with.
	HGDIOBJ old = SelectObject(dc, BrandFont(BrandFace::Ui, 13, 1.0f));
	const std::wstring wide = W(Tr(note));
	RECT r = {0, 0, kMenuW - (kMarginX - 10) * 2, 0};
	DrawTextW(dc, wide.c_str(), -1, &r, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
	SelectObject(dc, old);
	DeleteDC(dc);
	return std::max(kNoteH, static_cast<int>(r.bottom - r.top) + 10);
}
}

int MenuHeight(const View &v)
{
	int h = kWindowHeaderH + kBottomPad - kButtonGap;
	for (const std::string &note : v.notes) h += NoteHeight(note);
	for (const Row &r : v.rows) h += kButtonH + kButtonGap + (r.startsGroup ? kGroupGap : 0);
	return h;
}

void PaintMenu(Painter &p, const View &v)
{
	PaintWindowCard(p, kMenuW, MenuHeight(v));
	int y = PaintWindowHeading(p, kMenuW, v.title, std::string(), {}, 0, v.mouseX, v.mouseY, kWindowHeaderH, v.titleSpacing);
	for (const std::string &note : v.notes) {
		p.Font(3);
		const int noteH = NoteHeight(note);
		DrawCentered(p, p.R(kMarginX - 10, y, kMenuW - (kMarginX - 10) * 2, noteH - 6), note, pal::text);
		y += noteH;
	}
	for (const Row &r : v.rows) {
		if (r.startsGroup) y += kGroupGap;
		p.Button(kMarginX, y, kMenuW - kMarginX * 2, kButtonH, r.label, kActButton, r.id, v.mouseX, v.mouseY, r.enabled, r.strong);
		y += kButtonH + kButtonGap;
	}
}

void PaintConfirm(Painter &p, const View &v)
{
	constexpr int kPadIn = 36, kTextTop = 30, kRuleY = 136, kButtonW = 150, kButtonsY = 158, kButtonsGap = 16;
	PaintWindowCard(p, kConfirmW, kConfirmH);
	p.Font(1);
	DrawCentered(p, p.R(kPadIn, kTextTop, kConfirmW - kPadIn * 2, kRuleY - kTextTop - 8), v.question, pal::text);
	PaintRule(p, kRuleY, kConfirmW);
	const int x = (kConfirmW - kButtonW * 2 - kButtonsGap) / 2;
	p.Button(x, kButtonsY, kButtonW, kButtonH, "Yes", kActYes, 0, v.mouseX, v.mouseY, true, true);
	p.Button(x + kButtonW + kButtonsGap, kButtonsY, kButtonW, kButtonH, "No", kActNo, 0, v.mouseX, v.mouseY);
}

bool HasBoard(const View &v) { return v.statsData && !v.statsData->history.Empty() && StatsTeams(v.statsData->players).size() > 1; }

namespace {
constexpr int kTitleH = 64, kLineH = 22;

FinalBoard BoardOf(const View &v) { return FinalBoardOf(v.statsData->history, v.statsData->players, v.statsData->winner); }

}

int BoardHeight(const View &v)
{
	return kTitleH + static_cast<int>(v.notes.size()) * kLineH + 12 + FinalBoardHeight(BoardOf(v), false) + 16 + kButtonH + 20;
}

void PaintEndBoard(Painter &p, const View &v)
{
	const FinalBoard board = BoardOf(v);
	const int h = BoardHeight(v), inner = kBoardW - 2 * kPad;
	PaintGlassCard(p, 0, 0, kBoardW, h, kBoardOpacity);
	bool won = false, decided = false;
	for (const BoardTeam &team : board.teams) {
		won = won || (team.won && team.mine);
		// Out of the game is a defeat already, whoever wins it in the end.
		decided = decided || team.won || std::any_of(team.players.begin(), team.players.end(), [](const BoardPlayer &q) { return q.info.local && q.out; });
	}
	const COLORREF ink = won ? pal::ok : decided ? pal::redText : pal::text;
	SelectObject(p.dc, BrandFont(BrandFace::Display, 48, p.s));
	p.TextCaps(kPad, 8, inner - 220, kTitleH - 8, v.title, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 2);
	SelectObject(p.dc, BrandFont(BrandFace::Display, 34, p.s));
	TextAsIs(p, kPad + inner - 200, 8, 200, kTitleH - 8, StatsFormatTime(v.statsData->history.LastMs()), pal::text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	int y = kTitleH;
	for (const std::string &note : v.notes) {
		p.Font(3);
		p.Text(kPad, y, inner, kLineH, note, pal::body, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		y += kLineH;
	}
	y += 12;
	FinalBoardPane pane;
	pane.x = kPad;
	pane.y = y;
	pane.w = inner;
	pane.h = FinalBoardHeight(board, false);
	pane.board = &board;
	pane.civs = &v.statsData->civs;
	pane.ids = &v.ids;
	pane.action = kActSteam;
	pane.table = kActTable;
	pane.mx = v.mouseX;
	pane.my = v.mouseY;
	pane.card = kBoardCard;
	PaintFinalBoard(p, pane);
	y += pane.h + 16;
	const int count = std::max(1, static_cast<int>(v.rows.size())), bw = (inner - (count - 1) * kButtonGap) / count;
	int x = kPad;
	for (const Row &r : v.rows) {
		p.Button(x, y, bw, kButtonH, r.shortLabel.empty() ? r.label : r.shortLabel, kActButton, r.id, v.mouseX, v.mouseY, r.enabled, r.strong);
		x += bw + kButtonGap;
	}
}

void PaintStatistics(Painter &p, const View &v)
{
	PaintGlassCard(p, 0, 0, kStatsW, kStatsH, kStatsWindowOpacity);
	SelectObject(p.dc, BrandFont(BrandFace::Display, 42, p.s));
	p.TextCaps(kPad, 8, kStatsW / 2, 54, "Statistics", pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 1);
	if (v.statsData) {
		SelectObject(p.dc, BrandFont(BrandFace::Display, 30, p.s));
		TextAsIs(p, kStatsW - kPad - 220, 8, 220, 54, StatsFormatTime(v.statsData->history.LastMs()), pal::text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	}
	StatsPane pane;
	pane.x = kPad;
	pane.y = 66;
	pane.w = kStatsW - 2 * kPad;
	pane.h = kFooterY - 12 - pane.y;
	pane.data = v.statsData.get();
	pane.only = v.statsPlayers;
	pane.ids = &v.ids;
	pane.steam = kActSteam;
	pane.table = kActTable;
	pane.filters = &v.stats;
	pane.action = kActStats;
	pane.mx = v.mouseX;
	pane.my = v.mouseY;
	pane.card = kBoardCard;
	PaintStatsView(p, pane);
	const int bw = 190;
	p.Button(kStatsW - kPad - bw, kFooterY, bw, kButtonH, "Back", kActButton, kStatsClose, v.mouseX, v.mouseY, true, true);
}

}
