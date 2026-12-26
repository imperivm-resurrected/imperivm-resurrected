// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <string>

#include "core/league.h"
#include "core/leagueranked.h"
#include "core/leagueseasons.h"
#include "core/leagueteam.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/steamnet.h"
#include "ui/leaguerewards.h"
#include "ui/leagueui.h"

#include "ui/mpui_guide.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"

using namespace mpui_impl;

// "How it works": the ranks of the league and what a season leaves; and the way from the queue to the result over the rules' figures. The numbers are the server's (glicko.ts, ranked.ts, league.ts of the league).
namespace mpui_impl {
namespace {

const int kGap = 24, kPad = 24, kCardBodyY = 48;

// A card of the guide with its title, whose body scrolls when it is taller than the card. `body(x, top, w)` paints from `top` and
// returns how tall it came out.
template <class Body> void PaneCard(Painter &p, const State &st, int id, int x, int y, int w, int h, const char *title, Body body)
{
	PaintGlassCard(p, x, y, w, h);
	const int ix = x + kPad, iw = w - 2 * kPad;
	PaintSectionLabel(p, ix, y + 16, iw, 22, title);
	PaneSpec spec;
	spec.id = id;
	spec.x = x + 1;
	spec.y = y + kCardBodyY;
	spec.w = w - 2;
	spec.h = h - kCardBodyY - 10;
	spec.contentH = MeasuredHeight(p, [&] { return body(ix, 0, iw); });
	spec.barX = x + w - 10;
	spec.drag = &st.dropBar;
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	ScrollPane pane(p, spec, st.scrolls.Of(id));
	body(ix, pane.Top(), iw);
}

// Wrapped text at `y`, translated; the height it took.
int Para(Painter &p, int x, int y, int w, const char *text, COLORREF c)
{
	const int h = p.Measure(w, text);
	p.TextWrapped(x, y, w, h + 2, text, c);
	return h;
}

// The Glory a rank asks for: its hundreds for the six with divisions, the least Glory of the elite for Consul and Imperator.
std::string RangeText(LeagueTier tier)
{
	const int from = LeagueTierGloryFrom(tier);
	if (tier == LeagueTier::Legate) return TrFmt("From %s Glory", {std::to_string(from)});
	if (from >= 0) return TrFmt("%s to %s Glory", {std::to_string(from), std::to_string(from + 299)});
	return TrFmt("%s Glory or more", {tier == LeagueTier::Imperator ? "1700" : "1500"});
}

// One thing a season leaves: its picture on the left, its name and what it asks for.
int PaintKeep(Painter &p, int x, int y, int w, const char *name, const char *text)
{
	p.Font(1);
	p.Text(x, y, w, 26, name, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	p.Font(3);
	return 30 + Para(p, x, y + 30, w, text, pal::textDim);
}

int PaintKeepsBody(Painter &p, const State &st, const LeagueRanked &rk, int ix, int top, int iw)
{
	const LeagueRankedView &v = st.ranked.view;
	p.Font(3);
	int ty = top + 2;
	ty += Para(p, ix, ty, iw, "You keep the rewards of the highest rank you reached, with the season's number, for good.", pal::textDim) + 18;
	// The pictures show the player's own rank, or Centurion before they have one.
	const LeagueTier tier = rk.present && rk.tier != LeagueTier::None ? rk.tier : LeagueTier::Centurion;
	const int season = v.seasonLoaded ? v.season.number : rk.season;
	LeagueFrame frame;
	frame.season = season;
	frame.tier = tier;
	frame.seasonName = v.seasonLoaded ? LeagueSeasonName(v.season, v.lang) : std::string();
	const int pic = 64, tx = ix + pic + 20, tw = iw - pic - 20;
	DrawLeagueBadge(p, ix, ty, pic, LeagueVexillumBadge(tier, false, season));
	ty += std::max(pic, PaintKeep(p, tx, ty, tw, "Vexillum", "Next to your name, wherever it shows. From 10 games and 5 wins in the season.")) + 18;
	PaintFramedAvatar(p, ix + 4, ty, pic - 8, SteamOwnId(), st.player, frame);
	ty += std::max(pic, PaintKeep(p, tx, ty, tw, "Avatar frame", "The metal of your rank around your avatar. From 25 games and 12 wins.")) + 18;
	p.Fill(ix, ty + 8, pic, pic - 16, pal::raised);
	p.Font(3);
	RawText(p, ix, ty + 8, pic, pic - 16, LeagueFramePlate(Tr(LeagueTierName(tier)), season), LeagueFrameInk(frame), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	const int titleH = PaintKeep(p, tx, ty, tw, "Season title", "Your rank and the season under your name, as in the leaderboard. From 25 games and 12 wins.");
	p.Font(3);
	p.raw = true;
	p.Text(tx, ty + titleH + 2, tw, 20, LeagueTitleLabel(frame), LeagueFrameInk(frame), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	p.raw = false;
	ty += std::max(pic, titleH + 24) + 22;
	// The small print of the elite and of the Glory lost by not playing.
	p.Fill(ix, ty, iw, 1, pal::hairline);
	ty += 14;
	p.Font(3);
	ty += Para(p, ix, ty, iw,
			  "Consul and Imperator go by the place in the leaderboard when the season closes, with 25 games in the season and one in its last "
			  "10 days.",
			  pal::caption) +
		10;
	ty += Para(p, ix, ty, iw, "From 1500 Glory up, every day after 10 without playing costs 25 Glory, never below 1500.", pal::caption);
	return ty - top;
}

// Two ranks and what is between them.
void PaintPair(Painter &p, int cx, int cy, int aw, int ah)
{
	const int size = std::min(ah, aw * 36 / 100), off = aw * 32 / 100;
	DrawLeagueEmblem(p, cx - off - size / 2, cy - size / 2, size, LeagueTier::Centurion);
	DrawLeagueEmblem(p, cx + off - size / 2, cy - size / 2, size, LeagueTier::Tribune);
}

void PaintWay(Painter &p, const State &st, int x, int y, int w, int h)
{
	const auto big = [&p](int cx, int cy, int aw, int size, const char *text, COLORREF c) {
		Display(p, size);
		p.raw = true;
		p.TextCaps(cx - aw / 2, cy - size / 2 - 4, aw, size + 8, text, c, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
		p.raw = false;
	};
	PaintGuideRow(p, st, x, y, w, h, 28, {
		{"Search", "1 vs 1 or 2 vs 2, alone or with your duo.",
			"Pick 1 vs 1 or 2 vs 2, alone or with your duo. The league picks the map and the options of the season.",
			[&](int cx, int cy, int, int ah) {
				const int r = std::min(ah / 2, 74);
				for (int i = 1; i <= 3; i++) PaintArc(p, cx, cy, r * i / 3, 2, i == 3 ? pal::red : pal::edge, i == 3 ? 0.3f : 1.0f);
				PaintArc(p, cx, cy, r, 1, pal::edge, 1.0f);
				DrawLeagueEmblem(p, cx - r / 2, cy - r / 2, r, LeagueTier::Centurion);
			}},
		{"Pairing", "Players of your level. After 5 minutes, anyone.",
			"The league looks for players of your level and widens the range the longer you wait: after 5 minutes, anyone.",
			[&](int cx, int cy, int aw, int ah) {
				PaintPair(p, cx, cy, aw, std::min(ah, 110));
				big(cx, cy, aw / 4, 40, "VS", pal::redText);
			}},
		{"Accept", "In 20 seconds. The game makes the room by itself.",
			"You have 20 seconds to accept. The game makes the room with the season's options, locked.",
			[&](int cx, int cy, int, int ah) {
				const int r = std::min(ah / 2 - 4, 64);
				PaintArc(p, cx, cy, r, 6, pal::button, 1.0f);
				PaintArc(p, cx, cy, r, 6, pal::red, 0.75f);
				big(cx, cy, 2 * r, r, "20", pal::text);
			}},
		{"Play", "Leaving before minute 3 voids the game; later, it is a loss.",
			"If someone leaves before minute 3 the game is void: no Glory for anyone, but whoever left is still locked out of the queue. Later, leaving is a loss.",
			[&](int cx, int cy, int, int ah) { DrawGuideSymbol(p, cx, cy, std::min(ah, 140), "espadas", 0xf1eee8); }},
		{"Result", "Both games report it and the Glory comes at once.",
			"Both games report the result and the league checks that they agree. If they don't, nothing counts until the team reviews the game.",
			[&](int cx, int cy, int aw, int ah) {
				const COLORREF gold = LeagueMetalInk(LeagueMetal::Gold);
				PaintRays(p, cx, cy, std::min(ah, 170) / 2, gold, 70);
				big(cx, cy, aw, std::min(ah * 60 / 100, 84), "+20", gold);
			}},
	}, true);
}

}

void PaintRankLadder(Painter &p, int x, int y, int w, int h, LeagueTier mine)
{
	PaintGlassCard(p, x, y, w, h);
	const int ix = x + kPad, iw = w - 2 * kPad;
	PaintSectionLabel(p, ix, y + 16, iw, 22, "The ranks of the league");
	p.Font(3);
	const int introH = Para(p, ix, y + 48, iw,
		"Six ranks of three divisions, III to I, of 100 Glory each. Above them, Consul and Imperator go by the place in the leaderboard.",
		pal::textDim);
	const int listY = y + 48 + introH + 14;
	const int rowH = std::max(40, std::min(80, (y + h - 12 - listY) / kLeagueTierCount));
	const int emblem = rowH - 8, rangeW = std::min(260, iw / 3);
	for (int i = 0; i < kLeagueTierCount; i++) {
		const LeagueTier tier = static_cast<LeagueTier>(i + 1);
		const int ry = listY + i * rowH;
		const bool own = tier == mine;
		if (own) p.Fill(x + 1, ry, w - 2, rowH, pal::selected);
		if (i && !own && static_cast<LeagueTier>(i) != mine) p.Fill(ix, ry, iw, 1, pal::hairline);
		DrawLeagueEmblem(p, ix, ry + 4, emblem, tier);
		const int tx = ix + emblem + 16, tw = iw - emblem - 16 - rangeW - 12;
		Display(p, rowH >= 60 ? 30 : 24);
		p.TextCaps(tx, ry + 2, tw, rowH / 2 + 4, LeagueTierName(tier), LeagueTierInk(tier), DT_LEFT | DT_BOTTOM | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
		p.Font(3);
		const std::string sub = LeagueTierHasDivisions(tier) ? "III  \xC2\xB7  II  \xC2\xB7  I"
															 : Tr(tier == LeagueTier::Imperator ? "Places 1 to 10" : "Places 11 to 50");
		p.raw = true;
		p.Text(tx, ry + rowH / 2 + 8, tw, 20, sub, pal::caption, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.raw = false;
		p.Font(0);
		p.raw = true;
		p.Text(ix + iw - rangeW, ry, rangeW, own ? rowH / 2 + 6 : rowH, RangeText(tier), own ? pal::text : pal::textDim,
			DT_RIGHT | (own ? DT_BOTTOM : DT_VCENTER) | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.raw = false;
		if (own) Caps(p, ix + iw - rangeW, ry + rowH / 2 + 8, rangeW, 18, "You are here", LeagueTierInk(tier), DT_RIGHT | DT_TOP | DT_SINGLELINE);
	}
}

void PaintRankedGuide(Painter &p, const State &st)
{
	const int mx = st.mouseX, my = st.mouseY;
	const ScreenLayout l = ScreenLayoutFor(st.viewW, st.viewH, false);
	const int m = l.margin, top = l.top, inner = l.w - 2 * m;
	SummaryButton(p, m, top, 150, mx, my, DT_CENTER);
	const int tx = m + 150 + 16;
	p.Font(4);
	const int tabW = std::max({220, p.CapsWidth("Ranks and rewards", 2) + 40, p.CapsWidth("How it works", 2) + 40});
	Segment(p, tx, top, tabW, 44, "Ranks and rewards", st.ranked.guideTab == 0, kRkGuideRanks, mx, my);
	Segment(p, tx + tabW - 1, top, tabW, 44, "How it works", st.ranked.guideTab == 1, kRkGuideRules, mx, my);

	const int y0 = top + 72, h = l.h - m - y0;
	const auto meView = LeagueMeShared();
	const LeagueMeView &me = *meView;
	const LeagueRanked &rk = LeagueMeRanked(me.me, st.ranked.view.queue);
	if (st.ranked.guideTab == 0) {
		const int leftW = (inner - kGap) * 56 / 100;
		PaintRankLadder(p, m, y0, leftW, h, rk.present && rk.placementLeft <= 0 ? rk.tier : LeagueTier::None);
		PaneCard(p, st, kPaneGuideKeeps, m + leftW + kGap, y0, inner - leftW - kGap, h, "When the season closes",
			[&](int x, int top, int w) { return PaintKeepsBody(p, st, rk, x, top, w); });
		return;
	}
	const int wayH = std::min(360, (h - kGap) * 45 / 100), fy = y0 + wayH + kGap, fh = h - wayH - kGap;
	PaintWay(p, st, m, y0, inner, wayH);
	// The figures of the rules, each whole under the mouse: seven columns across the three cards.
	const int col = (inner - 2 * kGap) / 7, gloryW = col * 3, fairW = col * 2;
	PaintGuideFigures(p, st, m, fy, gloryW, fh, "Glory", {
		{"\xC2\xB1" "20", "against a rival of your level", "Each game", "Between 5 and 40 Glory: about 20 against a rival of your level, more for beating a stronger one, less for a weaker one."},
		{"\xC2\xB1" "10", "while your Glory is behind your level", "Hidden level", "Who is stronger goes by a level of your results that isn't shown, not by Glory: a rival with more Glory than you can have a lower level. While your Glory is behind your level, you win up to 10 more and lose up to 10 less."},
		{"5", "placement games each season", "Placement", "Your first 5 games of a season. You start on the cautious side of your level, at most Centurion I, and climb faster from there."},
		{"100", "to go up a division", "Going up", "At 100 Glory you go up a division, with no series. A promotion gives a shield: you don't drop for 3 games."},
		{"75", "in the division below, when you drop", "Going down", "A loss leaves you at 0 in your division at most; losing again at 0 drops you to the one below with 75."},
		{"\xC2\xBD", "from the 3rd game a day against the same players", "Same rivals", "Within a day, the 3rd and 4th games against the same players count half, and from the 5th on nothing."},
	}, 3);
	PaintGuideFigures(p, st, m + gloryW + kGap, fy, fairW, fh, "Fair play", {
		{TrFmt("%s min", {"5"}), "out of the queue for declining a match", "Declining a match", "Or letting the 20 seconds go by: 5 minutes out of the queue, twice as long for each other time that day."},
		{TrFmt("%s min", {"10"}), "or more for leaving a game", "Leaving a game", "A loss (or a void game before minute 3), and 10 minutes, 30 minutes, 2 hours and then a day out of the queue, by your abandons of the last 30 days."},
		{"0", "Glory while the reports disagree", "Reports that disagree", "No Glory for anyone until the league's team reviews the game. You can report a problem from the result."},
		{"24 h", "to report a problem with a result", "Disputes", "You have 24 hours from the end of a game to report a problem with its result."},
	}, 2);
	const int sx = m + gloryW + fairW + 2 * kGap;
	PaintGuideFigures(p, st, sx, fy, m + inner - sx, fh, "Duo and seasons", {
		{"600", "Glory between the two of a duo, at most", "2 vs 2", "Search alone and the league finds you a partner and rivals, or invite a friend to your duo: the leader searches for both, and the two can be at most 600 Glory apart."},
		{"3", "months each season", "Seasons", "Three months each, and the next one starts on its own. Your level moves 30 % back towards the middle and you play your placement games again."},
		{"2", "new maps each season", "Maps", "Each season keeps one map of the last one and brings two new ones."},
		{"14", "days a new Steam account waits", "New accounts", "A Steam account younger than 14 days waits before the ranked queue."},
	}, 2);
}

}
