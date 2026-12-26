// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/leagueteam.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/clanemblemart.h"
#include "ui/emptystate.h"
#include "ui/hovertip.h"
#include "ui/leagueui.h"
#include "ui/mpui_clans.h"
#include "ui/mpui_guide.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"

using namespace mpui_impl;

namespace mpui_impl {
namespace {

const int kGap = 20, kBarH = 44;
const UINT kLeft = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, kMiddle = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS,
		   kRight = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

uint64_t IdOf(const std::string &steamId) { return _strtoui64(steamId.c_str(), nullptr, 10); }

std::string Dash(int won, int lost) { return std::to_string(won) + "\xE2\x80\x93" + std::to_string(lost); }

// "8 410": thousands apart, as the numbers of a ladder read best.
std::string Thousands(int v)
{
	std::string s = std::to_string(v);
	for (int i = static_cast<int>(s.size()) - 3; i > (v < 0 ? 1 : 0); i -= 3) s.insert(static_cast<size_t>(i), "\xC2\xA0");
	return s;
}

// The mark of a member's role, which tells its name under the mouse.
void PaintRole(Painter &p, const State &st, int x, int y, int size, ClanRole role)
{
	DrawClanRole(p, x, y, size, role);
	if (role == ClanRole::Leader || role == ClanRole::Officer) HoverTip(p, x, y, size, size, st.mouseX, st.mouseY, std::string(), Tr(ClanRoleName(role)));
}

void Click(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg, bool enabled = true, bool strong = false)
{
	p.Button(x, y, w, h, label, kClanAct, arg, st.mouseX, st.mouseY, enabled, strong, 4);
}

void Quiet(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg, bool enabled = true)
{
	const bool hot = enabled && p.Hover(x, y, w, h, st.mouseX, st.mouseY);
	const bool down = enabled && p.pressAction == kClanAct && p.pressArg == arg;
	p.Well(x, y, w, h, hot || down);
	Caps(p, x + 6, y, w - 12, h, label, !enabled ? pal::disabled : hot || down ? pal::text : pal::textDim, kMiddle, 1);
	if (enabled) p.AddHit(x, y, w, h, kClanAct, arg);
}

// A link in capitals, centred.
void Link(Painter &p, const State &st, int x, int y, int w, int h, const std::string &label, int arg)
{
	p.Font(4);
	const int tw = std::min(w, p.CapsWidth(label, 1) + 4), tx = x + (w - tw) / 2;
	const bool hot = p.Hover(tx - 8, y, tw + 16, h, st.mouseX, st.mouseY);
	Caps(p, tx, y, tw, h, label, hot ? pal::text : pal::caption, kMiddle, 1);
	p.AddHit(tx - 8, y, tw + 16, h, kClanAct, arg);
}

int LabelWidth(Painter &p, const std::string &label, int minW, int pad = 32)
{
	p.Font(4);
	return std::max(minW, p.CapsWidth(label, 1) + pad);
}

// The clan's name in the big type, smaller when it does not fit.
void BigName(Painter &p, int x, int y, int w, int h, const std::string &name, int size, UINT fmt)
{
	p.raw = true;
	for (;; size -= 2) {
		Display(p, size);
		if (size <= 22 || p.CapsWidth(name, 1) <= w) break;
	}
	p.TextCaps(x, y, w, h, name, pal::text, fmt, 1);
	p.raw = false;
}

void Empty(Painter &p, int x, int y, int w, int h, const char *text)
{
	PaintEmptyState(p, x, y, w, h, Tr(text));
}

// Nothing read and nothing being read: why, and a button to ask again.
void Failed(Painter &p, const State &st, int x, int y, int w, int h, const char *text)
{
	PaintEmptyState(p, x, y, w, h, Tr(text), st.mouseX, st.mouseY, {"Try again", kClanAct, kClRetry});
}

// What the player can do about a clan that is not theirs, in the button's words; `arg` is -1 when there is nothing to press.
struct Offer {
	std::string label, why;
	int arg = -1;
	bool strong = false;
};

Offer OfferOf(const ClansView &v, const ClanRow &row)
{
	Offer o;
	const ClanMine &m = v.mine;
	if (!v.mineLoaded || m.clan.Present()) return o;
	const auto about = [&](const std::vector<ClanInvite> &list) {
		return std::any_of(list.begin(), list.end(), [&](const ClanInvite &i) { return i.clan.id == row.id; });
	};
	if (about(m.asked)) return {Tr("Cancel the request"), std::string(), ClanArg(kClUnask, row.id), false};
	const int64_t left = m.waitUntil - LeagueServerNowMs();
	const std::string wait = left > 0 ? TrFmt("You can join another clan in %s.", {ClanTimeText(left)}) : std::string();
	if (row.members >= kClanMembers) return {Tr("Clan full"), wait, -1, false};
	if (about(m.invites)) return {Tr("Accept"), wait, wait.empty() ? ClanArg(kClAccept, row.id) : -1, true};
	if (row.join == ClanJoin::Invite) return {Tr("By invitation"), std::string(), -1, false};
	return {Tr(row.join == ClanJoin::Open ? "Join" : "Ask to join"), wait, wait.empty() ? ClanArg(kClJoin, row.id) : -1, row.join == ClanJoin::Open};
}

// The player's clan: before the server has told of it, what is known from beside their name.
ClanMark OwnClan(const ClansView &v) { return v.mineLoaded || v.mine.clan.Present() ? v.mine.clan.row : PlayerClanOf(SteamOwnId()); }

// Nothing is known yet: neither a clan nor the lack of one is shown, which the answer would change a moment later.
bool OwnClanUnknown(const ClansView &v) { return LeagueLinked() && !v.mineLoaded && !v.mineFailed && !v.missing && !OwnClan(v).Shown(); }

// The two halves of the tab, and what is on the right of the bar.
void Halves(Painter &p, const State &st, int x, int y)
{
	const ClansScreen &c = st.clans;
	int bx = x;
	for (const bool ladder : {true, false}) {
		const std::string label = Tr(ladder ? "Ladder" : "My clan");
		const int w = LabelWidth(p, label, 150, 48);
		const bool on = !c.page && ladder == c.ladder, hot = !on && p.Hover(bx, y, w, kBarH, st.mouseX, st.mouseY);
		p.WellSegment(bx, y, w, kBarH, on, hot);
		Caps(p, bx, y, w, kBarH, label, on || hot ? pal::text : pal::caption, kMiddle);
		// What the dot of the tab itself is about.
		if (!ladder && ClanWaiting().Total() > 0) p.Ellipse(bx + w - 16, y + 9, 8, 8, pal::red);
		if (!on) p.AddHit(bx, y, w, kBarH, kClanAct, ladder ? kClLadder : kClMine);
		bx += w + 1;
	}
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

void PaintLadder(Painter &p, const State &st, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const int mx = st.mouseX, my = st.mouseY;
	PaintGlassCard(p, x, y, w, h);
	const bool offers = v.mineLoaded && !v.mine.clan.Present();
	int buttonW = 0;
	if (offers) {
		for (const char *label : {"Join", "Ask to join", "By invitation", "Cancel the request", "Accept", "Clan full"}) buttonW = std::max(buttonW, LabelWidth(p, Tr(label), 120, 28));
	}
	const bool wide = w >= 900;
	const int placeW = 56, membersW = wide ? 110 : 92, recordW = wide ? 110 : 84, pointsW = wide ? 110 : 90, right = x + w - 22 - (buttonW ? buttonW + 20 : 0);
	const int pointsX = right - pointsW, recordX = pointsX - 16 - recordW, membersX = recordX - 16 - membersW, nameX = x + 20 + placeW, nameW = membersX - 16 - nameX;
	Caps(p, x + 20, y, placeW, 44, "#", pal::caption);
	Caps(p, nameX, y, nameW, 44, "Clan", pal::caption);
	Caps(p, membersX, y, membersW, 44, "Players", pal::caption, kRight, 1);
	Caps(p, recordX, y, recordW, 44, "W\xE2\x80\x93L", pal::caption, kRight, 1);
	Caps(p, pointsX, y, pointsW, 44, "Glory", pal::redText, kRight, 1);
	p.Fill(x + 1, y + 43, w - 2, 1, pal::lineStrong);
	const int top = y + 44, listH = h - 45, rowH = 64;
	const std::vector<ClanRow> &rows = v.board.rows;
	if (rows.empty()) {
		if (v.missing) Empty(p, x, top, w, listH, "The league server does not have clans yet.");
		else if (v.boardFailed && !v.boardLoading) Failed(p, st, x, top, w, listH, "No connection to the league.");
		else if (!v.boardLoaded) PaintSkeletonRows(p, x + 1, top, w - 2, rowH, std::min(8, listH / rowH), {{x + 20, 32}, {nameX, 240}, {pointsX, pointsW}, {membersX, membersW}});
		else Empty(p, x, top, w, listH, v.query.empty() ? "There are no clans yet" : "No clan has that name.");
		return;
	}
	const bool more = static_cast<int>(rows.size()) < v.board.total;
	PaneSpec spec;
	spec.id = kPaneClanBoard;
	spec.x = x + 1;
	spec.y = top;
	spec.w = w - 2;
	spec.h = listH;
	spec.contentH = static_cast<int>(rows.size()) * rowH + (more ? 60 : 0);
	spec.drag = &st.dropBar;
	spec.mx = mx;
	spec.my = my;
	ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanBoard));
	int ry = pane.Top();
	for (const ClanRow &r : rows) {
		if (pane.Shows(ry, rowH)) {
			const bool mine = v.mine.clan.Present() && r.id == v.mine.clan.row.id, hot = p.Hover(x + 1, ry, w - 2, rowH, mx, my);
			if (mine || hot) p.Fill(x + 1, ry, w - 2, rowH - 1, mine ? pal::selected : pal::raised);
			if (mine) p.Fill(x + 1, ry, 3, rowH - 1, pal::red);
			p.AddHit(x + 1, ry, w - 2, rowH - 1, kClanAct, mine ? kClMine : ClanArg(kClOpen, r.id));
			Display(p, 30);
			RawText(p, x + 20, ry, placeW, rowH, r.place ? std::to_string(r.place) : "\xE2\x80\x93", r.place && r.place <= 3 ? pal::text : pal::caption);
			const int eh = 50, ew = ClanEmblemWidth(eh);
			DrawClanEmblem(p, nameX, ry + (rowH - eh) / 2, eh, r.emblem);
			const int tx = nameX + ew + 14, tw = nameW - ew - 14;
			Body(p, 19, true);
			p.raw = true;
			const int nw = std::min(tw, p.TextWidth(r.name) + 2);
			p.Text(tx, wide ? ry : ry + 9, nw, wide ? rowH : 26, r.name, mine || hot ? pal::text : pal::body, kLeft);
			Body(p, wide ? 16 : 15, true);
			if (!wide) p.Text(tx, ry + 34, tw, 22, "[" + r.tag + "]", pal::caption, kLeft);
			else if (tw - nw > 60) p.Text(tx + nw + 10, ry + 1, tw - nw - 10, rowH, "[" + r.tag + "]", pal::caption, kLeft);
			p.raw = false;
			p.Font(0);
			RawText(p, membersX, ry, membersW, rowH, std::to_string(r.members) + " / " + std::to_string(kClanMembers), pal::textDim, kRight);
			RawText(p, recordX, ry, recordW, rowH, Dash(r.wins, r.losses), pal::textDim, kRight);
			Body(p, 19, true);
			RawText(p, pointsX, ry, pointsW, rowH, r.points ? Thousands(r.points) : "\xE2\x80\x93", r.points ? pal::text : pal::caption, kRight);
			if (buttonW) {
				const Offer o = OfferOf(v, r);
				Click(p, st, right + 20, ry + (rowH - 38) / 2, buttonW, 38, o.label, o.arg, o.arg >= 0 && !v.busy, o.arg == ClanArg(kClAccept, r.id));
				if (!o.why.empty()) HoverTip(p, right + 20, ry + (rowH - 38) / 2, buttonW, 38, mx, my, o.label, o.why);
			}
			p.Fill(x + 1, ry + rowH - 1, w - 2, 1, pal::hairline);
		}
		ry += rowH;
	}
	if (more) {
		const int bw = LabelWidth(p, Tr("Show more"), 180);
		if (v.boardLoading) p.Spinner(x + w / 2, ry + 30, 10, 4, GetTickCount());
		else Click(p, st, x + (w - bw) / 2, ry + 10, bw, 40, "Show more", kClMore);
	}
}

// Beside the ladder: the player's clan, or how to have one.
int PaintOwnCard(Painter &p, const State &st, int x, int y, int w)
{
	const ClansView &v = *st.clans.view;
	const ClanMark own = OwnClan(v);
	const int top = y, ix = x + 24, iw = w - 48;
	if (OwnClanUnknown(v)) return 366;
	if (own.Shown()) {
		y += 26;
		const int eh = 170;
		DrawClanGlow(p, x + w / 2, y + eh / 2, 130);
		DrawClanEmblem(p, x + (w - ClanEmblemWidth(eh)) / 2, y, eh, own.emblem);
		y += eh + 16;
		BigName(p, ix, y, iw, 44, own.name, 40, kMiddle);
		y += 46;
		p.Font(1);
		RawText(p, ix, y, iw, 24, "[" + own.tag + "]", pal::caption, kMiddle);
		y += 40;
		const int bw = iw;
		Click(p, st, ix, y, bw, 44, "My clan", kClMine);
		return y + 44 + 24 - top;
	}
	const std::vector<ClanInvite> &invites = v.mine.invites;
	if (!invites.empty()) {
		Caps(p, ix, y + 18, iw, 22, "Invitations", pal::redText);
		y += 50;
		const int half = (iw - 10) / 2;
		for (const ClanInvite &i : invites) {
			p.Fill(x + 1, y, w - 2, 1, pal::hairline);
			const int eh = 58, ew = ClanEmblemWidth(eh), tx = ix + ew + 14;
			DrawClanEmblem(p, ix, y + 14, eh, i.clan.emblem);
			Body(p, 19, true);
			RawText(p, tx, y + 16, iw - ew - 14, 26, i.clan.name, pal::text);
			p.Font(3);
			RawText(p, tx, y + 44, iw - ew - 14, 22, "[" + i.clan.tag + "]  \xC2\xB7  " + (i.members == 1 ? Tr("1 player") : TrFmt("%s players", {std::to_string(i.members)})), pal::caption);
			p.AddHit(ix, y + 12, iw, 62, kClanAct, ClanArg(kClOpen, i.clan.id));
			const int64_t left = v.mine.waitUntil - LeagueServerNowMs();
			Click(p, st, ix, y + 84, half, 40, "Accept", ClanArg(kClAccept, i.clan.id), !v.busy && left <= 0, true);
			if (left > 0) HoverTip(p, ix, y + 84, half, 40, st.mouseX, st.mouseY, Tr("Accept"), TrFmt("You can join another clan in %s.", {ClanTimeText(left)}));
			Quiet(p, st, ix + iw - half, y + 84, half, 40, "Decline", ClanArg(kClDecline, i.clan.id), !v.busy);
			y += 140;
		}
		p.Fill(x + 1, y, w - 2, 1, pal::lineStrong);
	}
	// Three emblems by lot, others each time the screen opens, for what can be made of one.
	y += 30;
	static const uint32_t seed = GetTickCount();
	const int mid = 150, side = 112, cx = x + w / 2, midW = ClanEmblemWidth(mid), sideW = ClanEmblemWidth(side);
	DrawClanGlow(p, cx, y + mid / 2, 140);
	DrawClanEmblem(p, cx - midW / 2 - sideW + 22, y + 24, side, ClanEmblemCode(RandomClanEmblem(seed + 1)));
	DrawClanEmblem(p, cx + midW / 2 - 22, y + 24, side, ClanEmblemCode(RandomClanEmblem(seed + 2)));
	DrawClanEmblem(p, cx - midW / 2, y, mid, ClanEmblemCode(RandomClanEmblem(seed)));
	y += mid + 18;
	BigName(p, ix, y, iw, 44, Tr("Your own clan"), 38, kMiddle);
	y += 60;
	const int64_t left = v.mine.waitUntil - LeagueServerNowMs();
	Click(p, st, ix, y, iw, 48, "Found a clan", kClFound, v.mineLoaded && left <= 0 && !v.busy, true);
	if (left > 0) HoverTip(p, ix, y, iw, 48, st.mouseX, st.mouseY, Tr("Found a clan"), TrFmt("You can found another clan in %s.", {ClanTimeText(left)}));
	return y + 48 + 24 - top;
}

void PaintSide(Painter &p, const State &st, int x, int y, int w, int h)
{
	const LeagueLinkActions actions = {kLeagueLink, kLeagueOpen, kLeagueCancel, kLeagueUnlink};
	const int mx = st.mouseX, my = st.mouseY;
	const bool linked = LeagueLinked();
	const auto paint = [&](int at) { return linked ? PaintOwnCard(p, st, x, at, w) : PaintLeagueAccount(p, x + 24, at + 20, w - 48, actions, mx, my) + 40; };
	const int need = MeasuredHeight(p, [&] { return paint(0); });
	const int cardH = std::min(h, need);
	PaintGlassCard(p, x, y, w, cardH);
	PaneSpec spec;
	spec.id = kPaneClanSide;
	spec.x = x + 1;
	spec.y = y + 1;
	spec.w = w - 2;
	spec.h = cardH - 2;
	spec.contentH = need > cardH ? need : cardH - 2;
	spec.drag = &st.dropBar;
	spec.mx = mx;
	spec.my = my;
	ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanSide));
	paint(pane.Top() - 1);
}

