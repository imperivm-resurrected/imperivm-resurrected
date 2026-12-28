// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/clanemblem.h"
#include "core/clanwar.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/leagueclient_clans.h"
#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/hovertip.h"
#include "ui/leaguemapthumb.h"
#include "ui/leaguemodsprep.h"
#include "ui/leagueui.h"
#include "ui/mpui_clans.h"
#include "ui/mpui_clans_kit.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/mpui_tourney_kit.h"
#include "ui/provincemap.h"

using namespace mpui_impl;
using namespace mpui_impl::clans_kit;

namespace mpui_impl {
namespace {

const COLORREF kGold = RGB(0xd9, 0xb0, 0x4a);

// The map on show: the month being fought, or one that ended.
struct Shown {
	bool past = false, loaded = false;
	int64_t startsAt = 0, endsAt = 0;
	int owners[kProvinces] = {};
	const std::vector<WarClan> *clans = nullptr;

	const WarClan *Clan(int id) const
	{
		for (const WarClan &c : *clans) {
			if (id && c.id == id) return &c;
		}
		return nullptr;
	}
};

Shown Showing(const ClansScreen &c)
{
	const ClansView &v = *c.view;
	Shown s;
	s.past = c.past != 0;
	s.loaded = s.past ? v.campaignLoaded && v.campaignId == c.past : v.warLoaded;
	s.clans = s.past ? &v.campaign.clans : &v.war.clans;
	s.startsAt = s.past ? v.campaign.startsAt : v.war.startsAt;
	s.endsAt = s.past ? v.campaign.endsAt : v.war.endsAt;
	for (int i = 0; i < kProvinces; i++) s.owners[i] = s.past ? v.campaign.owners[i] : v.war.held[i].clan;
	return s;
}

void Shaded(Painter &p, int x, int y, int w, int h, const std::string &text, COLORREF c)
{
	RawText(p, x + 1, y + 1, w, h, text, RGB(8, 6, 5), kMiddle);
	RawText(p, x, y, w, h, text, c, kMiddle);
}

// From where an attack comes: the province of the attacker closest to it.
int AttackFrom(const Shown &s, const WarAttack &a)
{
	int best = -1;
	double closest = 1e9;
	const WarProvince &to = WarProvinces()[a.province];
	for (int i = 0; i < kProvinces; i++) {
		if (s.owners[i] != a.from.id) continue;
		const double d = std::hypot(WarProvinces()[i].x - to.x, WarProvinces()[i].y - to.y);
		if (d < closest) closest = d, best = i;
	}
	return best;
}

void PaintAttackLine(Painter &p, const ProvinceMapPlace &at, int from, int to, int gap)
{
	// Its strokes are told from the corner of the square they fit in.
	const WarProvince &f = WarProvinces()[from], &t = WarProvinces()[to];
	const int left = std::min(at.X(f.x), at.X(t.x)) - 12, top = std::min(at.Y(f.y), at.Y(t.y)) - 12;
	const double x0 = at.X(f.x) - left, y0 = at.Y(f.y) - top, x1 = at.X(t.x) - left, y1 = at.Y(t.y) - top;
	const int size = static_cast<int>(std::max(std::abs(x1 - x0), std::abs(y1 - y0))) + 24;
	const double length = std::hypot(x1 - x0, y1 - y0);
	if (length < 2.2 * gap) return;
	const double ux = (x1 - x0) / length, uy = (y1 - y0) / length;
	std::vector<Stroke> strokes;
	const auto add = [&](double ax, double ay, double bx, double by) { strokes.push_back({static_cast<float>(ax), static_cast<float>(ay), static_cast<float>(bx), static_cast<float>(by)}); };
	const double end = length - gap - 4;
	for (double d = gap; d < end - 6; d += 13) add(x0 + ux * d, y0 + uy * d, x0 + ux * std::min(end - 4, d + 7), y0 + uy * std::min(end - 4, d + 7));
	const double tx = x0 + ux * end, ty = y0 + uy * end;
	for (const int turn : {-1, 1}) add(tx, ty, tx - ux * 11 + turn * uy * 7, ty - uy * 11 - turn * ux * 7);
	PaintStrokes(p, left, top, size, strokes, 5.5f, RGB(10, 7, 6));
	PaintStrokes(p, left, top, size, strokes, 3, RGB(0xff, 0x5a, 0x5e));
}


void PaintMap(Painter &p, const State &st, const Shown &s, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	const ClansView &v = *c.view;
	const ProvinceMapPlace at = ProvinceMapIn(x, y, w, h);
	ProvinceMapSpec spec;
	spec.x = x;
	spec.y = y;
	spec.w = w;
	spec.h = h;
	spec.chosen = c.province;
	if (p.Hover(x, y, w, h, st.mouseX, st.mouseY)) spec.hot = ProvinceAt(((st.mouseX - p.ox) / p.s - at.x) / at.scale, ((st.mouseY - p.oy) / p.s - at.y) / at.scale);
	const std::vector<uint32_t> colours = WarColours(*s.clans);
	for (int i = 0; i < kProvinces; i++) {
		const WarClan *owner = s.Clan(s.owners[i]);
		if (owner) spec.looks[i] = {owner->id, colours[static_cast<size_t>(owner - s.clans->data())]};
	}
	PaintProvinceMap(p, spec);
	p.AddHit(x, y, w, h, kClanAct, ClanArg(kClProvince, kProvinces));
	const int64_t now = LeagueServerNowMs();
	const ClanMine &mine = v.mine;
	const int own = mine.clan.row.id, eh = std::max(22, std::min(76, static_cast<int>(60 * at.scale + 0.5))), badge = std::max(24, eh * 7 / 10);
	const bool names = at.scale >= 0.52, live = !s.past && v.war.id;
	if (live) {
		for (const WarAttack &a : v.war.attacks) {
			const int from = a.province >= 0 ? AttackFrom(s, a) : -1;
			if (from >= 0) PaintAttackLine(p, at, from, a.province, eh / 2 + 6);
		}
	}
	for (int i = 0; i < kProvinces; i++) {
		const WarProvince &k = WarProvinces()[i];
		const int cx = at.X(k.x), cy = std::max(y + eh / 2 + 4, at.Y(k.y));
		const WarClan *owner = s.Clan(s.owners[i]);
		const bool lit = i == spec.hot || i == spec.chosen;
		int below = cy + eh / 2 + 1;
		if (owner) DrawClanEmblem(p, cx - ClanEmblemWidth(eh) / 2, cy - eh / 2, eh, owner->emblem);
		else {
			// A free province the clan can take today tells it with the standard it would be taken with.
			const bool open = live && mine.Runs() && !WarMoveOn(v.war, mine.war, own, mine.clan.row.members, i, now).why;
			if (open) DrawGameArtAt(p, cx, cy, std::max(26, eh * 11 / 10), "standard", GameArtLook::Cut);
			else p.Diamond(cx, cy, std::max(3, eh / 9), RGB(0x9a, 0x92, 0x88));
			below = cy + (open ? std::max(11, eh * 2 / 5) : std::max(3, eh / 9)) + 2;
		}
		if (live) {
			if (v.war.AttackOn(i)) DrawGameArtAt(p, cx + eh * 5 / 12, cy - eh * 5 / 12, badge, "battle", GameArtLook::CoinBad);
			else if (v.war.held[i].safeUntil > now) DrawGameArtAt(p, cx + eh * 5 / 12, cy - eh * 5 / 12, badge, "defence", GameArtLook::Coin);
		}
		if (names || lit) {
			p.Font(3);
			p.raw = true;
			const std::string name = Tr(k.name);
			const int tw = p.TextWidth(name) + 8, tx = std::max(x + 2, std::min(x + w - tw - 2, cx - tw / 2));
			p.raw = false;
			Shaded(p, tx, std::min(y + h - 22, below), tw, 19, name, lit ? pal::text : owner ? RGB(0xd9, 0xd4, 0xca) : RGB(0xa8, 0xa0, 0x96));
		}
	}
	p.Frame(x, y, w, h, pal::hairline);
	if (spec.hot < 0 || c.dialog) return;
	const WarProvince &k = WarProvinces()[spec.hot];
	const WarClan *owner = s.Clan(s.owners[spec.hot]);
	std::string text = Tr(WarRegionName(k.region));
	if (owner) text += " \xC2\xB7 " + owner->name;
	else if (s.loaded) text += " \xC2\xB7 " + Tr("Free");
	p.raw = true;
	HoverTip(p, static_cast<int>((st.mouseX - p.ox) / p.s) - 10, static_cast<int>((st.mouseY - p.oy) / p.s) - 16, 20, 34, st.mouseX, st.mouseY, Tr(k.name), text);
	p.raw = false;
}

// "+3 a day" at the right of a box, in gold; returns its width.
int PaintDaily(Painter &p, int right, int y, int h, int day)
{
	Body(p, 16, true);
	p.raw = true;
	const std::string text = "+" + std::to_string(day);
	const int w = p.TextWidth(text) + 4;
	p.Text(right - w, y, w, h, text, day ? kGold : pal::disabled, kRight);
	p.raw = false;
	return w;
}

// The province chosen on the map: what it is worth, whose it is and what can be done about it.
int PaintProvince(Painter &p, const State &st, const Shown &s, int x, int y, int w)
{
	const ClansScreen &c = st.clans;
	const ClansView &v = *c.view;
	const int top = y, i = c.province, ix = x + 24, iw = w - 48;
	const WarProvince &k = WarProvinces()[i];
	const WarClan *owner = s.Clan(s.owners[i]);
	const int64_t now = LeagueServerNowMs();
	const bool closeHot = p.Hover(x + w - 46, y + 8, 36, 36, st.mouseX, st.mouseY);
	Caps(p, ix, y + 18, iw - 40, 20, WarRegionName(k.region), pal::caption, kLeft, 1);
	PaintStrokes(p, x + w - 46, y + 8, 36, {{12, 12, 24, 24}, {24, 12, 12, 24}}, 2, closeHot ? pal::text : pal::textDim);
	p.AddHit(x + w - 46, y + 8, 36, 36, kClanAct, ClanArg(kClProvince, 0xff));
	BigName(p, ix, y + 38, iw, 48, Tr(k.name), 44);
	y += 96;
	// The land its battles are fought on.
	const int thumb = 92;
	PaintLeagueMapThumb(p, ix, y, thumb, k.terrain);
	HoverTip(p, ix, y, thumb, thumb, st.mouseX, st.mouseY, Tr("Its battles"), LeagueMapText(k.terrain) + " \xC2\xB7 " + Tr(k.season == 2 ? "Winter" : k.season == 1 ? "Autumn" : "Spring"));
	const int tx = ix + thumb + 18, tw = iw - thumb - 18;
	Display(p, 34);
	const std::string value = "+" + std::to_string(std::max(1, v.war.Value(i)));
	p.raw = true;
	const int vw = p.TextWidth(value) + 8;
	p.Text(tx, y - 4, vw, 40, value, kGold, kLeft);
	p.raw = false;
	Caps(p, tx + vw, y + 6, tw - vw, 24, "a day", pal::caption, kLeft, 1);
	// Its region: each province as whoever has it, for what is missing to see it whole.
	int count = 0;
	for (const WarProvince &o : WarProvinces()) count += o.region == k.region;
	const int step = std::min(38, (x + w - 14 - tx) / std::max(1, count)), cell = step - (step < 38 ? 1 : 4), tiny = std::min(32, cell);
	int rx = tx;
	for (int o = 0; o < kProvinces; o++) {
		if (WarProvinces()[o].region != k.region) continue;
		const WarClan *holds = s.Clan(s.owners[o]);
		const bool hot = p.Hover(rx, y + 46, cell, 42, st.mouseX, st.mouseY);
		if (o == i || hot) p.Fill(rx, y + 46, cell, 42, o == i ? pal::selected : pal::raised);
		if (holds) DrawClanEmblem(p, rx + (cell - ClanEmblemWidth(tiny)) / 2, y + 67 - tiny / 2, tiny, holds->emblem);
		else p.Diamond(rx + cell / 2, y + 67, 5, RGB(0x7a, 0x74, 0x6c));
		if (o != i) p.AddHit(rx, y + 46, cell, 42, kClanAct, ClanArg(kClProvince, o));
		HoverTip(p, rx, y + 46, cell, 42, st.mouseX, st.mouseY, Tr(WarProvinces()[o].name), holds ? holds->name : Tr("Free"));
		rx += step;
	}
	y += thumb + 16;
	const WarAttack *attack = s.past ? nullptr : v.war.AttackOn(i);
	p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	y += 12;
	if (owner) {
		const bool hot = p.Hover(x + 1, y - 4, w - 2, 56, st.mouseX, st.mouseY);
		if (hot) p.Fill(x + 1, y - 4, w - 2, 56, pal::raised);
		DrawClanEmblem(p, ix, y, 48, owner->emblem);
		Body(p, 18, true);
		RawText(p, ix + 56, y + 2, iw - 56, 26, owner->name, pal::text);
		p.Font(3);
		const int64_t since = s.past ? 0 : v.war.held[i].since;
		if (since) RawText(p, ix + 56, y + 26, iw - 56, 22, TrFmt("held for %s", {ClanTimeText(now - since)}), pal::caption);
		p.AddHit(x + 1, y - 4, w - 2, 56, kClanAct, ClanArg(kClOpen, owner->id));
		y += 60;
	}
	if (attack) {
		p.Fill(ix, y, iw, 64, RGB(0x2a, 0x11, 0x12));
		p.Fill(ix, y, 3, 64, pal::red);
		DrawClanEmblem(p, ix + 14, y + 11, 42, attack->from.emblem);
		Body(p, 17, true);
		RawText(p, ix + 66, y + 9, iw - 76, 24, TrFmt("%s attacks it", {attack->from.name}), pal::text);
		p.Font(3);
		RawText(p, ix + 66, y + 33, iw - 76, 22, attack->playAt ? mpui_tourney_impl::WhenText(attack->playAt) : TrFmt("%s to answer", {ClanTimeText(std::max<int64_t>(0, attack->endsAt - now))}), pal::caption);
		y += 76;
	}
	const ClanMine &mine = v.mine;
	if (s.past || !v.war.id || !mine.clan.Present() || (owner && owner->id == mine.clan.row.id) || attack) return y + 6 - top;
	const WarMove move = WarMoveOn(v.war, mine.war, mine.clan.row.id, mine.clan.row.members, i, now);
	if (move.why) {
		p.raw = true;
		Body(p, 16);
		const std::string why = move.until ? TrFmt(move.why, {ClanTimeText(move.until - now)}) : Tr(move.why);
		const int wh = std::min(70, p.Measure(iw, why) + 4);
		p.TextWrapped(ix, y, iw, wh, why, pal::caption);
		p.raw = false;
		return y + wh + 16 - top;
	}
	if (!mine.Runs()) return y + 6 - top;
	const std::string label = Tr(move.claim ? "Plant the standard" : "Attack");
	Click(p, st, ix, y, iw, 46, label, ClanArg(move.claim ? kClClaim : kClAttack, i), !v.busy, true);
	if (move.claim) HoverTip(p, ix, y, iw, 46, st.mouseX, st.mouseY, label, Tr("The province is the clan's at once. It takes one standard, and one free province a day is the most."));
	else HoverTip(p, ix, y, iw, 46, st.mouseX, st.mouseY, label, Tr("You offer three days and they pick one. It takes one standard."));
	return y + 62 - top;
}

}

int PaintWarRules(Painter &p, int x, int y, int w, int tall)
{
	const int top = y;
	const struct {
		const char *art, *title, *text;
	} rules[] = {
		{"standard", "Standards", "The clan has one at the start of the month and one more for each errand of the week."},
		{"claim", "Free provinces", "One a day, with a standard. After the first one, only those that touch yours."},
		{"assault", "Attacks", "You offer three days within the hours the rival defends at, and they pick one. A clan without its players there at the hour loses."},
		{"augustus", "The month", "Each province gives points every day, and a whole region gives more. The clan with the most wins its frame and stays in the history."},
	};
	const int n = static_cast<int>(std::size(rules));
	// The largest pictures and letters that fit, and what is left shared among the four.
	int art = 0, title = 0, text = 0, side = 0, all = 0, rows[std::size(rules)] = {};
	const auto fits = [&](int a, int t, int b) {
		art = a;
		title = t;
		text = b;
		side = GameArtWidth(a) + 16;
		all = 0;
		Body(p, b);
		for (int k = 0; k < n; k++) all += rows[k] = std::max(a, t + 9 + p.Measure(w - side, Tr(rules[k].text)) + 2);
		return all + n * 24 <= tall;
	};
	if (!fits(96, 21, 17) && !fits(76, 20, 17)) fits(58, 18, 16);
	const int gap = std::max(12, (tall - all) / n);
	for (int k = 0; k < n; k++) {
		const int at = y + gap / 2;
		if (k) p.Fill(x, y, w, 1, pal::hairline);
		DrawGameArt(p, x, at, art, rules[k].art);
		Body(p, title, true);
		p.Text(x + side, at - 2, w - side, title + 8, rules[k].title, pal::text, kLeft);
		Body(p, text);
		p.TextWrapped(x + side, at + title + 7, w - side, rows[k] - title - 7, rules[k].text, pal::textDim);
		y += rows[k] + gap;
	}
	return y - top;
}

namespace {

std::string LineText(const WarLine &l)
{
	if (l.how == "claimed") return TrFmt("%s plants its standard", {l.clan.name});
	if (l.how == "held") return TrFmt("%s defends it against %s", {l.clan.name, l.other.name});
	if (l.how == "ceded") return TrFmt("%s gives it up to %s", {l.other.name, l.clan.name});
	if (l.how == "unanswered") return TrFmt("%s takes it: %s did not answer", {l.clan.name, l.other.name});
	if (l.how == "absent") return TrFmt("For %s: %s did not come", {l.clan.name, l.other.name});
	return TrFmt("%s takes it from %s", {l.clan.name, l.other.name});
}

int PaintSideClans(Painter &p, const State &st, const Shown &s, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	const ClansView &v = *c.view;
	const int top = y, own = v.mine.clan.row.id;
	if (c.province >= 0) {
		y += PaintProvince(p, st, s, x, y, w);
		p.Fill(x + 1, y - 1, w - 2, 1, pal::lineStrong);
	}
	if (!s.past && !v.war.id) {
		Heading(p, x, y, w, Tr("How it is played"));
		y += 50;
		y += PaintWarRules(p, x + 24, y, w - 48, c.province >= 0 || !v.war.past.empty() ? 0 : top + h - y);
	}
	else Heading(p, x, y, w, Tr("Dominion"), s.clans->empty() ? std::string() : Tr("points"));
	if (s.past || v.war.id) y += 50;
	if (s.clans->empty() && (s.past || v.war.id)) {
		Empty(p, x, y, w, 150, s.past ? "Nobody fought that month." : "The whole map is free.");
		y += 150;
	}
	int place = 0;
	for (const WarClan &k : *s.clans) {
		place++;
		const int rowH = 52;
		const bool hot = p.Hover(x + 1, y, w - 2, rowH, st.mouseX, st.mouseY);
		if (k.id == own || hot) p.Fill(x + 1, y, w - 2, rowH, k.id == own ? pal::selected : pal::raised);
		if (k.id == own) p.Fill(x + 1, y, 3, rowH, pal::red);
		Display(p, 24);
		RawText(p, x + 14, y, 28, rowH, std::to_string(place), PlaceInk(place), kMiddle);
		DrawClanEmblem(p, x + 50, y + 7, 38, k.emblem);
		p.raw = true;
		Body(p, 18, true);
		const std::string points = Thousands(k.points);
		const int pw = p.TextWidth(points) + 4, right = x + w - 24;
		p.Text(right - pw, y + (s.past ? 0 : 5), pw, s.past ? rowH : 24, points, pal::text, kRight);
		p.raw = false;
		if (!s.past) {
			const int dw = PaintDaily(p, right, y + 27, 20, k.day);
			HoverTip(p, right - std::max(pw, dw), y, std::max(pw, dw), rowH, st.mouseX, st.mouseY, Tr("Points of dominion"), TrFmt("%s so far and %s more each day with what it holds now.", {points, std::to_string(k.day)}));
		}
		Body(p, 17, true);
		RawText(p, x + 96, y + 5, right - pw - 12 - x - 96, 24, k.name, pal::text);
		p.Font(3);
		RawText(p, x + 96, y + 28, right - pw - 12 - x - 96, 20, k.provinces == 1 ? Tr("1 province") : TrFmt("%s provinces", {std::to_string(k.provinces)}), pal::caption);
		p.AddHit(x + 1, y, right - pw - x - 12, rowH, kClanAct, ClanArg(kClOpen, k.id));
		y += rowH;
	}
	return y - top;
}

const int kNewsAir = 8;

// The battles to come, what has happened and the months gone by; `under`: something is painted over them.
int PaintSideNews(Painter &p, const State &st, const Shown &s, int x, int y, int w, bool under)
{
	const ClansScreen &c = st.clans;
	const ClansView &v = *c.view;
	const int top = y;
	const int64_t now = LeagueServerNowMs();
	const auto divide = [&] {
		if (under || y > top) p.Fill(x + 1, y, w - 2, 1, pal::lineStrong);
	};
	if (!s.past && !v.war.attacks.empty()) {
		divide();
		Heading(p, x, y, w, Tr("Battles to come"));
		y += 50;
		for (const WarAttack &a : v.war.attacks) {
			const int rowH = 58;
			if (p.Hover(x + 1, y, w - 2, rowH, st.mouseX, st.mouseY)) p.Fill(x + 1, y, w - 2, rowH, pal::raised);
			DrawClanEmblem(p, x + 22, y + 9, 40, a.from.emblem);
			Display(p, 20);
			RawText(p, x + 58, y + 9, 26, 40, "VS", pal::redText, kMiddle);
			DrawClanEmblem(p, x + 86, y + 9, 40, a.to.emblem);
			Body(p, 17, true);
			RawText(p, x + 138, y + 7, w - 160, 24, Tr(WarProvinces()[a.province].name), pal::text);
			p.Font(3);
			PaintPiecesLine(p, x + 138, y + 31, w - 160, 20, {a.playAt ? mpui_tourney_impl::WhenText(a.playAt) : TrFmt("%s to answer", {ClanTimeText(std::max<int64_t>(0, a.endsAt - now))}), Tr(SizeText(a.size))});
			p.AddHit(x + 1, y, w - 2, rowH, kClanAct, ClanArg(kClProvince, a.province));
			HoverTip(p, x + 18, y, 112, rowH, st.mouseX, st.mouseY, std::string(), TrFmt("%s vs %s", {a.from.name, a.to.name}));
			y += rowH;
		}
	}
	if (!s.past && !v.war.log.empty()) {
		divide();
		Heading(p, x, y, w, Tr("What has happened"));
		y += 50;
		for (const WarLine &l : v.war.log) {
			if (l.province < 0) continue;
			const int rowH = 56;
			if (p.Hover(x + 1, y, w - 2, rowH, st.mouseX, st.mouseY)) p.Fill(x + 1, y, w - 2, rowH, pal::raised);
			DrawClanEmblem(p, x + 22, y + 9, 38, l.clan.emblem);
			p.Font(3);
			p.raw = true;
			const std::string ago = Ago(l.at);
			const int aw = std::min(120, p.TextWidth(ago) + 4);
			p.Text(x + w - 24 - aw, y + 7, aw, 24, ago, pal::caption, kRight);
			p.raw = false;
			Body(p, 17, true);
			RawText(p, x + 70, y + 7, w - 70 - 32 - aw, 24, Tr(WarProvinces()[l.province].name), pal::text);
			p.Font(3);
			RawText(p, x + 70, y + 30, w - 94, 20, LineText(l), pal::textDim);
			p.AddHit(x + 1, y, w - 2, rowH, kClanAct, ClanArg(kClProvince, l.province));
			y += rowH;
		}
	}
	if (!v.war.past.empty()) {
		divide();
		Heading(p, x, y, w, Tr("Past campaigns"));
		y += 50;
		for (size_t i = 0; i < v.war.past.size(); i++) {
			const WarPast &k = v.war.past[i];
			const int rowH = 54;
			const bool on = c.past == k.id, hot = !on && p.Hover(x + 1, y, w - 2, rowH, st.mouseX, st.mouseY);
			if (on || hot) p.Fill(x + 1, y, w - 2, rowH, on ? pal::selected : pal::raised);
			if (on) p.Fill(x + 1, y, 3, rowH, pal::red);
			if (k.winner.Shown()) DrawClanEmblem(p, x + 22, y + 7, 40, k.winner.emblem);
			Body(p, 17, true);
			RawText(p, x + 74, y + 5, w - 98, 24, WarMonth(k.startsAt, k.endsAt), pal::text);
			p.Font(3);
			RawText(p, x + 74, y + 28, w - 98, 20, k.winner.Shown() ? k.winner.name : Tr("Without a winner"), pal::caption);
			if (!on) p.AddHit(x + 1, y, w - 2, rowH, kClanAct, ClanArg(kClPast, static_cast<int>(i) + 1));
			y += rowH;
		}
	}
	return y + kNewsAir - top;
}

}

bool ClanWarRulesShown(const ClansScreen &c)
{
	return c.war && !c.page && !c.past && c.view && c.view->warLoaded && !c.view->war.id;
}

void PaintClanWar(Painter &p, const State &st, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	const ClansView &v = *c.view;
	const Shown s = Showing(c);
	// On a very wide screen the map keeps its shape, and what goes beside it takes two columns.
	const int wide = (h - 50) * 195 / 100, half = (w - wide - 2 * kGap) / 2;
	const bool two = half >= 300 && s.loaded && (!v.war.past.empty() || (!s.past && (!v.war.attacks.empty() || !v.war.log.empty())));
	const int sideW = two ? half : half >= 300 ? 2 * half + kGap : std::min(430, std::max(300, w * 430 / 1792)), mapW = half >= 300 ? wide : w - sideW - kGap;
	PaintGlassCard(p, x, y, mapW, h);
	const int sx = x + mapW + kGap, my = y + 50, mapH = h - 50;
	if (!s.loaded) {
		PaintGlassCard(p, sx, y, sideW, h);
		if (s.past ? v.campaignFailed : v.warFailed) Failed(p, st, x, y, mapW, h, "No connection to the league.");
		else {
			PaintSkeletonRows(p, x + 1, my, mapW - 2, 44, 3, {{x + 40, mapW / 2}});
			PaintSkeletonRows(p, sx + 1, my, sideW - 2, 52, 5, {{sx + 50, 38}, {sx + 96, 130}});
		}
		return;
	}
	// The month, its time left and what the clan has to move.
	int hx = x + 24;
	if (s.past) {
		const std::string back = Tr("The month under way");
		BackButton(p, st, x + 8, y + 3, back, ClanArg(kClPast, 0));
		hx = x + 8 + LabelWidth(p, back, 120, 40 + kBackArrowW) + 18;
	}
	const bool live = !s.past && v.war.id;
	const std::string month = s.startsAt ? WarMonth(s.startsAt, s.endsAt) : std::string();
	const ClanPurse &purse = v.mine.war;
	int right = x + mapW - 20;
	if (live && v.mine.clan.Present()) {
		const std::string n = std::to_string(purse.standards);
		Display(p, 28);
		p.raw = true;
		const int nw = p.TextWidth(n) + 4;
		p.Text(right - nw, y, nw, 50, n, purse.standards ? pal::text : pal::disabled, kRight);
		p.raw = false;
		DrawGameArt(p, right - nw - 34, y + 8, 34, "standard", purse.standards ? GameArtLook::Cut : GameArtLook::CutFaded);
		HoverTip(p, right - nw - 38, y + 4, nw + 40, 42, st.mouseX, st.mouseY, Tr("Standards"), Tr("What a clan moves with: one for each province it takes or attacks. Each errand of the week gives one."));
		right -= nw + 34 + 22;
	}
	Display(p, 30);
	const std::string title = month.empty() ? Tr("The war for the provinces") : month;
	p.TextCaps(hx, y, std::max(60, right - hx), 50, title, pal::text, kLeft, 1);
	const int64_t now = LeagueServerNowMs();
	if (live && s.endsAt > now) {
		const std::string left = TrFmt("%s left", {ClanTimeText(s.endsAt - now)});
		const int tw = p.CapsWidth(title, 1) + 20;
		p.Font(3);
		// The time left and the mods it is played with, in red when the player has others.
		const int lx = hx + tw, lw = p.TextWidth(left);
		if (hx + tw + 60 < right) RawText(p, lx, y + 2, right - lx, 50, left, pal::caption);
		const LeagueModsRule &mods = v.war.content.mods;
		const int mx = lx + lw + 18, mw = right - mx - 12;
		if (mods.set && mw > 160) {
			const LeagueModsCheck fit = LeagueModsFitNow(mods);
			const std::string text = LeagueModsRuleText(mods);
			RawText(p, mx, y + 2, mw, 50, text, fit.fit == LeagueModsFit::Ok ? pal::caption : pal::bad);
			if (fit.fit != LeagueModsFit::Ok) HoverTip(p, mx, y + 10, std::min(mw, p.TextWidth(text)), 32, st.mouseX, st.mouseY, std::string(), LeagueModsProblemText(mods, fit));
		}
	}
	// The whole map when the card is taller than it, with the air shared.
	const int fit = std::min(mapH, static_cast<int>(mapW / 1.68));
	PaintMap(p, st, s, x, my + (mapH - fit) / 2, mapW, fit);
	if (!s.past && !v.war.id) {
		const int bw = std::min(560, mapW - 40), bh = v.war.content.mods.set ? 172 : 150, bx = x + (mapW - bw) / 2, by = my + (mapH - bh) / 2;
		p.Fill(bx, by, bw, bh, pal::panel);
		p.Frame(bx, by, bw, bh, pal::lineStrong);
		DrawGameArtAt(p, bx + 66, by + bh / 2, 102, "campaign");
		const std::string when = v.war.nextAt > now ? mpui_tourney_impl::LongDayText(v.war.nextAt) : std::string();
		Caps(p, bx + 128, by + 34, bw - 148, 22, "The war for the provinces", pal::redText, kLeft, 1);
		BigName(p, bx + 128, by + 56, bw - 148, 46, when.empty() ? Tr("It starts soon") : TrFmt("It starts on %s", {when}), 38);
		p.Font(3);
		if (!when.empty()) RawText(p, bx + 128, by + 100, bw - 148, 22, TrFmt("in %s", {ClanTimeText(v.war.nextAt - now)}), pal::caption);
		if (v.war.content.mods.set) RawText(p, bx + 128, by + 122, bw - 148, 22, LeagueModsRuleText(v.war.content.mods), pal::textDim);
	}
	// Until the first campaign the rules fill the column, and under them, always in sight, the way to the whole of them.
	const bool before = ClanWarRulesShown(c);
	const int foot = before ? 46 + 2 * 20 : 0;
	const auto side = [&](int id, int at, int under, const std::function<int(int)> &paint) {
		PaintGlassCard(p, at, y, sideW, h);
		PaneSpec spec;
		spec.id = id;
		spec.x = at + 1;
		spec.y = y;
		spec.w = sideW - 2;
		spec.h = h - 1 - under;
		spec.contentH = MeasuredHeight(p, [&] { return paint(0); });
		spec.drag = &st.dropBar;
		spec.mx = st.mouseX;
		spec.my = st.mouseY;
		ScrollPane pane(p, spec, st.scrolls.Of(id));
		paint(pane.Top());
	};
	side(kPaneClanWar, sx, foot, [&](int top) {
		const int clans = PaintSideClans(p, st, s, sx, top, sideW, h - 1 - foot - kNewsAir);
		return two ? clans : clans + PaintSideNews(p, st, s, sx, top + clans, sideW, true);
	});
	if (before) {
		p.Fill(sx + 1, y + h - foot, sideW - 2, 1, pal::hairline);
		Quiet(p, st, sx + 24, y + h - foot + 20, sideW - 48, 46, "How it works", kClGuide);
	}
	const int nx = sx + sideW + kGap;
	if (two) side(kPaneClanWarNews, nx, 0, [&](int top) { return PaintSideNews(p, st, s, nx, top, sideW, false); });
}

void PaintAttackDialog(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	const ClansView &v = *c.view;
	const int province = static_cast<int>(c.ask.id);
	if (province < 0 || province >= kProvinces) return;
	const WarClan *rival = v.war.Clan(v.war.held[province].clan);
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 720, 562, "Attack", pal::redText);
	const int cx = d.x + d.w / 2, eh = 108, ew = ClanEmblemWidth(eh);
	int y = d.y + 66;
	DrawClanEmblem(p, d.BodyX() + 30, y, eh, v.mine.clan.row.emblem);
	if (rival) DrawClanEmblem(p, d.BodyX() + d.BodyW() - 30 - ew, y, eh, rival->emblem);
	BigName(p, cx - 170, y + 14, 340, 54, Tr(WarProvinces()[province].name), 48, kMiddle);
	Body(p, 17);
	RawText(p, cx - 170, y + 68, 340, 24, rival ? TrFmt("of %s", {rival->name}) : std::string(), pal::caption, kMiddle);
	y += eh + 18;
	const int left = (d.BodyW() - 24) * 54 / 100, half = d.BodyW() - 24 - left, rx = d.BodyX() + left + 24;
	Caps(p, d.BodyX(), y, left, 20, "Players", pal::caption, kLeft, 1);
	Caps(p, rx, y, half, 20, "Battles", pal::caption, kLeft, 1);
	std::vector<std::pair<std::string, int>> sizes = {{Tr("2 vs 2"), ClanArg(kClSize, 2)}, {Tr("3 vs 3"), ClanArg(kClSize, 3)}, {Tr("4 vs 4"), ClanArg(kClSize, 4)}};
	sizes.resize(static_cast<size_t>(std::max(2, std::min(4, v.mine.clan.row.members)) - 1));
	Choices(p, st, d.BodyX(), y + 26, left, sizes, c.ask.size - 2);
	Choices(p, st, rx, y + 26, half, {{TrFmt("best of %s", {"3"}), ClanArg(kClBest, 3)}, {TrFmt("best of %s", {"5"}), ClanArg(kClBest, 5)}}, c.ask.bestOf == 5 ? 1 : 0);
	y += 84;
	Caps(p, d.BodyX(), y, d.BodyW(), 20, "Three days, within the hours they defend at", pal::caption, kLeft, 1);
	y += 28;
	const int64_t now = LeagueServerNowMs();
	const std::vector<int64_t> days = rival ? rival->defence : std::vector<int64_t>();
	const auto stepper = [&](int sx, int sw, const std::string &text, int click, size_t i) {
		for (const int side : {-1, 1}) {
			const int bx = side < 0 ? sx : sx + sw - 42;
			const bool can = WarHourStep(days, c.ask.times, i, click == kClAttackDay, side, now, v.war.endsAt) != 0, hot = can && p.Hover(bx, y, 42, 42, st.mouseX, st.mouseY);
			p.Well(bx, y, 42, 42, hot);
			if (side < 0) PaintStrokes(p, bx + 11, y + 11, 20, {{12.5f, 4, 6.5f, 10}, {6.5f, 10, 12.5f, 16}}, 2, can ? pal::text : pal::disabled);
			else PaintStrokes(p, bx + 11, y + 11, 20, {{7.5f, 4, 13.5f, 10}, {13.5f, 10, 7.5f, 16}}, 2, can ? pal::text : pal::disabled);
			if (can) p.AddHit(bx, y, 42, 42, kClanAct, ClanArg(click, static_cast<int>(i) << 1 | (side > 0)));
		}
		p.Fill(sx + 42, y, sw - 84, 42, pal::well);
		Body(p, 18, true);
		RawText(p, sx + 42, y, sw - 84, 42, text, pal::text, kMiddle);
	};
	for (size_t i = 0; i < c.ask.times.size() && i < 3; i++) {
		const int hourW = 200;
		stepper(d.BodyX(), d.BodyW() - hourW - 14, mpui_tourney_impl::LongDayText(c.ask.times[i]), kClAttackDay, i);
		stepper(d.BodyX() + d.BodyW() - hourW, hourW, mpui_tourney_impl::HourText(c.ask.times[i]), kClAttackHour, i);
		y += 50;
	}
	p.Font(3);
	p.TextWrapped(d.BodyX(), y + 4, d.BodyW(), 44, "They pick one of the three; without an answer it is the first. A clan without its players there at the hour loses.", pal::caption);
	DialogButtons(p, d, {{"Attack", kClanAct, kClAttackDo, true, !v.busy}, {"Cancel", kClanAct, kClClose}}, st.mouseX, st.mouseY);
}

}
