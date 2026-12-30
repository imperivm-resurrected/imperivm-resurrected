// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

#include "core/clans.h"
#include "core/league.h"
#include "i18n/tr.h"
#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/hovertip.h"
#include "ui/leagueui.h"

#include "ui/mpui_guide.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"

using namespace mpui_impl;

namespace mpui_impl {
namespace {

const int kPad = 22, kTitleH = 44;
const UINT kMiddle = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, kLeft = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

// The title of a card, smaller when it does not fit.
int TitleSize(Painter &p, const std::string &text, int w)
{
	int size = 34;
	for (; size > 20; size -= 2) {
		Display(p, size);
		if (p.CapsWidth(text, 1) <= w) break;
	}
	return size;
}

void Big(Painter &p, int x, int y, int w, int h, int size, const std::string &text, COLORREF c, UINT fmt = kMiddle)
{
	Display(p, size);
	p.raw = true;
	p.TextCaps(x, y, w, h, text, c, fmt, 1);
	p.raw = false;
}

}

void PaintGuideRow(Painter &p, const State &st, int x, int y, int w, int h, int gap, const std::vector<GuideCard> &cards, bool steps)
{
	static const char *const kNumerals[] = {"I", "II", "III", "IV", "V", "VI", "VII", "VIII"};
	const int n = static_cast<int>(cards.size()), cw = (w - (n - 1) * gap) / n, iw = cw - 2 * kPad;
	int textH = 0, size = 34;
	for (const GuideCard &c : cards) {
		Body(p, 17);
		textH = std::max(textH, p.Measure(iw, c.text));
		size = std::min(size, TitleSize(p, Tr(c.title), iw));
	}
	const int artH = std::max(0, h - kTitleH - textH - 2 * kPad - 8);
	for (int i = 0; i < n; i++) {
		const GuideCard &c = cards[static_cast<size_t>(i)];
		const int cx = x + i * (cw + gap), ty = y + kPad + artH + 4;
		PaintGlassCard(p, cx, y, cw, h);
		if (artH >= 60) {
			DrawClanGlow(p, cx + cw / 2, y + kPad + artH / 2, std::min(cw, artH + 2 * kPad) / 2);
			c.art(cx + cw / 2, y + kPad + artH / 2, iw, artH);
		}
		if (steps) Big(p, cx + 16, y + 12, 60, 30, 24, kNumerals[i], pal::redText, kLeft);
		Big(p, cx + kPad, ty, iw, kTitleH, size, Tr(c.title), pal::text);
		Body(p, 17);
		p.Text(cx + kPad, ty + kTitleH, iw, textH + 4, c.text, pal::textDim, DT_CENTER | DT_TOP | DT_WORDBREAK);
		if (steps && i + 1 < n) p.ArrowRight(cx + cw + (gap - 9) / 2, y + h / 2 - 8, 9, 16, pal::red);
		if (c.tip) HoverTip(p, cx, y, cw, h, st.mouseX, st.mouseY, Tr(c.title), Tr(c.tip));
	}
}

void PaintGuideFigures(Painter &p, const State &st, int x, int y, int w, int h, const char *title, const std::vector<GuideFigure> &figures, int columns)
{
	PaintGlassCard(p, x, y, w, h);
	PaintSectionLabel(p, x + kPad, y + 16, w - 2 * kPad, 22, title);
	const int top = y + 50, rows = (static_cast<int>(figures.size()) + columns - 1) / columns, cw = (w - 2) / columns, ch = (y + h - 1 - top) / rows;
	p.Fill(x + 1, top, w - 2, 1, pal::hairline);
	const int lw = cw - 24;
	int labelH = 0;
	p.Font(3);
	for (const GuideFigure &f : figures) labelH = std::max(labelH, p.Measure(lw, f.label));
	const int size = ch >= 150 ? 58 : 44, gap = std::max(4, (ch - size - 8 - labelH) / 2);
	for (size_t i = 0; i < figures.size(); i++) {
		const GuideFigure &f = figures[i];
		const int col = static_cast<int>(i) % columns, row = static_cast<int>(i) / columns, cx = x + 1 + col * cw, cy = top + row * ch;
		if (p.Hover(cx, cy, cw, ch, st.mouseX, st.mouseY)) p.Fill(cx, cy + 1, cw, ch - 1, pal::selected);
		if (col) p.Fill(cx, cy, 1, ch, pal::hairline);
		if (row) p.Fill(cx, cy, cw, 1, pal::hairline);
		const int by = cy + gap;
		Big(p, cx + 6, by, cw - 12, size + 4, size, f.value, pal::text);
		p.Font(3);
		p.Text(cx + 12, by + size + 8, lw, labelH + 2, f.label, pal::textDim, DT_CENTER | DT_TOP | DT_WORDBREAK);
		HoverTip(p, cx, cy, cw, ch, st.mouseX, st.mouseY, Tr(f.title), Tr(f.tip));
	}
}

// How the war for the provinces is played: the same page, asked for from its map.
void PaintWarGuide(Painter &p, const State &st, int x, int y, int w, int h)
{
	static const char *const kTheirs = "1|redondo|rayos|c9ccd2|2f5fb0|1b2c54|aguila,f1eee8,0,0,84,0,0";
	const ClanMine &mine = st.clans.view->mine;
	const std::string ours = mine.clan.Present() ? mine.clan.row.emblem : "1|romano|cuartel|d9b04a|b3161b|6e1220|lobo,f1eee8,0,0,104,0,0";
	const auto emblem = [&p](int cx, int cy, int eh, const std::string &code) { DrawClanEmblem(p, cx - ClanEmblemWidth(eh) / 2, cy - eh / 2, eh, code); };
	const int gap = 20, rowH = (h - gap) / 2;
	PaintGuideRow(p, st, x, y, w, rowH, gap, {
		{"Earn standards", "One at the start of the month and one more for each errand of the week.", nullptr,
			[&](int cx, int cy, int aw, int ah) {
				const int size = std::min({ah * 90 / 100, 130, aw * 40 / 100});
				for (const int side : {-1, 1}) DrawGameArtAt(p, cx + side * size * 74 / 100, cy + size / 12, size * 72 / 100, side < 0 ? "scroll" : "claim");
				DrawGameArtAt(p, cx, cy, size, "standard");
			}},
		{"Take what is free", "One free province a day. After the first one, only those that touch yours.", nullptr,
			[&](int cx, int cy, int aw, int ah) {
				const int cell = std::min(aw / 4, ah / 2), eh = cell * 80 / 100;
				for (int i = 0; i < 6; i++) {
					const int px = cx + (i % 3 * 2 - 2) * cell / 2, py = cy + (i / 3 * 2 - 1) * cell / 2;
					p.Fill(px - cell / 2 + 2, py - cell / 2 + 2, cell - 4, cell - 4, i < 2 ? pal::selected : pal::raised);
					if (i < 2) emblem(px, py, eh, ours);
					else if (i == 2 || i == 3 || i == 4) DrawGameArtAt(p, px, py, eh * 84 / 100, "standard", GameArtLook::Cut);
					else p.Diamond(px, py, 5, RGB(0x7a, 0x74, 0x6c));
				}
			}},
		{"Attack your neighbours", "You offer three days within the hours they defend at, and they pick one. Without an answer it is the first.", "A province just fought for is safe for 5 days, and two attacks at a time are the most.",
			[&](int cx, int cy, int aw, int ah) {
				const int cw = std::min(150, aw * 46 / 100), ch = std::min(40, ah / 4), eh = std::min(ah * 80 / 100, aw * 32 / 100);
				emblem(cx - aw * 24 / 100, cy, eh, kTheirs);
				static const char *const kHours[] = {"20:00", "21:00", "22:00"};
				for (int i = 0; i < 3; i++) {
					const int hx = cx + aw * 4 / 100, hy = cy + (i - 1) * (ch + 8) - ch / 2;
					p.Fill(hx, hy, cw, ch, i == 1 ? pal::red : pal::button);
					Big(p, hx, hy, cw, ch, 24, kHours[i], i == 1 ? pal::text : pal::textDim);
				}
			}},
		{"Be there", "Press Ready from half an hour before. The clan without its players there at the hour loses.", "The league makes the room, with the map of the province and each clan in its team.",
			[&](int cx, int cy, int aw, int ah) {
				static const char *const kWho[] = {"legionary", "axeman", "noble", "horus"};
				const int size = std::min(ah * 62 / 100, aw * 25 / 100);
				for (int i = 0; i < 4; i++) {
					const int px = cx + (i * 2 - 3) * (GameArtWidth(size) + 10) / 2;
					DrawGameArtAt(p, px, cy - ah * 6 / 100, size, kWho[i], i < 3 ? GameArtLook::Tile : GameArtLook::Faded);
					p.Ellipse(px - 5, cy - ah * 6 / 100 + size / 2 + 8, 10, 10, i < 3 ? pal::ok : pal::lineStrong);
				}
			}},
	}, false);
	PaintGuideRow(p, st, x, y + rowH + gap, w, h - rowH - gap, gap, {
		{"Hold the land", "Each province gives points every day, and a whole region gives one more for each of its provinces.", nullptr,
			[&](int cx, int cy, int aw, int ah) {
				const int eh = std::min(ah * 50 / 100, aw / 5);
				for (int i = -1; i <= 1; i++) {
					emblem(cx + i * (ClanEmblemWidth(eh) + 22), cy - ah * 12 / 100, eh, ours);
					Big(p, cx + i * (ClanEmblemWidth(eh) + 22) - 40, cy - ah * 12 / 100 + eh / 2 + 4, 80, 30, 26, "+2", RGB(0xd9, 0xb0, 0x4a));
				}
			}},
		{"Win the month", "The clan with the most points wears this frame, and the month stays in the history with its map.", nullptr,
			[&](int cx, int cy, int, int ah) {
				const int fh = std::min(ah + 10, 210);
				DrawClanFramed(p, cx - ClanFramedWidth(fh) / 2, cy - fh / 2, fh, ours, ClanFrame::Conqueror, mine.clan.Present() ? std::max(1, mine.clan.row.level) : 1);
			}},
		{"Everybody plays the same", "Nothing of the war changes the matches: no bonus for the clan with more land.", nullptr,
			[&](int cx, int cy, int aw, int ah) {
				const int eh = std::min(ah * 80 / 100, aw * 30 / 100);
				emblem(cx - aw * 26 / 100, cy, eh, ours);
				emblem(cx + aw * 26 / 100, cy, eh, kTheirs);
				Big(p, cx - 50, cy - 36, 100, 64, 60, "=", pal::textDim);
			}},
	}, false);
}

void PaintClanGuide(Painter &p, const State &st, int x, int y, int w, int h)
{
	if (st.clans.war && !st.clans.page) {
		PaintWarGuide(p, st, x, y, w, h);
		return;
	}
	static const char *const kOurs = "1|romano|cuartel|d9b04a|b3161b|6e1220|lobo,f1eee8,0,0,104,0,0";
	static const char *const kTheirs = "1|redondo|rayos|c9ccd2|2f5fb0|1b2c54|aguila,f1eee8,0,0,84,0,0";
	const ClanMine &mine = st.clans.view->mine;
	// The player's own clan plays the part once they have one.
	const std::string ours = mine.clan.Present() ? mine.clan.row.emblem : kOurs, tag = mine.clan.Present() ? mine.clan.row.tag : "ROM";
	const auto emblem = [&p](int cx, int cy, int eh, const std::string &code) { DrawClanEmblem(p, cx - ClanEmblemWidth(eh) / 2, cy - eh / 2, eh, code); };
	const auto versus = [=, &p](int cx, int cy, int aw, int ah) {
		const int eh = std::min(ah, aw * 34 / 100), off = aw * 34 / 100;
		emblem(cx - off, cy, eh, ours);
		emblem(cx + off, cy, eh, kTheirs);
	};
	const int gap = 20, rowH = (h - gap) / 2;
	PaintGuideRow(p, st, x, y, w, rowH, gap, {
		{"Found it", "Draw the emblem and pick a name and a tag.", nullptr,
			[&](int cx, int cy, int, int ah) { emblem(cx, cy, std::min(ah, 190), ours); }},
		{"Gather your people", "Up to 20 players. The clan decides who gets in: anyone, on request or by invitation.",
			nullptr,
			[&](int cx, int cy, int aw, int ah) {
				static const char *const kPeople[] = {"caesar", "legionary", "gaul", "axeman", "hannibal", "noble", "horus", "viriathus", "briton", "valkyrie", "tribune", "anubis",
					"defender", "german", "numidian", "trident", "praetorian", "viking", "arminius", "iberian"};
				static_assert(std::size(kPeople) == kClanMembers, "one of the game's people for each member");
				const int cell = std::min({aw / 9, ah / 2, 66}), wide = GameArtWidth(cell) + 3;
				const int in = mine.clan.Present() ? mine.clan.row.members : 7;
				for (int i = 0; i < kClanMembers; i++) {
					DrawGameArtAt(p, cx + (i % 10 * 2 - 9) * wide / 2, cy + (i / 10 * 2 - 1) * (cell + 3) / 2, cell, kPeople[i], i < in ? GameArtLook::Tile : GameArtLook::Faded);
				}
			}},
		{"Share the command", "The leader runs the clan. The officers invite, answer requests and challenge.", nullptr,
			[&](int cx, int cy, int aw, int ah) {
				const int big = std::min(ah * 62 / 100, 120), helmet = big * 62 / 100, off = std::min(aw * 32 / 100, big);
				DrawClanRole(p, cx - big / 2, cy - ah * 8 / 100 - big / 2, big, ClanRole::Leader);
				DrawClanRole(p, cx - off - helmet / 2, cy + ah * 16 / 100 - helmet / 2, helmet, ClanRole::Officer);
				DrawClanRole(p, cx + off - helmet / 2, cy + ah * 16 / 100 - helmet / 2, helmet, ClanRole::Officer);
			}},
		{"Wear the emblem", "Beside your name in the rooms, the league and the cups.", nullptr,
			[&](int cx, int cy, int aw, int ah) {
				const int rw = std::min(aw, 330), rh = std::min(56, ah / 3), rx = cx - rw / 2;
				for (int i = -1; i <= 1; i++) {
					const int ry = cy + i * (rh - 1) - rh / 2;
					p.Fill(rx, ry, rw, rh, i ? pal::field : pal::raised);
					p.Frame(rx, ry, rw, rh, i ? pal::hairline : pal::edge);
					if (i) {
						p.Fill(rx + 16, ry + rh / 2 - 4, i < 0 ? rw / 2 : rw / 3, 8, pal::button);
						continue;
					}
					const int eh = rh - 14, tx = rx + 14 + ClanEmblemWidth(eh) + 10;
					DrawClanEmblem(p, rx + 14, ry + 7, eh, ours);
					Body(p, 19, true);
					p.raw = true;
					const int tw = p.TextWidth("[" + tag + "]") + 8;
					p.raw = false;
					RawText(p, tx, ry, tw, rh, "[" + tag + "]", pal::redText);
					RawText(p, tx + tw, ry, rx + rw - 12 - tx - tw, rh, st.player, pal::text);
				}
			}},
	}, false);
	PaintGuideRow(p, st, x, y + rowH + gap, w, h - rowH - gap, gap, {
		{"Climb the ladder", "The three members with the most Glory add up. The rest never take away.",
			"A clan has a place from two members on, while one of them has played in the last 30 days. Between two with the same Glory, the one with more battles won goes first.",
			[&](int cx, int cy, int aw, int ah) {
				static const int kGlory[] = {1645, 1810, 1520};
				const LeagueMetal metals[] = {LeagueMetal::Silver, LeagueMetal::Gold, LeagueMetal::Bronze};
				const int bw = std::min(74, aw / 4), room = ah - 30 - 44, foot = cy + ah / 2 - 44;
				for (int i = 0; i < 3; i++) {
					const int bh = room * (i == 1 ? 100 : i == 0 ? 78 : 58) / 100, bx = cx - bw / 2 + (i - 1) * (bw + 10);
					PaintTint(p, bx, foot - bh, bw, bh, LeagueMetalInk(metals[i]), 90);
					p.Fill(bx, foot - bh, bw, 4, LeagueMetalInk(metals[i]));
					Big(p, bx - 4, foot - bh - 30, bw + 8, 28, 24, std::to_string(kGlory[i]), pal::text);
				}
				p.Fill(cx - (3 * bw + 20) / 2, foot, 3 * bw + 20, 2, pal::edge);
				Big(p, cx - aw / 2, foot + 6, aw, 40, 38, "4975", pal::redText);
			}},
		{"Fight battles", "2 vs 2 to 4 vs 4 with no AI: with a clan on each side, it counts by itself.",
			"From 3 minutes on, and up to 3 battles a day against the same clan. They never touch the Glory.",
			[&](int cx, int cy, int aw, int ah) {
				versus(cx, cy, aw, ah);
				DrawGameArtAt(p, cx, cy, std::min(ah * 76 / 100, aw * 32 / 100), "battle");
			}},
		{"Challenge a clan", "When enough of both clans press Ready, the league makes the room and puts everybody in it.",
			"A clan has up to 3 challenges at once, and rests 3 days with the same rival after each one.",
			[&](int cx, int cy, int aw, int ah) {
				versus(cx, cy, aw, ah);
				Big(p, cx - aw / 5, cy - 40, aw * 2 / 5, 60, 54, "2\xE2\x80\x93" "1", pal::text);
				for (int i = 0; i < 3; i++) p.Ellipse(cx - 26 + i * 21, cy + 28, 11, 11, i == 1 ? RGB(0x2f, 0x5f, 0xb0) : pal::red);
			}},
		{"Win cups", "There are 2 vs 2 cups only for clans, with the emblem beside the pair.", nullptr,
			[&](int cx, int cy, int aw, int ah) {
				const int size = std::min({ah, 150, aw * 60 / 100});
				PaintRays(p, cx, cy, size * 3 / 4, LeagueMetalInk(LeagueMetal::Gold), 60);
				DrawLeaguePhalera(p, cx - size / 2, cy - size / 2, size, LeagueMetal::Gold);
			}},
	}, false);
}

}