const int kClanStatH = 66;

// Its place, its Glory and its battles, in two rows of two from `sy`.
void PaintClanStats(Painter &p, const State &st, const ClanRow &r, int x, int sy, int w)
{
	const auto stat = [&](int col, int row, const std::string &value, const char *label, const char *title, const char *tip) {
		const int sw = (w - 2) / 2, sx = x + 1 + col * sw, ty = sy + row * kClanStatH;
		p.Fill(sx, ty, sw, 1, pal::hairline);
		if (col) p.Fill(sx, ty, 1, kClanStatH, pal::hairline);
		Display(p, 30);
		RawText(p, sx + 6, ty + 8, sw - 12, 32, value, pal::text, kMiddle);
		Caps(p, sx + 6, ty + 40, sw - 12, 18, label, pal::caption, kMiddle, 1);
		if (tip) HoverTip(p, sx, ty, sw, kClanStatH, st.mouseX, st.mouseY, Tr(title), Tr(tip));
	};
	stat(0, 0, r.place ? std::to_string(r.place) : "\xE2\x80\x93", "Place", nullptr, nullptr);
	stat(1, 0, r.points ? Thousands(r.points) : "\xE2\x80\x93", "Glory", "Glory of the clan", "The three members with the most Glory, added up. Between two clans with the same, the one with more wins goes first.");
	stat(0, 1, std::to_string(r.wins), "Wins", nullptr, nullptr);
	stat(1, 1, std::to_string(r.losses), "Defeats", nullptr, nullptr);
}

