// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/mpui_clans_kit.h"

#include <algorithm>
#include <cstdlib>

#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/leagueclient_clans.h"
#include "net/patrons.h"
#include "ui/emptystate.h"
#include "ui/fullscreen.h"
#include "ui/hovertip.h"
#include "ui/leaguemastery.h"
#include "ui/leagueui.h"
#include "ui/mpui_clans.h"
#include "ui/mpui_ranked_kit.h"

using namespace mpui_impl;

namespace mpui_impl {
namespace clans_kit {

uint64_t IdOf(const std::string &steamId) { return _strtoui64(steamId.c_str(), nullptr, 10); }

std::string Dash(int won, int lost) { return std::to_string(won) + "\xE2\x80\x93" + std::to_string(lost); }

std::string Thousands(int v)
{
	std::string s = std::to_string(v);
	for (int i = static_cast<int>(s.size()) - 3; i > (v < 0 ? 1 : 0); i -= 3) s.insert(static_cast<size_t>(i), "\xC2\xA0");
	return s;
}

void PaintRole(Painter &p, const State &st, int x, int y, int size, ClanRole role)
{
	DrawClanRole(p, x, y, size, role);
	if (role == ClanRole::Leader || role == ClanRole::Officer) HoverTip(p, x, y, size, size, st.mouseX, st.mouseY, std::string(), Tr(ClanRoleName(role)));
}

void Click(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg, bool enabled, bool strong)
{
	p.Button(x, y, w, h, label, kClanAct, arg, st.mouseX, st.mouseY, enabled, strong, 4);
}

void Quiet(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg, bool enabled)
{
	const bool hot = enabled && p.Hover(x, y, w, h, st.mouseX, st.mouseY);
	const bool down = enabled && p.pressAction == kClanAct && p.pressArg == arg;
	p.Well(x, y, w, h, hot || down);
	Caps(p, x + 6, y, w - 12, h, label, !enabled ? pal::disabled : hot || down ? pal::text : pal::textDim, kMiddle, 1);
	if (enabled) p.AddHit(x, y, w, h, kClanAct, arg);
}

void Link(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg)
{
	p.Font(4);
	const int tw = std::min(w, p.CapsWidth(label, 1) + 4), tx = x + (w - tw) / 2;
	const bool hot = p.Hover(tx - 8, y, tw + 16, h, st.mouseX, st.mouseY);
	Caps(p, tx, y, tw, h, label, hot ? pal::text : pal::caption, kMiddle, 1);
	p.AddHit(tx - 8, y, tw + 16, h, kClanAct, arg);
}

int LabelWidth(Painter &p, const std::string &label, int minW, int pad)
{
	p.Font(4);
	return std::max(minW, p.CapsWidth(label, 1) + pad);
}

void BigName(Painter &p, int x, int y, int w, int h, const std::string &name, int size, UINT fmt, COLORREF ink)
{
	p.raw = true;
	for (;; size -= 2) {
		Display(p, size);
		if (size <= 22 || p.CapsWidth(name, 1) <= w) break;
	}
	p.TextCaps(x, y, w, h, name, ink, fmt, 1);
	p.raw = false;
}

void Empty(Painter &p, int x, int y, int w, int h, const char *text)
{
	PaintEmptyState(p, x, y, w, h, Tr(text));
}

void Failed(Painter &p, const State &st, int x, int y, int w, int h, const char *text)
{
	PaintEmptyState(p, x, y, w, h, Tr(text), st.mouseX, st.mouseY, {"Try again", kClanAct, kClRetry});
}

void BackButton(Painter &p, const State &st, int x, int y, const std::string &label, int arg)
{
	const int w = LabelWidth(p, label, 120, 40 + kBackArrowW);
	const bool hot = p.Hover(x, y, w, kBarH, st.mouseX, st.mouseY);
	const COLORREF ink = hot ? pal::text : pal::textDim;
	p.Well(x, y, w, kBarH, hot);
	PaintBackArrow(p, x + 16, y + kBarH / 2, ink);
	Caps(p, x + 16 + kBackArrowW, y, w - 24 - kBackArrowW, kBarH, label, ink, kLeft, 1);
	p.AddHit(x, y, w, kBarH, kClanAct, arg);
}

static std::string PiecesLine(Painter &p, int w, const std::vector<std::string> &pieces, bool &whole)
{
	std::string line;
	whole = true;
	for (const std::string &piece : pieces) {
		if (piece.empty()) continue;
		const std::string longer = line.empty() ? piece : line + "  \xC2\xB7  " + piece;
		if (!line.empty() && p.TextWidth(longer) > w) {
			whole = false;
			break;
		}
		line = longer;
	}
	return line;
}

bool PaintPiecesLine(Painter &p, int x, int y, int w, int h, const std::vector<std::string> &pieces, COLORREF c)
{
	bool whole;
	p.raw = true;
	p.Text(x, y, w, h, PiecesLine(p, w, pieces, whole), c, kLeft);
	p.raw = false;
	return whole;
}

void PaintPiecesMiddle(Painter &p, int x, int y, int w, int h, const std::vector<std::string> &pieces, COLORREF c)
{
	bool whole;
	p.raw = true;
	p.Text(x, y, w, h, PiecesLine(p, w, pieces, whole), c, kMiddle);
	p.raw = false;
}

const char *SizeText(int size) { return size == 4 ? "4 vs 4" : size == 3 ? "3 vs 3" : "2 vs 2"; }

std::string Ago(int64_t at)
{
	return ClanTimeText(std::max<int64_t>(0, LeagueServerNowMs() - at));
}

Offer OfferOf(const ClansView &v, const ClanRow &row)
{
	Offer o;
	const ClanMine &m = v.mine;
	if (!v.mineLoaded || m.clan.Present()) return o;
	const auto about = [&](const std::vector<ClanInvite> &list) {
		return std::any_of(list.begin(), list.end(), [&](const ClanInvite &i) { return i.clan.id == row.id; });
	};
	if (about(m.asked)) return {Tr("Cancel the request"), ClanArg(kClUnask, row.id), false};
	if (row.members >= kClanMembers) return {Tr("Clan full"), -1, false};
	if (about(m.invites)) return {Tr("Accept"), ClanArg(kClAccept, row.id), true};
	if (row.join == ClanJoin::Invite) return {Tr("By invitation"), -1, false};
	return {Tr(row.join == ClanJoin::Open ? "Join" : "Ask to join"), ClanArg(kClJoin, row.id), row.join == ClanJoin::Open};
}

COLORREF PlaceInk(int place)
{
	return place == 1 ? RGB(0xe0, 0xb5, 0x4a) : place == 2 ? RGB(0xc9, 0xce, 0xd4) : place == 3 ? RGB(0xcf, 0x8a, 0x55) : pal::caption;
}

bool ChallengeOffered(const ClansView &v, const ClanRow &rival)
{
	return v.mineLoaded && v.mine.clan.Present() && v.mine.Runs() && rival.id && rival.id != v.mine.clan.row.id;
}

std::string ChallengeBar(const ClansView &v, const ClanRow &rival)
{
	const ClanMine &m = v.mine;
	if (m.clan.row.members < 2) return Tr("Your clan needs at least two players to fight another one.");
	// A clan known only by its emblem does not tell its players: the server says.
	if (rival.members == 1) return Tr("That clan has a single player, and a battle needs two a side.");
	const bool between = std::any_of(m.challenges.begin(), m.challenges.end(), [&](const ClanChallenge &c) { return c.rival.id == rival.id && !c.done && !c.War(); });
	return between ? Tr("The two clans already have a challenge.") : std::string();
}

int ChallengeSize(const ClansView &v, const ClanRow &rival)
{
	if (!ChallengeOffered(v, rival) || !ChallengeBar(v, rival).empty()) return 0;
	return std::min({4, v.mine.clan.row.members, rival.members ? rival.members : 4});
}

ClanMark OwnClan(const ClansView &v) { return v.mineLoaded || v.mine.clan.Present() ? v.mine.clan.row : PlayerClanOf(SteamOwnId()); }

bool OwnClanUnknown(const ClansView &v) { return LeagueLinked() && !v.mineLoaded && !v.mineFailed && !v.missing && !OwnClan(v).Shown(); }

int PaintClanLevel(Painter &p, const State &st, const ClanPage &page, int x, int y, int w)
{
	const ClanRow &r = page.row;
	if (r.level <= 0) return 0;
	const int span = page.levelTo - page.levelFrom, got = std::max(0, std::min(span, r.xp - page.levelFrom));
	Caps(p, x, y, w / 2, 20, TrFmt("Level %s", {std::to_string(r.level)}), pal::text, kLeft, 1);
	p.Font(3);
	RawText(p, x + w / 2, y, w - w / 2, 20, span > 0 ? Thousands(got) + " / " + Thousands(span) : std::string(), pal::caption, kRight);
	p.Fill(x, y + 25, w, 8, pal::shadow);
	p.Fill(x, y + 25, span > 0 ? static_cast<int>(static_cast<int64_t>(w) * got / span) : w, 8, RGB(0xd9, 0xb0, 0x4a));
	HoverTip(p, x, y, w, 36, st.mouseX, st.mouseY, Tr("Level of the clan"), Tr("The league and cup games of its members, its battles and the errands of the week make it grow."));
	return 48;
}

void PaintClanStats(Painter &p, const State &st, const ClanRow &r, int x, int y, int w)
{
	const auto stat = [&](int col, int row, const std::string &value, const char *label, const char *title, const char *tip) {
		const int sw = (w - 2) / 2, sx = x + 1 + col * sw, ty = y + row * kClanStatH;
		p.Fill(sx, ty, sw, 1, pal::hairline);
		if (col) p.Fill(sx, ty, 1, kClanStatH, pal::hairline);
		Display(p, 30);
		RawText(p, sx + 6, ty + 8, sw - 12, 32, value, pal::text, kMiddle);
		Caps(p, sx + 6, ty + 40, sw - 12, 18, label, pal::caption, kMiddle, 1);
		if (tip) HoverTip(p, sx, ty, sw, kClanStatH, st.mouseX, st.mouseY, Tr(title), Tr(tip));
	};
	stat(0, 0, r.place ? std::to_string(r.place) : "\xE2\x80\x93", "Place", nullptr, nullptr);
	stat(1, 0, r.points ? Thousands(r.points) : "\xE2\x80\x93", "Glory", "Glory of the clan", "The three members with the most Glory, added up. Between two clans with the same, the one with more wins goes first.");
	stat(0, 1, Dash(r.wins, r.losses), "Battles", "Battles", "Won and lost against other clans this season.");
	stat(1, 1, std::to_string(r.provinces), "Provinces", "Provinces", "What it holds in the war of this month.");
}

void Heading(Painter &p, int x, int y, int w, const std::string &text, const std::string &right)
{
	int rw = 0;
	if (!right.empty()) {
		p.Font(3);
		p.raw = true;
		rw = std::min(w / 2, p.TextWidth(right) + 4);
		p.Text(x + w - 24 - rw, y, rw, 50, right, pal::caption, kRight);
		p.raw = false;
	}
	Caps(p, x + 24, y, w - 48 - rw - (rw ? 12 : 0), 50, text, pal::redText);
	p.Fill(x + 1, y + 49, w - 2, 1, pal::lineStrong);
}

void PaintIcon(Painter &p, const State &st, int x, int y, int w, const std::vector<Stroke> &strokes, const std::string &label, ControlKey keys, int arg, bool enabled, bool on)
{
	const bool hot = enabled && p.Hover(x, y, w, 38, st.mouseX, st.mouseY);
	p.Well(x, y, w, 38, hot);
	if (on) p.Frame(x, y, w, 38, pal::red);
	if (!strokes.empty()) PaintStrokes(p, x + (w - 20) / 2, y + 9, 20, strokes, 1.8f, !enabled ? pal::disabled : hot || on ? pal::text : pal::textDim);
	if (enabled) p.AddHit(x, y, w, 38, kClanAct, arg);
	if (keys.vk) HoverTip(p, x, y, w, 38, st.mouseX, st.mouseY, Tr(label), keys);
	else HoverTip(p, x, y, w, 38, st.mouseX, st.mouseY, std::string(), Tr(label));
}

const std::vector<Stroke> &TurnBackStrokes(bool forward)
{
	static const std::vector<Stroke> back = {{2.5f, 7.5f, 13, 7.5f}, {13, 7.5f, 16.4f, 8.9f}, {16.4f, 8.9f, 17.8f, 12}, {17.8f, 12, 16.4f, 15.1f}, {16.4f, 15.1f, 13, 16.5f}, {13, 16.5f, 7, 16.5f}, {2.5f, 7.5f, 7, 3}, {2.5f, 7.5f, 7, 12}};
	static const std::vector<Stroke> on = [] {
		std::vector<Stroke> s = back;
		for (Stroke &k : s) k = {20 - k.x0, k.y0, 20 - k.x1, k.y1};
		return s;
	}();
	return forward ? on : back;
}

std::string ErrandAsked(const ClanErrand &e)
{
	return TrFmt(ClanErrandText(e.kind, e.target), {std::to_string(e.target), LeagueCivName(e.civ)});
}

const char *ErrandArt(const ClanErrand &e)
{
	const char *art = ClanErrandArt(e.kind);
	return *art ? art : CivPortrait(e.civ);
}

void Choices(Painter &p, const State &st, int x, int y, int w, const std::vector<std::pair<std::string, int>> &options, int on)
{
	const int n = static_cast<int>(options.size());
	for (int i = 0; i < n; i++) {
		const int bx = x + i * w / n, bw = (i + 1) * w / n - i * w / n - (i + 1 < n ? 1 : 0);
		const bool lit = i == on, hot = !lit && p.Hover(bx, y, bw, 40, st.mouseX, st.mouseY);
		p.WellSegment(bx, y, bw, 40, lit, hot);
		Caps(p, bx + 4, y, bw - 8, 40, options[i].first, lit || hot ? pal::text : pal::caption, kMiddle, 1);
		if (!lit) p.AddHit(bx, y, bw, 40, kClanAct, options[i].second);
	}
}

}
}
