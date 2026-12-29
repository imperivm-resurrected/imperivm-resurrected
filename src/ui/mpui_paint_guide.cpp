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
#include "ui/gameart.h"
#include "ui/hovertip.h"
#include "ui/leaguerewards.h"
#include "ui/leagueui.h"

#include "ui/mpui_guide.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"

using namespace mpui_impl;

// "How it works": the ranks of the league and what a season leaves; and the way from the queue to the result over the rules' figures. The numbers are the server's (glicko.ts, ranked.ts, league.ts of the league).
namespace mpui_impl {
namespace {

const int kGap = 24, kPad = 24;

LeagueScale ScaleOf(const State &st)
{
	return LeagueScaleOf(st.ranked.view.seasonLoaded && st.ranked.view.season.beta);
}

// The Glory a rank asks for: its hundreds for the six with divisions, the least Glory of the elite for Consul and Imperator.
std::string RangeText(LeagueTier tier, int consulFrom)
{
	const int from = LeagueTierGloryFrom(tier);
	if (tier == LeagueTier::Legate) return TrFmt("From %s Glory", {std::to_string(from)});
	if (from >= 0) return TrFmt("%s to %s Glory", {std::to_string(from), std::to_string(from + 299)});
	return TrFmt("%s Glory or more", {std::to_string(tier == LeagueTier::Imperator ? 1700 : consulFrom)});
}

// Without "Glory", for a narrow column.
std::string ShortRange(LeagueTier tier, int consulFrom)
{
	const int from = LeagueTierGloryFrom(tier);
	if (tier == LeagueTier::Legate) return std::to_string(from) + "+";
	if (from >= 0) return std::to_string(from) + " \xE2\x80\x93 " + std::to_string(from + 299);
	return std::to_string(tier == LeagueTier::Imperator ? 1700 : consulFrom) + "+";
}

const UINT kMiddle = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

// A step of the stairs with its rank standing on it; `brief`: without "Glory" beside its figures; `rk` when it is the player's.
void PaintStep(Painter &p, const State &st, int x, int y, int w, int h, int emblem, LeagueTier tier, bool brief, const LeagueRanked *rk)
{
	const COLORREF ink = LeagueTierInk(tier);
	const int cx = x + w / 2;
	if (rk) PaintRays(p, cx, y - emblem / 2 - 6, emblem * 80 / 100, ink, 60);
	DrawLeagueEmblem(p, cx - emblem / 2, y - emblem - 6, emblem, tier);
	p.Fill(x, y, w, h, pal::raised);
	// The colour of the rank, fading down the step.
	const int bands = 14, tall = std::min(h, 170);
	for (int i = 0; i < bands; i++) PaintTint(p, x, y + tall * i / bands, w, tall * (i + 1) / bands - tall * i / bands, ink, (rk ? 78 : 34) * (bands - i) / bands);
	p.Fill(x, y, w, rk ? 4 : 2, ink);
	if (rk) p.Frame(x, y, w, h, ink);
	const bool wide = w >= 170;
	Display(p, wide ? 30 : 24);
	const std::string name = Tr(LeagueTierName(tier));
	p.raw = true;
	p.TextCaps(x + 4, y + 10, w - 8, 34, name, ink, kMiddle, p.CapsWidth(name, 1) > w - 8 ? 0 : 1);
	p.raw = false;
	Body(p, wide ? 17 : 15);
	const int consulFrom = ScaleOf(st).consulFrom;
	RawText(p, x + 4, y + 44, w - 8, 22, brief ? ShortRange(tier, consulFrom) : RangeText(tier, consulFrom), rk ? pal::text : pal::body, kMiddle);
	if (!LeagueTierHasDivisions(tier)) {
		p.Font(3);
		p.Text(x + 4, y + 66, w - 8, 20, tier == LeagueTier::Imperator ? "Places 1 to 10" : "Places 11 to 50", pal::caption, kMiddle);
	}
	else {
		// The three divisions, those behind the player lit and their own as full as its Glory.
		const int gap = 6, bar = (std::min(w - 24, 150) - 2 * gap) / 3, bx = cx - (3 * bar + 2 * gap) / 2;
		static const char *const roman[] = {"III", "II", "I"};
		for (int i = 0; i < 3; i++) {
			const int division = 3 - i, dx = bx + i * (bar + gap);
			const bool own = rk && rk->division == division;
			p.Font(3);
			RawText(p, dx, y + 66, bar, 18, roman[i], own ? pal::text : pal::caption, kMiddle);
			p.Fill(dx, y + 85, bar, 4, rk ? pal::button : pal::edge);
			if (rk && rk->division > division) continue;
			if (own) p.Fill(dx, y + 85, std::max(2, bar * std::max(0, std::min(100, rk->glory % 100)) / 100), 4, ink);
			else if (rk) p.Fill(dx, y + 85, bar, 4, ink);
		}
	}
	const char *rule = LeagueTierHasDivisions(tier) ? "Three divisions, III to I, of 100 Glory each." : tier == LeagueTier::Imperator ? "Imperator goes to the best 10 when the season closes." : "Consul goes to the best 50 when the season closes.";
	HoverTip(p, x, y - emblem - 6, w, h + emblem + 6, st.mouseX, st.mouseY, name, Tr(rule));
	if (!rk) return;
	// What the player has, where the step has room for it.
	if (h >= 150) {
		Display(p, 34);
		RawText(p, x + 4, y + 98, w - 8, 36, std::to_string(rk->glory), pal::text, kMiddle);
		Caps(p, x + 4, y + 132, w - 8, 18, "You are here", ink, kMiddle, 1);
	}
	else Caps(p, x + 4, y - emblem - 28, w - 8, 18, "You are here", ink, kMiddle, 1);
}

// What a reward asks for: how much of it there is, over its bar.
int PaintNeed(Painter &p, int x, int y, int w, const char *label, int has, int needs)
{
	const bool done = has >= needs;
	Body(p, 15);
	p.Text(x, y, w - 70, 20, label, pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	RawText(p, x + w - 70, y, 70, 20, std::to_string(std::min(has, needs)) + " / " + std::to_string(needs), done ? pal::ok : pal::text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	p.Fill(x, y + 23, w, 3, pal::button);
	if (has > 0) p.Fill(x, y + 23, w * std::min(has, needs) / needs, 3, done ? pal::ok : pal::red);
	return 34;
}

void PaintRewards(Painter &p, const State &st, const LeagueRanked &rk, int x, int y, int w, int h)
{
	const LeagueRankedView &v = st.ranked.view;
	const LeagueRewardPreview today = LeagueRewardsToday(rk, v.seasonLoaded && v.season.beta);
	PaintGlassCard(p, x, y, w, h);
	PaintSectionLabel(p, x + kPad, y + 14, w / 3, 22, "When the season closes");
	p.Font(3);
	p.Text(x + w / 3 + kPad, y + 14, w * 2 / 3 - 2 * kPad, 22, "Those of the highest rank you reach, and they are yours for good.", pal::caption, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	// In the player's own rank, or in Centurion's before they have one.
	LeagueFrame frame;
	frame.tier = today.tier != LeagueTier::None ? today.tier : LeagueTier::Centurion;
	frame.season = v.seasonLoaded ? v.season.number : rk.season;
	frame.seasonName = v.seasonLoaded ? LeagueSeasonName(v.season, v.lang) : std::string();
	const COLORREF ink = LeagueFrameInk(frame);
	const int top = y + 46, bodyH = h - 47;
	const struct {
		const char *title, *tip;
		int games, wins;
	} cells[] = {
		{"Vexillum", "Next to your name, wherever it shows. From 10 games and 5 wins in the season.", kLeagueVexillumGames, kLeagueVexillumWins},
		{"Avatar frame", "The metal of your rank around your avatar. From 25 games and 12 wins.", kLeagueFrameGames, kLeagueFrameWins},
		{"Season title", "Your rank and the season under your name, as in the leaderboard. From 25 games and 12 wins.", kLeagueFrameGames, kLeagueFrameWins},
		{"Consul and Imperator", "Consul and Imperator go by the place in the leaderboard when the season closes, with 25 games in the season and one in its last 10 days. From 1500 Glory up, every day after 10 without playing costs 25 Glory, never below 1500.", 0, 0},
	};
	p.Fill(x + 1, top, w - 2, 1, pal::hairline);
	// The picture over the words where there is height for both, beside them where there is not.
	const bool tall = bodyH >= 236;
	const int needsH = 34 + 28 + 2 * 34;
	for (int i = 0; i < 4; i++) {
		const int cx = x + i * w / 4, cw = (i + 1) * w / 4 - i * w / 4, pad = tall ? 24 : 14;
		if (i) p.Fill(cx, top + 1, 1, bodyH - 1, pal::hairline);
		const int picW = tall ? cw - 2 * pad : std::min(84, cw * 30 / 100), picH = tall ? bodyH - needsH - 18 : std::min(bodyH - 20, 110);
		const int px = cx + pad, py = tall ? top + 14 : top + (bodyH - picH) / 2, mx = px + picW / 2, my = py + picH / 2;
		const int size = std::min({picH - (tall ? 16 : 0), picW, 132});
		if (i == 0) {
			if (tall) PaintRays(p, mx, my, size * 70 / 100, ink, 46);
			DrawLeagueBadge(p, mx - size / 2, my - size / 2, size, LeagueVexillumBadge(frame.tier, false, frame.season));
		}
		else if (i == 1) PaintFramedAvatar(p, mx - size / 2 + 4, my - size / 2 + (tall ? 0 : 4), size - 8, SteamOwnId(), st.player, frame);
		else if (i == 2) {
			// As it is read under a name.
			const int ph = tall ? std::min(picH - 16, 84) : 62, pw = tall ? std::min(picW, 300) : picW;
			p.Fill(mx - pw / 2, my - ph / 2, pw, ph, pal::well);
			p.Fill(mx - pw / 2, my - ph / 2, 3, ph, ink);
			Body(p, tall ? 20 : 14, true);
			RawText(p, mx - pw / 2 + 8, my - ph / 2 + (tall ? 12 : 8), pw - 12, 26, st.player, pal::text, kMiddle);
			Body(p, tall ? 17 : 13);
			RawText(p, mx - pw / 2 + 8, my + (tall ? 4 : 2), pw - 12, 24, tall ? LeagueTitleLabel(frame) : Tr(LeagueTierName(frame.tier)), ink, kMiddle);
		}
		else {
			const int one = tall ? std::min(size, picW / 2 - 6) : std::min(size, picH / 2);
			if (tall) {
				DrawLeagueEmblem(p, mx - one - 4, my - one / 2, one, LeagueTier::Praetorian);
				DrawLeagueEmblem(p, mx + 4, my - one / 2, one, LeagueTier::Imperator);
			}
			else {
				DrawLeagueEmblem(p, mx - one / 2, my - one, one, LeagueTier::Imperator);
				DrawLeagueEmblem(p, mx - one / 2, my, one, LeagueTier::Praetorian);
			}
		}
		const int tx = tall ? px : px + picW + 14, tw = cx + cw - pad - tx;
		int ty = tall ? top + bodyH - needsH : top + (bodyH - 32 - 68) / 2;
		Display(p, tall ? 28 : 22);
		p.TextCaps(tx, ty, tw, 30, cells[i].title, pal::text, tall ? kMiddle : DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
		ty += tall ? 42 : 32;
		if (cells[i].games) {
			ty += PaintNeed(p, tx, ty, tw, "Games", today.games, cells[i].games);
			PaintNeed(p, tx, ty, tw, "Wins", today.wins, cells[i].wins);
		}
		else {
			ty += PaintNeed(p, tx, ty, tw, "Games", today.games, kLeagueFrameGames);
			Body(p, 15);
			p.Text(tx, ty, tw - 50, 20, "Glory a day without playing", pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
			RawText(p, tx + tw - 50, ty, 50, 20, "\xE2\x88\x92" "25", pal::redText, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		}
		HoverTip(p, cx + 1, top + 1, cw - 1, bodyH - 1, st.mouseX, st.mouseY, Tr(cells[i].title), Tr(cells[i].tip));
	}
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
	const std::string won = "+" + std::to_string(ScaleOf(st).even);
	PaintGuideRow(p, st, x, y, w, h, 28, {
		{"Search", "1 vs 1 or 2 vs 2, alone or with your duo.",
			"Pick 1 vs 1 or 2 vs 2, alone or with your duo. The league picks the map and the options of the season.",
			[&](int cx, int cy, int, int ah) {
				const int r = std::min(ah / 2, 74);
				for (int i = 1; i <= 3; i++) PaintArc(p, cx, cy, r * i / 3, 2, i == 3 ? pal::red : pal::edge, i == 3 ? 0.3f : 1.0f);
				PaintArc(p, cx, cy, r, 1, pal::edge, 1.0f);
				DrawLeagueEmblem(p, cx - r / 2, cy - r / 2, r, LeagueTier::Centurion);
			}},
		{"Pairing", "Players of your level. After 2 minutes, anyone.",
			"The league looks for players of your level and widens the range the longer you wait: after 2 minutes, anyone.",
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
			[&](int cx, int cy, int, int ah) { DrawGameArtAt(p, cx, cy, std::min(ah, 140), "battle"); }},
		{"Result", "Both games report it and the Glory comes at once.",
			"Both games report the result and the league checks that they agree. If they don't, nothing counts until the team reviews the game.",
			[&](int cx, int cy, int aw, int ah) {
				const COLORREF gold = LeagueMetalInk(LeagueMetal::Gold);
				PaintRays(p, cx, cy, std::min(ah, 170) / 2, gold, 70);
				big(cx, cy, aw, std::min(ah * 60 / 100, 84), won.c_str(), gold);
			}},
	}, true);
}

}

void PaintRankLadder(Painter &p, const State &st, int x, int y, int w, int h, const LeagueRanked &rk)
{
	PaintGlassCard(p, x, y, w, h);
	PaintSectionLabel(p, x + kPad, y + 14, w - 2 * kPad, 22, "The ranks of the league");
	const bool placed = rk.present && rk.placementLeft <= 0 && rk.tier != LeagueTier::None;
	const int gap = w >= 1300 ? 12 : 8, ix = x + kPad, iw = w - 2 * kPad, cw = (iw - gap * (kLeagueTierCount - 1)) / kLeagueTierCount;
	// From the lowest step, as tall as its words, to the highest, which leaves room over it for its emblem.
	const int base = y + h - 1, low = 100, emblem = std::max(56, std::min({cw - 8, 150, (h - 40) * 36 / 100})), high = std::max(low + 40, std::min(h - 58 - emblem, low + (kLeagueTierCount - 1) * 80));
	Body(p, cw >= 170 ? 17 : 15);
	bool brief = false;
	p.raw = true;
	for (int i = 1; i <= kLeagueTierCount; i++) brief = brief || p.TextWidth(RangeText(static_cast<LeagueTier>(i), ScaleOf(st).consulFrom)) > cw - 12;
	p.raw = false;
	for (int i = 0; i < kLeagueTierCount; i++) {
		const LeagueTier tier = static_cast<LeagueTier>(i + 1);
		const int step = low + (high - low) * i / (kLeagueTierCount - 1);
		PaintStep(p, st, ix + i * (cw + gap), base - step, cw, step, emblem, tier, brief, placed && tier == rk.tier ? &rk : nullptr);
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
		const int rewardsH = std::min(340, std::max(190, (h - kGap) * 43 / 100)), stairsH = h - kGap - rewardsH;
		PaintRankLadder(p, st, m, y0, inner, stairsH, rk);
		PaintRewards(p, st, rk, m, y0 + stairsH + kGap, inner, rewardsH);
		return;
	}
	const int wayH = std::min(360, (h - kGap) * 45 / 100), fy = y0 + wayH + kGap, fh = h - wayH - kGap;
	PaintWay(p, st, m, y0, inner, wayH);
	// The figures of the rules, each whole under the mouse: seven columns across the three cards.
	const int col = (inner - 2 * kGap) / 7, gloryW = col * 3, fairW = col * 2;
	const LeagueScale scale = ScaleOf(st);
	const std::string even = std::to_string(scale.even), pull = std::to_string(scale.pull);
	const std::string eachGame = TrFmt("Between 5 and %s Glory: about %s against a rival of your level, more for beating a stronger one, less for a weaker one.", {std::to_string(scale.most), even});
	const std::string hidden = TrFmt("Who is stronger goes by a level of your results that isn't shown, not by Glory: a rival with more Glory than you can have a lower level. While your Glory is behind your level, you win up to %s more and lose up to %s less.", {pull, pull});
	PaintGuideFigures(p, st, m, fy, gloryW, fh, "Glory", {
		{"\xC2\xB1" + even, "against a rival of your level", "Each game", eachGame.c_str()},
		{"\xC2\xB1" + pull, "while your Glory is behind your level", "Hidden level", hidden.c_str()},
		{"5", "placement games each season", "Placement", "Your first 5 games of a season. You start on the cautious side of your level, at most Centurion I, and climb faster from there."},
		{"100", "to go up a division", "Going up", "At 100 Glory you go up a division, with no series. A promotion gives a shield: you don't drop for 3 games."},
		{"75", "in the division below, when you drop", "Going down", "A loss leaves you at 0 in your division at most; losing again at 0 drops you to the one below with 75."},
		{"\xC2\xBD", "from the 3rd game a day against the same players", "Same rivals", "Within a day, the 3rd and 4th games against the same players count half, and from the 5th on nothing."},
	}, 3);
	PaintGuideFigures(p, st, m + gloryW + kGap, fy, fairW, fh, "Fair play", {
		{TrFmt("%s min", {"5"}), "out of the queue for declining a match", "Declining a match", "5 minutes out of the queue, twice as long for each other time that day. Letting the 20 seconds go by does the same, except the first time each day. Calling the match off once accepted, or not being ready in time, also costs 30 Glory, except in placement."},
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