// The clan itself, on the left of its page.
void PaintClanCard(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const ClanRow &r = page.row;
	const bool mine = v.mine.clan.Present() && r.id == v.mine.clan.row.id, linked = LeagueLinked();
	const ClanRole role = v.mine.role;
	PaintGlassCard(p, x, y, w, h);
	const int ix = x + 24, iw = w - 48;
	// The buttons, from the bottom.
	struct Do {
		std::string label;
		int arg;
		bool strong, enabled;
	};
	std::vector<Do> buttons;
	std::string why;
	if (mine) {
		if (v.mine.Runs()) buttons.push_back({"Invite", kClInviteOpen, true, r.members < kClanMembers});
		if (role == ClanRole::Leader) buttons.push_back({"Edit the clan", kClEdit, false, true});
	}
	else if (v.mineLoaded && v.mine.clan.Present()) {
		if (v.mine.Runs()) buttons.push_back({"Challenge", ClanArg(kClChallenge, r.id), true, true});
	}
	else if (v.mineLoaded) {
		const Offer o = OfferOf(v, r);
		why = o.why;
		if (!o.label.empty()) buttons.push_back({o.label, o.arg, o.strong, o.arg >= 0});
	}
	const bool link = linked && (mine || v.mineLoaded);
	const int linkH = link ? 44 : 20, buttonsH = static_cast<int>(buttons.size()) * 54;
	const int statH = kClanStatH, below = 2 * statH + buttonsH + linkH + 12;
	int eh = std::max(96, std::min(250, h - below - 34 - 100));
	const int free = std::max(0, h - below - 100 - eh - 34);
	int cy = y + 28 + std::min(40, free / 3);
	DrawClanGlow(p, x + w / 2, cy + eh / 2, std::min(w / 2 - 4, eh * 3 / 4));
	DrawClanEmblem(p, x + (w - ClanEmblemWidth(eh)) / 2, cy, eh, r.emblem);
	cy += eh + 14;
	BigName(p, ix, cy, iw, 50, r.name, 46, kMiddle);
	cy += 50;
	p.Font(1);
	RawText(p, ix, cy, iw, 24, "[" + r.tag + "]", pal::caption, kMiddle);

	int sy = y + h - below;
	PaintClanStats(p, st, r, x, sy, w);
	sy += 2 * statH;
	p.Fill(x + 1, sy, w - 2, 1, pal::hairline);
	sy += 14;
	for (const Do &b : buttons) {
		Click(p, st, ix, sy, iw, 44, b.label, b.arg, b.enabled && !v.busy, b.strong);
		if (!why.empty()) HoverTip(p, ix, sy, iw, 44, st.mouseX, st.mouseY, b.label, why);
		sy += 54;
	}
	if (!link) return;
	const int half = iw / 2, ly = y + h - 42;
	if (!mine) Link(p, st, ix, ly, iw, 30, Tr("Report this clan"), ClanArg(kClReport, r.id));
	else if (role != ClanRole::Leader) Link(p, st, ix, ly, iw, 30, Tr("Leave the clan"), kClLeave);
	else if (r.members < 2) Link(p, st, ix, ly, iw, 30, Tr("Disband the clan"), kClDisband);
	else {
		Link(p, st, ix, ly, half, 30, Tr("Leave"), kClLeave);
		Link(p, st, ix + half, ly, half, 30, Tr("Disband"), kClDisband);
	}
}

void PaintMembers(Painter &p, const State &st, const ClanPage &page, bool mine, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const int mx = st.mouseX, my = st.mouseY;
	PaintGlassCard(p, x, y, w, h);
	const int count = static_cast<int>(page.members.size());
	Caps(p, x + 24, y, 300, 50, "Members", pal::redText);
	p.Font(3);
	RawText(p, x + w - 224, y, 200, 50, std::to_string(page.row.members) + " / " + std::to_string(kClanMembers), pal::caption, kRight);
	p.Fill(x + 1, y + 49, w - 2, 1, pal::lineStrong);
	const int top = y + 50, listH = h - 51, rowH = 56;
	if (!count) {
		if (v.pageGone) Empty(p, x, top, w, listH, "This clan is no more.");
		else if ((v.pageFailed && !v.pageLoading) || (!v.pageId && v.mineFailed)) Failed(p, st, x, top, w, listH, "No connection to the league.");
		else PaintSkeletonRows(p, x + 1, top, w - 2, rowH, std::min(8, listH / rowH), {{x + 24, 52}, {x + 76, 200}, {x + w - 110, 86}});
		return;
	}
	std::vector<uint64_t> ids;
	for (const ClanMember &m : page.members) ids.push_back(IdOf(m.steamId));
	PatronsWatch(ids);
	PaneSpec spec;
	spec.id = kPaneClanMembers;
	spec.x = x + 1;
	spec.y = top;
	spec.w = w - 2;
	spec.h = listH;
	spec.contentH = count * rowH;
	spec.drag = &st.dropBar;
	spec.mx = mx;
	spec.my = my;
	ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanMembers));
	const bool runs = mine && v.mine.Runs();
	const int menuW = runs ? 48 : 0, gloryW = 84, markW = 34;
	const std::string own = std::to_string(SteamOwnId());
	for (int i = 0; i < count; i++) {
		const int ry = pane.Top() + i * rowH;
		if (!pane.Shows(ry, rowH)) continue;
		const ClanMember &m = page.members[i];
		const bool you = m.steamId == own, hot = p.Hover(x + 1, ry, w - 2, rowH, mx, my);
		if (you || hot) p.Fill(x + 1, ry, w - 2, rowH - 1, you ? pal::selected : pal::raised);
		if (you) p.Fill(x + 1, ry, 3, rowH - 1, pal::red);
		p.AddHit(x + 1, ry, w - 2, rowH - 1, kClanAct, ClanArg(kClPlayer, i));
		const std::string name = m.name.empty() ? Tr("Player") : m.name;
		PaintPlayerAvatar(p, x + 24, ry + 9, 37, IdOf(m.steamId), name);
		const int right = x + w - 24 - menuW, tx = x + 24 + 37 + 16, tw = right - gloryW - markW - 12 - tx;
		Body(p, 18, m.counts);
		const int roleW = m.role == ClanRole::Member ? 0 : 40;
		PaintPlayerName(p, st, tx, ry, tw - roleW, rowH - 1, IdOf(m.steamId), name, false);
		PaintRole(p, st, tx + tw - 32, ry + (rowH - 32) / 2, 32, m.role);
		// Those whose Glory makes the clan's: its emblem before it.
		if (m.counts) {
			const int lx = right - gloryW - markW + 6;
			DrawClanEmblem(p, lx, ry + (rowH - 28) / 2, 28, page.row.emblem);
			HoverTip(p, lx, ry, markW + gloryW, rowH, mx, my, Tr("Counts for the clan"), Tr("One of the three members with the most Glory."));
		}
		Body(p, 18, m.counts);
		RawText(p, right - gloryW, ry, gloryW, rowH - 1, m.glory >= 0 ? Thousands(m.glory) : "\xE2\x80\x93", m.counts ? pal::text : pal::caption, kRight);
		if (!m.active && m.glory >= 0) HoverTip(p, right - gloryW, ry, gloryW, rowH, mx, my, std::string(), Tr("Has not played for a month."));
		const bool manage = runs && !you && (ClanCanRemove(v.mine.role, m.role) || v.mine.role == ClanRole::Leader);
		if (manage) {
			const int bx = right + 14, by = ry + (rowH - 34) / 2;
			const bool over = p.Hover(bx, by, 34, 34, mx, my);
			p.Well(bx, by, 34, 34, over);
			for (int d = 0; d < 3; d++) p.Ellipse(bx + 8 + d * 7, by + 15, 4, 4, over ? pal::text : pal::textDim);
			p.AddHit(bx, by, 34, 34, kClanAct, ClanArg(kClMember, i));
		}
		p.Fill(x + 1, ry + rowH - 1, w - 2, 1, pal::hairline);
	}
}

// The pieces of a line, with a dot between them: the last ones go when they do not fit, and then it is false.
bool PaintPiecesLine(Painter &p, int x, int y, int w, int h, const std::vector<std::string> &pieces, COLORREF c)
{
	std::string line;
	bool whole = true;
	p.raw = true;
	for (const std::string &piece : pieces) {
		if (piece.empty()) continue;
		const std::string longer = line.empty() ? piece : line + "  \xC2\xB7  " + piece;
		if (!line.empty() && p.TextWidth(longer) > w) {
			whole = false;
			break;
		}
		line = longer;
	}
	p.Text(x, y, w, h, line, c, kLeft);
	p.raw = false;
	return whole;
}

const char *SizeText(int size) { return size == 4 ? "4 vs 4" : size == 3 ? "3 vs 3" : "2 vs 2"; }

// "2 h", "3 days": how long ago, short.
std::string Ago(int64_t at)
{
	return ClanTimeText(std::max<int64_t>(0, LeagueServerNowMs() - at));
}

// On the right of a clan's page: who asks to join, the challenges and the last battles.
int PaintNewsList(Painter &p, const State &st, const ClanPage &page, bool mine, int x, int y, int w)
{
	const ClansView &v = *st.clans.view;
	const int top = y, ix = x + 24, iw = w - 48;
	const bool runs = mine && v.mine.Runs();
	const auto title = [&](const char *text) {
		Caps(p, ix, y, iw, 50, text, pal::redText);
		p.Fill(x + 1, y + 49, w - 2, 1, pal::lineStrong);
		y += 50;
	};
	if (runs && !v.mine.requests.empty()) {
		title("They ask to join");
		std::vector<uint64_t> ids;
		for (size_t i = 0; i < v.mine.requests.size(); i++) {
			const ClanAsker &a = v.mine.requests[i];
			const std::string name = a.name.empty() ? Tr("Player") : a.name;
			ids.push_back(IdOf(a.steamId));
			PaintPlayerAvatar(p, ix, y + 11, 38, IdOf(a.steamId), name);
			const int bw = 40;
			Body(p, 18);
			PaintPlayerName(p, st, ix + 52, y, iw - 52 - 2 * bw - 18, 60, IdOf(a.steamId), name);
			for (const bool yes : {true, false}) {
				const int bx = ix + iw - (yes ? 2 * bw + 6 : bw), by = y + 10;
				const int arg = ClanArg(yes ? kClAskYes : kClAskNo, static_cast<int>(i));
				const bool hot = !v.busy && p.Hover(bx, by, bw, bw, st.mouseX, st.mouseY);
				p.Fill(bx, by, bw, bw, yes ? (hot ? pal::redPressed : pal::red) : hot ? pal::buttonHover : pal::button);
				if (yes) PaintStrokes(p, bx, by, bw, {{12, 21, 18, 27}, {18, 27, 29, 14}}, 3, pal::onRed);
				else PaintStrokes(p, bx, by, bw, {{14, 14, 26, 26}, {26, 14, 14, 26}}, 2.4f, hot ? pal::text : pal::textDim);
				if (!v.busy) p.AddHit(bx, by, bw, bw, kClanAct, arg);
				HoverTip(p, bx, by, bw, bw, st.mouseX, st.mouseY, std::string(), Tr(yes ? "Accept" : "Decline"));
			}
			y += 60;
			p.Fill(x + 1, y - 1, w - 2, 1, pal::hairline);
		}
		PatronsWatch(ids);
	}
	bool any = false;
	if (mine) {
		for (size_t i = 0; i < v.mine.challenges.size(); i++) {
			const ClanChallenge &c = v.mine.challenges[i];
			if (!any) title("Challenges");
			any = true;
			const int eh = 48, ew = ClanEmblemWidth(eh), tx = ix + ew + 14, tw = iw - ew - 14;
			DrawClanEmblem(p, ix, y + 12, eh, c.rival.emblem);
			Body(p, 18, true);
			const int scoreW = c.on || c.done ? 56 : 0;
			RawText(p, tx, y + 12, tw - scoreW, 26, c.rival.name, pal::text);
			if (scoreW) {
				Display(p, 32);
				RawText(p, ix + iw - scoreW, y + 12, scoreW, 48, Dash(c.wins, c.losses), c.wins > c.losses ? pal::ok : c.wins < c.losses ? pal::redText : pal::text, kRight);
			}
			p.Font(3);
			const int64_t left = c.endsAt - LeagueServerNowMs();
			std::vector<std::string> under = {Tr(SizeText(c.size)), TrFmt("best of %s", {std::to_string(c.bestOf)}), left > 0 ? ClanTimeText(left) : std::string()};
			if (c.done) under = {Tr(c.wins > c.losses ? "Victory" : c.wins < c.losses ? "Defeat" : "Draw")};
			if (!PaintPiecesLine(p, tx, y + 38, tw - scoreW, 20, under, pal::caption) && !c.done && left > 0) {
				HoverTip(p, ix, y + 6, iw, 58, st.mouseX, st.mouseY, c.rival.name, ClanTimeText(left));
			}
			p.AddHit(ix, y + 6, iw, 58, kClanAct, ClanArg(kClOpen, c.rival.id));
			y += 72;
			if (!c.on && !c.done) {
				const int half = (iw - 10) / 2, arg = static_cast<int>(i);
				if (!runs) {
					RawText(p, tx, y - 14, tw, 20, Tr(c.sent ? "Waiting for their answer" : "Waiting for your leader's answer"), pal::caption);
					y += 14;
				}
				else if (c.sent) {
					Quiet(p, st, ix, y, iw, 38, "Take it back", ClanArg(kClBattleNo, arg), !v.busy);
					y += 52;
				}
				else {
					Click(p, st, ix, y, half, 38, "Accept", ClanArg(kClBattleYes, arg), !v.busy, true);
					Quiet(p, st, ix + iw - half, y, half, 38, "Decline", ClanArg(kClBattleNo, arg), !v.busy);
					y += 52;
				}
			}
			p.Fill(x + 1, y - 1, w - 2, 1, pal::hairline);
		}
	}
	title("Last battles");
	if (page.battles.empty()) {
		if (!page.members.empty()) {
			p.Font(3);
			p.raw = true;
			const std::string text = Tr("Two or more of a clan together against another clan: that game is a battle.");
			const int th = p.Measure(iw, text);
			p.TextWrapped(ix, y + 14, iw, th + 4, text, pal::caption);
			p.raw = false;
			y += th + 28;
		}
	}
	for (const ClanBattle &b : page.battles) {
		const int eh = 42, ew = ClanEmblemWidth(eh), tx = ix + ew + 14, wonW = 84, tw = iw - ew - 14 - wonW - 8;
		if (p.Hover(x + 1, y, w - 2, 63, st.mouseX, st.mouseY)) p.Fill(x + 1, y, w - 2, 63, pal::raised);
		p.Fill(x + 1, y, 3, 63, b.won ? pal::ok : pal::redText);
		DrawClanEmblem(p, ix, y + 11, eh, b.rival.emblem);
		Body(p, 18, true);
		RawText(p, tx, y + 8, tw, 26, b.rival.name.empty() ? Tr("Clan") : b.rival.name, pal::text);
		p.Font(3);
		PaintPiecesLine(p, tx, y + 34, tw, 20, {Tr(SizeText(b.size)), b.map.empty() ? std::string() : LeagueMapText(b.map)}, pal::caption);
		Caps(p, ix + iw - wonW, y + 8, wonW, 26, b.won ? "Victory" : "Defeat", b.won ? pal::ok : pal::redText, kRight, 1);
		p.Font(3);
		RawText(p, ix + iw - wonW, y + 34, wonW, 20, Ago(b.at), pal::caption, kRight);
		if (!b.counted) HoverTip(p, x + 1, y, w - 2, 63, st.mouseX, st.mouseY, Tr("Not counted"), Tr("Only the first three battles a day against the same clan count."));
		if (b.rival.id) p.AddHit(x + 1, y, w - 2, 63, kClanAct, ClanArg(kClOpen, b.rival.id));
		y += 64;
		p.Fill(x + 1, y - 1, w - 2, 1, pal::hairline);
	}
	if (!page.seasons.empty()) {
		title("Seasons");
		for (const ClanSeason &s : page.seasons) {
			Body(p, 18);
			RawText(p, ix, y, iw / 2, 46, TrFmt("Season %s", {LeagueRoman(s.season)}), pal::body);
			RawText(p, ix + iw / 2, y, iw / 2 - 100, 46, s.place ? "#" + std::to_string(s.place) : std::string(), s.place && s.place <= 3 ? pal::warn : pal::text, kRight);
			RawText(p, ix + iw - 90, y, 90, 46, Thousands(s.points), pal::caption, kRight);
			y += 46;
			p.Fill(x + 1, y - 1, w - 2, 1, pal::hairline);
		}
	}
	return y - top;
}

void PaintNews(Painter &p, const State &st, const ClanPage &page, bool mine, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	PaneSpec spec;
	spec.id = kPaneClanNews;
	spec.x = x + 1;
	spec.y = y;
	spec.w = w - 2;
	spec.h = h - 1;
	spec.contentH = MeasuredHeight(p, [&] { return PaintNewsList(p, st, page, mine, x, 0, w); });
	spec.drag = &st.dropBar;
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanNews));
	PaintNewsList(p, st, page, mine, x, pane.Top(), w);
}

void PaintInviteDialog(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	const int mx = st.mouseX, my = st.mouseY, rowH = 54;
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, std::min(700, st.viewW - 80), std::min(660, st.viewH - 80), "Invite to the clan", pal::redText);
	const int ix = d.BodyX(), iw = d.BodyW(), listY = d.y + 124, listH = d.FooterTop() - 16 - listY;
	PaintField(p, st, ix, d.y + 68, iw, 40, c.friendSearch, "Look for a friend by name...", st.focus == kClanFriendField, kFieldClanFriend);
	const auto lower = [](std::string s) {
		for (char &ch : s) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
		return s;
	};
	const std::string want = lower(c.friendSearch);
	std::vector<SteamFriendInfo> friends;
	for (const SteamFriendInfo &f : SteamFriendsInfo()) {
		if (want.empty() || lower(f.name).find(want) != std::string::npos) friends.push_back(f);
	}
	if (friends.empty()) {
		p.Font(0);
		p.TextWrapped(ix, listY + 12, iw, 60,
			!SteamOnlineReady() ? "Steam is not available. Open Steam and try again."
			: want.empty()		? "Reading your Steam friends..."
								: "None of your Steam friends has that name.",
			pal::caption);
	}
	else {
		PaneSpec spec;
		spec.id = kPaneClanFriends;
		spec.x = ix;
		spec.y = listY;
		spec.w = iw;
		spec.h = listH;
		spec.contentH = static_cast<int>(friends.size()) * rowH;
		spec.drag = &st.dropBar;
		spec.mx = mx;
		spec.my = my;
		ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanFriends));
		const int w = iw - (pane.Scrolls() ? 14 : 0), bw = std::max({LabelWidth(p, Tr("Invite"), 110), LabelWidth(p, Tr("Invited"), 110), LabelWidth(p, Tr("In the clan"), 110)});
		std::vector<uint64_t> shown;
		for (size_t i = 0; i < friends.size(); i++) {
			const SteamFriendInfo &f = friends[i];
			const int ry = pane.Top() + static_cast<int>(i) * rowH;
			if (!pane.Shows(ry, rowH)) continue;
			shown.push_back(f.id);
			if (p.Hover(ix, ry, w, rowH, mx, my)) p.Fill(ix, ry, w, rowH - 1, pal::raised);
			Avatar(p, ix + 8, ry + 8, 36, f.id, f.name);
			const PresenceLook look = PresenceLookOf(f.presence);
			p.Font(0);
			PaintPlayerName(p, st, ix + 56, ry + 4, w - 56 - bw - 20, 24, f.id, f.name);
			p.Ellipse(ix + 57, ry + 34, 8, 8, look.dot);
			p.Font(3);
			RawText(p, ix + 71, ry + 28, w - 71 - bw - 20, 20, look.label, look.ink);
			const std::string id = std::to_string(f.id);
			const ClanMine &m = c.view->mine;
			const bool in = std::any_of(m.clan.members.begin(), m.clan.members.end(), [&](const ClanMember &o) { return o.steamId == id; });
			const bool asked = std::any_of(m.invited.begin(), m.invited.end(), [&](const ClanAsker &o) { return o.steamId == id; });
			if (in || asked) Caps(p, ix + w - bw, ry, bw - 8, rowH, in ? "In the clan" : "Invited", pal::caption, kMiddle, 1);
			else Click(p, st, ix + w - bw - 8, ry + 9, bw, 36, "Invite", ClanArg(kClInvite, static_cast<int>(f.id & 0xffffff)), !c.view->busy);
			p.Fill(ix, ry + rowH - 1, w, 1, pal::hairline);
		}
		PatronsWatch(shown);
	}
	DialogButtons(p, d, {{"Close", kClanAct, kClClose}}, mx, my);
}

void PaintMemberDialog(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	const bool leader = c.view->mine.role == ClanRole::Leader, removes = ClanCanRemove(c.view->mine.role, c.whoRole), busy = c.view->busy;
	const int rows = (leader ? 2 : 0) + (removes ? 1 : 0);
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 460, 176 + rows * 54 + 8, "Member");
	const int ix = d.BodyX(), iw = d.BodyW();
	int y = d.y + 68;
	PaintPlayerAvatar(p, ix, y, 44, IdOf(c.who), c.whoName);
	Body(p, 20, true);
	PaintPlayerName(p, st, ix + 58, y - 1, iw - 58, 26, IdOf(c.who), c.whoName, false);
	p.Font(3);
	p.Text(ix + 58, y + 25, iw - 58, 20, ClanRoleName(c.whoRole), pal::caption, kLeft);
	y += 60;
	if (leader) {
		const bool officer = c.whoRole == ClanRole::Officer;
		Click(p, st, ix, y, iw, 44, officer ? "Back to member" : "Make officer", ClanArg(kClRole, officer ? 0 : 1), !busy);
		HoverTip(p, ix, y, iw, 44, st.mouseX, st.mouseY, Tr("Officer"), Tr("Invites, accepts who asks to join, removes members and answers challenges."));
		y += 54;
		Click(p, st, ix, y, iw, 44, "Hand over the clan", kClHandOver, !busy);
		y += 54;
	}
	if (removes) Click(p, st, ix, y, iw, 44, "Remove from the clan", kClRemove, !busy);
	DialogButtons(p, d, {{"Close", kClanAct, kClClose}}, st.mouseX, st.mouseY);
}

void PaintAskDialog(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	const ClanAsk &a = c.ask;
	const char *title = "Leave the clan", *yes = "Leave";
	std::string text = TrFmt("You leave %s. You can't join another clan for 3 days.", {a.about});
	if (a.op == ClanOp::Leave && c.view->mine.role == ClanRole::Leader) text = TrFmt("You leave %s and another member will lead it. You can't join another clan for 3 days.", {a.about});
	if (a.op == ClanOp::Disband) title = "Disband the clan", yes = "Disband", text = TrFmt("%s will be gone for good, with its battles and its place.", {a.about});
	if (a.op == ClanOp::Remove) title = "Remove from the clan", yes = "Expel", text = TrFmt("%s will be out of the clan.", {a.about});
	if (a.op == ClanOp::SetRole) title = yes = "Hand over the clan", text = TrFmt("%s will lead the clan and you will be an officer.", {a.about});
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 540, 210, title, pal::redText);
	p.raw = true;
	DialogText(p, d, 72, text, pal::body);
	p.raw = false;
	DialogButtons(p, d, {{yes, kClanAct, kClDo, true, !c.view->busy}, {"Cancel", kClanAct, kClClose}}, st.mouseX, st.mouseY);
}

// Choices side by side, one lit.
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

void PaintReportDialog(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 540, 220, "Report the clan", pal::redText);
	Caps(p, d.BodyX(), d.y + 66, d.BodyW(), 20, "What is wrong?", pal::caption, kLeft, 1);
	const int on = c.ask.reason == "name" ? 0 : c.ask.reason == "emblem" ? 1 : 2;
	Choices(p, st, d.BodyX(), d.y + 94, d.BodyW(), {{Tr("The name"), ClanArg(kClReason, 0)}, {Tr("The emblem"), ClanArg(kClReason, 1)}, {Tr("Something else"), ClanArg(kClReason, 2)}}, on);
	DialogButtons(p, d, {{"Send", kClanAct, kClDo, true, !c.view->busy}, {"Cancel", kClanAct, kClClose}}, st.mouseX, st.mouseY);
}

void PaintChallengeDialog(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	const ClanRow &mine = c.view->mine.clan.row;
	const ClanRow &rival = ClansPageShown(c).row;
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 720, 462, "Challenge", pal::redText);
	const int cx = d.x + d.w / 2, eh = 132, ew = ClanEmblemWidth(eh), off = 180;
	int y = d.y + 70;
	for (const bool other : {false, true}) {
		const ClanRow &r = other ? rival : mine;
		const int mid = other ? cx + off : cx - off;
		DrawClanGlow(p, mid, y + eh / 2, 100);
		DrawClanEmblem(p, mid - ew / 2, y, eh, r.emblem);
		BigName(p, mid - 120, y + eh + 6, 240, 36, r.name, 32, kMiddle);
	}
	Display(p, 52);
	p.TextCaps(cx - 60, y + eh / 2 - 34, 120, 60, "VS", pal::redText, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
	y += eh + 60;
	const int left = (d.BodyW() - 24) * 54 / 100, half = d.BodyW() - 24 - left, rx = d.BodyX() + left + 24;
	Caps(p, d.BodyX(), y, left, 20, "Players", pal::caption, kLeft, 1);
	Caps(p, rx, y, half, 20, "Battles", pal::caption, kLeft, 1);
	Choices(p, st, d.BodyX(), y + 28, left, {{Tr("2 vs 2"), ClanArg(kClSize, 2)}, {Tr("3 vs 3"), ClanArg(kClSize, 3)}, {Tr("4 vs 4"), ClanArg(kClSize, 4)}}, c.ask.size - 2);
	Choices(p, st, rx, y + 28, half, {{TrFmt("best of %s", {"3"}), ClanArg(kClBest, 3)}, {TrFmt("best of %s", {"5"}), ClanArg(kClBest, 5)}}, c.ask.bestOf == 5 ? 1 : 0);
	p.Font(3);
	p.TextWrapped(d.BodyX(), y + 84, d.BodyW(), 44, "They have 7 days to answer, and then both have 14 to play them in any room.", pal::caption);
	DialogButtons(p, d, {{"Challenge", kClanAct, kClDo, true, !c.view->busy}, {"Cancel", kClanAct, kClClose}}, st.mouseX, st.mouseY);
}

}

void PaintClanCardDialog(Painter &p, const State &st)
{
	if (!st.clans.view) return;
	const ClansView &v = *st.clans.view;
	const ClanMark &asked = st.clans.card;
	const bool mine = v.mine.clan.Present() && asked.id == v.mine.clan.row.id;
	const ClanPage &page = mine ? v.mine.clan : v.page;
	const ClanRow &r = page.row;
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, std::min(900, st.viewW - 40), std::min(600, st.viewH - 40), "Clan", pal::redText);
	const int top = d.y + 66, h = d.FooterTop() - 16 - top, leftW = 264, x = d.BodyX();
	const bool known = r.id == asked.id && r.Shown();
	// What the player's name already said of it shows until its page comes.
	const ClanMark &mark = known ? r : asked;
	if (mark.Shown()) {
		const int statsY = top + h - 2 * kClanStatH, eh = std::min(190, statsY - top - 90), ey = top + std::max(0, (statsY - top - eh - 84) / 2);
		DrawClanGlow(p, x + leftW / 2, ey + eh / 2, std::min(leftW / 2 - 4, eh * 3 / 4));
		DrawClanEmblem(p, x + (leftW - ClanEmblemWidth(eh)) / 2, ey, eh, mark.emblem);
		BigName(p, x, ey + eh + 8, leftW, 44, mark.name, 38, kMiddle);
		p.Font(1);
		RawText(p, x, ey + eh + 52, leftW, 24, "[" + mark.tag + "]", pal::caption, kMiddle);
		if (known) PaintClanStats(p, st, r, x, statsY, leftW);
	}
	const int mx = x + leftW + 28, mw = d.x + d.w - d.pad - mx, count = static_cast<int>(page.members.size());
	Caps(p, mx, top, mw / 2, 28, "Members", pal::redText);
	if (known) {
		p.Font(3);
		RawText(p, mx + mw / 2, top, mw / 2, 28, std::to_string(r.members) + " / " + std::to_string(kClanMembers), pal::caption, kRight);
	}
	p.Fill(mx, top + 31, mw, 1, pal::lineStrong);
	const int listY = top + 32, listH = h - 32, perCol = kClanMembers / 2, rowH = std::min(44, listH / perCol);
	if (!count) {
		if (v.pageGone) Empty(p, mx, listY, mw, listH, "This clan is no more.");
		else if (v.pageFailed && !v.pageLoading) Failed(p, st, mx, listY, mw, listH, "No connection to the league.");
		else PaintSkeletonRows(p, mx, listY, mw, rowH, perCol, {{mx, 28}, {mx + 38, 160}, {mx + mw - 60, 60}});
	}
	const int cols = count > perCol ? 2 : 1, gap = 24, colW = (mw - (cols - 1) * gap) / cols;
	for (int i = 0; i < count && i < cols * perCol; i++) {
		const ClanMember &m = page.members[i];
		const int cx = mx + i / perCol * (colW + gap), cy = listY + i % perCol * rowH, gloryW = 62;
		const std::string name = m.name.empty() ? Tr("Player") : m.name;
		PaintPlayerAvatar(p, cx, cy + (rowH - 28) / 2, 28, IdOf(m.steamId), name);
		const int mark = 30, roleW = m.role == ClanRole::Member ? 0 : mark + 4;
		PaintRole(p, st, cx + colW - gloryW - mark, cy + (rowH - mark) / 2, mark, m.role);
		Body(p, 17, m.counts);
		RawText(p, cx + 38, cy, colW - 38 - gloryW - roleW - 8, rowH - 1, name, m.counts ? pal::text : pal::body);
		RawText(p, cx + colW - gloryW, cy, gloryW, rowH - 1, m.glory >= 0 ? Thousands(m.glory) : "\xE2\x80\x93", m.counts ? pal::text : pal::caption, kRight);
		p.Fill(cx, cy + rowH - 1, colW, 1, pal::hairline);
	}
	DialogButtons(p, d, {{"Close", kSetupCancel}}, st.mouseX, st.mouseY);
}

void PaintClans(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	if (!c.view) return;
	if (c.editing) {
		PaintClanEditor(p, st);
		return;
	}
	DropEditedEmblem();
	const ScreenLayout l = ScreenLayoutFor(st.viewW, st.viewH, false);
	const ClansView &v = *c.view;
	const int m = l.margin, inner = l.w - 2 * m, top = l.top, y = top + kBarH + 16, h = l.h - m - y;
	const bool in = OwnClan(v).Shown();
	if (c.guide) {
		const std::string back = Tr(c.page ? "Back" : c.ladder || !in ? "Ladder" : "My clan");
		BackButton(p, st, m, top, back, kClGuide);
		const int tx = m + LabelWidth(p, back, 120, 40 + kBackArrowW) + 24;
		Display(p, 30);
		p.TextCaps(tx, top, m + inner - tx, kBarH, "How it works", pal::text, kLeft, 1);
		PaintClanGuide(p, st, m, y, inner, h);
		return;
	}
	if (c.page && c.page != v.mine.clan.row.id) BackButton(p, st, m, top, Tr(c.ladder || !in ? "Ladder" : "My clan"), c.ladder || !in ? kClLadder : kClMine);
	else if (in) Halves(p, st, m, top);
	const bool page = c.page || (in && !c.ladder);
	const int guideW = LabelWidth(p, Tr("How it works"), 160, 40), guideRight = page ? m + inner : m + inner - kGap - std::min(420, std::max(340, inner * 420 / 1792));
	Quiet(p, st, guideRight - guideW, top, guideW, kBarH, "How it works", kClGuide);
	if (!page) {
		const int sideW = std::min(420, std::max(340, inner * 420 / 1792)), tableW = inner - sideW - kGap;
		const int fieldW = std::min(sideW, inner), fx = m + tableW + kGap;
		if (!in && !OwnClanUnknown(v) && v.boardLoaded && v.query.empty() && v.board.total) {
			Display(p, 30);
			p.TextCaps(m, top, tableW, kBarH, "Ladder of clans", pal::text, kLeft, 1);
		}
		UseSharedFonts(p);
		PaintField(p, st, fx, top, fieldW, kBarH, c.search, "Search a clan by name or tag...", st.focus == kClanSearchField, kFieldClanSearch);
		UseScreenFonts(p);
		if (!c.search.empty()) {
			const bool hot = p.Hover(fx + fieldW - 40, top, 40, kBarH, st.mouseX, st.mouseY);
			PaintStrokes(p, fx + fieldW - 40, top, kBarH, {{15, 17, 25, 27}, {25, 17, 15, 27}}, 2, hot ? pal::text : pal::textDim);
			p.AddHit(fx + fieldW - 40, top, 40, kBarH, kClanAct, kClSearchClear);
		}
		PaintLadder(p, st, m, y, tableW, h);
		PaintSide(p, st, fx, y, sideW, h);
	}
	else {
		const ClanPage &shown = ClansPageShown(c);
		const bool mine = v.mine.clan.Present() && shown.row.id == v.mine.clan.row.id;
		const int cardW = std::min(400, std::max(300, inner * 400 / 1792)), newsW = std::min(460, std::max(330, inner * 460 / 1792));
		if (shown.Present()) PaintClanCard(p, st, shown, m, y, cardW, h);
		else PaintGlassCard(p, m, y, cardW, h);
		const int mx2 = m + cardW + kGap, midW = inner - cardW - newsW - 2 * kGap;
		PaintMembers(p, st, shown, mine, mx2, y, midW, h);
		PaintNews(p, st, shown, mine, mx2 + midW + kGap, y, newsW, h);
	}
	if (!c.dialog) return;
	UseSharedFonts(p);
	if (c.dialog == kClanInviteDialog) PaintInviteDialog(p, st);
	else if (c.dialog == kClanMemberDialog) PaintMemberDialog(p, st);
	else if (c.dialog == kClanAskDialog) PaintAskDialog(p, st);
	else if (c.dialog == kClanReportDialog) PaintReportDialog(p, st);
	else PaintChallengeDialog(p, st);
	UseScreenFonts(p);
}

}
