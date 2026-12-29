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
#include "ui/fullscreen.h"
#include "ui/hovertip.h"
#include "ui/leagueui.h"
#include "ui/mpui_clans.h"
#include "ui/mpui_clans_kit.h"
#include "ui/mpui_guide.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/tableview.h"

using namespace mpui_impl;
using namespace mpui_impl::clans_kit;

namespace mpui_impl {
namespace {

// The parts of the tab. Returns where they end.
int Halves(Painter &p, const State &st, int x, int y)
{
	const ClansScreen &c = st.clans;
	int bx = x;
	const bool in = OwnClan(*c.view).Shown();
	const struct {
		const char *label;
		int click;
		bool on, there;
	} halves[] = {{"Ladder", kClLadder, !c.war && (c.ladder || !in), true}, {"My clan", kClMine, !c.war && !c.ladder && in, in}, {"The war", kClWar, c.war, !c.view->warMissing}};
	for (const auto &half : halves) {
		if (!half.there) continue;
		const std::string label = Tr(half.label);
		const int w = LabelWidth(p, label, 150, 48);
		const bool on = !c.page && half.on, hot = !on && p.Hover(bx, y, w, kBarH, st.mouseX, st.mouseY);
		p.WellSegment(bx, y, w, kBarH, on, hot);
		Caps(p, bx, y, w, kBarH, label, on || hot ? pal::text : pal::caption, kMiddle);
		// What the dot of the tab itself is about.
		if (half.click == kClMine && ClanWaiting().Total() > 0) p.Ellipse(bx + w - 16, y + 9, 8, 8, pal::red);
		if (!on) p.AddHit(bx, y, w, kBarH, kClanAct, half.click);
		bx += w + 1;
	}
	return bx;
}

enum { kColPlace, kColClan, kColLevel, kColPlayers, kColRecord, kColGlory, kColProvinces, kColJoin, kColActive };
// A clan's level is written in gold from this one. With so many places left or fewer, a clan is about to be full.
const int kGoldLevel = 8, kFewPlaces = 4;
// The heading of the ladder, and the least a row of it is high.
const int kLadderHeadH = 44, kLadderRowH = 64;

// The ladder as the table has it: by its places, or by what the player chose.
std::vector<const ClanRow *> LadderRows(const ClansView &v)
{
	std::vector<const ClanRow *> rows;
	for (const ClanRow &r : v.board.rows) rows.push_back(&r);
	const TablePrefs order = TableOf(kTableClans).prefs;
	const auto less = [&](const ClanRow *a, const ClanRow *b) {
		const auto by = [&](int x, int y) { return order.desc ? x > y : x < y; };
		switch (order.sort) {
		case kColClan: {
			const int cmp = _stricmp(a->name.c_str(), b->name.c_str());
			return order.desc ? cmp > 0 : cmp < 0;
		}
		case kColLevel: return a->xp != b->xp ? by(a->xp, b->xp) : by(a->level, b->level);
		case kColPlayers: return by(a->members, b->members);
		// Who wins more often, and between two alike who has won more.
		case kColRecord: {
			const auto part = [](const ClanRow *r) { return r->wins + r->losses ? r->wins * 1000 / (r->wins + r->losses) : -1; };
			return part(a) != part(b) ? by(part(a), part(b)) : by(a->wins, b->wins);
		}
		case kColProvinces: return by(a->provinces, b->provinces);
		// Those with a place first, whichever way it goes: the Glory of a clan of one is not on the ladder.
		case kColGlory: return !a->place != !b->place ? a->place > 0 : by(a->points, b->points);
		case kColJoin: return by(static_cast<int>(a->join), static_cast<int>(b->join));
		case kColActive: return by(a->active, b->active);
		// The clans out of the ladder have no place: last, whichever way it goes.
		default: return (a->place ? a->place : 1 << 30) != (b->place ? b->place : 1 << 30) && (!a->place || !b->place ? a->place > 0 : by(a->place, b->place));
		}
	};
	std::stable_sort(rows.begin(), rows.end(), less);
	return rows;
}

void PaintLadderCell(Painter &p, const TableCell &c, const ClanRow &r, int ry, int rowH, bool lit)
{
	const auto say = [&](const std::string &text, COLORREF ink, UINT fmt = kRight) {
		p.raw = true;
		TableSaw(kTableClans, c.column, p.TextWidth(text) + 4);
		p.raw = false;
		RawText(p, c.x, ry, c.w, rowH, text, ink, fmt);
	};
	const auto number = [&](int n) { say(n ? std::to_string(n) : "\xE2\x80\x93", n ? pal::textDim : pal::caption); };
	p.Font(0);
	switch (c.column) {
	case kColPlace:
		Display(p, 30);
		say(r.place ? std::to_string(r.place) : "\xE2\x80\x93", PlaceInk(r.place), kLeft);
		break;
	case kColClan: {
		const int eh = 50, ew = ClanEmblemWidth(eh), tx = c.x + ew + 14, tw = c.w - ew - 14;
		DrawClanEmblem(p, c.x, ry + (rowH - eh) / 2, eh, ClanDressed(r));
		Body(p, 19, true);
		p.raw = true;
		const std::string tag = "[" + r.tag + "]";
		const int whole = p.TextWidth(r.name) + 2, nw = std::min(tw, whole);
		Body(p, 16, true);
		const int tagW = p.TextWidth(tag) + 2;
		TableSaw(kTableClans, c.column, ew + 14 + whole + 10 + tagW);
		const bool beside = whole + 10 + tagW <= tw;
		p.Text(beside ? tx + nw + 10 : tx, beside ? ry + 1 : ry + 34, beside ? tagW : tw, beside ? rowH : 22, tag, pal::caption, kLeft);
		Body(p, 19, true);
		p.Text(tx, beside ? ry : ry + 9, nw, beside ? rowH : 26, r.name, r.ink ? ClanInkOf(r.ink) : lit ? pal::text : pal::body, kLeft);
		p.raw = false;
		break;
	}
	case kColLevel:
		Display(p, 28);
		say(r.level ? std::to_string(r.level) : "\xE2\x80\x93", !r.level ? pal::caption : r.level >= kGoldLevel ? pal::warn : pal::body);
		break;
	case kColPlayers: {
		// The places taken: green while there is room, amber with few left, red when full.
		const int left = kClanMembers - r.members, bw = std::min(c.w, 88), bx = c.x + c.w - bw, by = ry + rowH / 2 + 12;
		const std::string text = std::to_string(r.members) + " / " + std::to_string(kClanMembers);
		p.raw = true;
		TableSaw(kTableClans, c.column, std::max(88, p.TextWidth(text) + 4));
		p.raw = false;
		RawText(p, c.x, ry + rowH / 2 - 18, c.w, 26, text, pal::textDim, kRight);
		p.Fill(bx, by, bw, 5, pal::bg);
		p.Fill(bx, by, bw * std::clamp(r.members, 0, kClanMembers) / kClanMembers, 5, left <= 0 ? pal::red : left <= kFewPlaces ? pal::warn : pal::ok);
		break;
	}
	case kColRecord: say(Dash(r.wins, r.losses), pal::textDim); break;
	case kColProvinces: number(r.provinces); break;
	case kColGlory:
		Body(p, 19, true);
		say(r.points ? Thousands(r.points) : "\xE2\x80\x93", !r.points ? pal::caption : r.place ? pal::text : pal::textDim);
		break;
	case kColJoin: say(Tr(r.join == ClanJoin::Open ? "Open" : r.join == ClanJoin::Request ? "On request" : "By invitation"), pal::textDim, kLeft); break;
	case kColActive: number(r.active); break;
	default: break;
	}
}

// The row of one of the first three, in its metal: more by the place, and less towards the end.
void PaintPodiumRow(Painter &p, int place, int x, int y, int w, int h)
{
	struct Strip {
		int w = 0, h = 0;
		std::vector<uint32_t> px;
	};
	static Strip strips[3];
	const RECT r = p.R(x, y, w, h);
	const int pw = r.right - r.left, ph = r.bottom - r.top;
	if (place < 1 || place > 3 || pw <= 0 || ph <= 0) return;
	Strip &s = strips[place - 1];
	if (s.w != pw || s.h != ph) {
		s.w = pw;
		s.h = ph;
		s.px.resize(static_cast<size_t>(pw) * ph);
		const COLORREF ink = PlaceInk(place);
		for (int py = 0; py < ph; py++) {
			for (int px = 0; px < pw; px++) {
				// The remainder is spread among the neighbours, so that the fade shows no steps.
				const float left = 1 - static_cast<float>(px) / pw, a = 16 + 50 * left * left, spread = ((px * 5 + py * 11) & 15) / 16.0f;
				const auto part = [&](int c) { return static_cast<uint32_t>(std::min(a, c * a / 255 + spread)); };
				s.px[static_cast<size_t>(py) * pw + px] = static_cast<uint32_t>(a) << 24 | part(GetRValue(ink)) << 16 | part(GetGValue(ink)) << 8 | part(GetBValue(ink));
			}
		}
	}
	BlendPixels(p.dc, r.left, r.top, s.px.data(), pw, ph);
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
	const std::vector<const ClanRow *> rows = LadderRows(v);
	const bool rivals = std::any_of(rows.begin(), rows.end(), [&](const ClanRow *r) { return ChallengeOffered(v, *r); });
	if (rivals) buttonW = LabelWidth(p, Tr("Challenge"), 110, 28);
	const int right = x + w - 22 - (buttonW ? buttonW + 20 : 0), headH = kLadderHeadH, top = y + headH, listH = h - headH - 1;
	// The rows take what is left under the last one.
	const int shown = ClanLadderRowsFor(st), rowH = std::max(kLadderRowH, listH / shown);
	const std::vector<TableCell> cells = TableLayout(kTableClans, x + 20, right - x - 20, kTableGap);
	PaintTableHead(p, kTableClans, x, y, w, headH, listH, kTable, mx, my);
	if (rows.empty()) {
		if (v.missing) Empty(p, x, top, w, listH, "The league server does not have clans yet.");
		else if (v.boardFailed && !v.boardLoading) Failed(p, st, x, top, w, listH, "No connection to the league.");
		else if (!v.boardLoaded) {
			std::vector<std::pair<int, int>> bars;
			for (const TableCell &c : cells) bars.push_back({c.x, c.w});
			PaintSkeletonRows(p, x + 1, top, w - 2, rowH, std::min(8, listH / rowH), bars);
		}
		else Empty(p, x, top, w, listH, v.query.empty() ? "There are no clans yet" : "No clan has that name.");
		return;
	}
	// Of those the page has, some may still be on their way.
	const int first = st.clans.ladderPage * shown, count = std::clamp(v.board.total - first, 0, shown), have = std::clamp(static_cast<int>(rows.size()) - first, 0, count);
	int ry = top;
	for (int i = 0; i < have; i++) {
		const ClanRow &r = *rows[first + i];
		const bool mine = v.mine.clan.Present() && r.id == v.mine.clan.row.id, hot = p.Hover(x + 1, ry, w - 2, rowH, mx, my);
		if (mine || hot) p.Fill(x + 1, ry, w - 2, rowH - 1, mine ? pal::selected : pal::raised);
		PaintPodiumRow(p, r.place, x + 1, ry, w - 2, rowH - 1);
		if (mine) p.Fill(x + 1, ry, 3, rowH - 1, pal::red);
		p.AddHit(x + 1, ry, w - 2, rowH - 1, kClanAct, mine ? kClMine : ClanArg(kClOpen, r.id));
		for (const TableCell &c : cells) PaintLadderCell(p, c, r, ry, rowH, mine || hot);
		if (rivals) {
			if (ChallengeOffered(v, r)) {
				const std::string bar = ChallengeBar(v, r);
				Click(p, st, right + 20, ry + (rowH - 38) / 2, buttonW, 38, "Challenge", ClanArg(kClChallenge, r.id), bar.empty() && !v.busy);
				if (!bar.empty()) HoverTip(p, right + 20, ry + (rowH - 38) / 2, buttonW, 38, mx, my, std::string(), bar);
			}
		}
		else if (buttonW) {
			const Offer o = OfferOf(v, r);
			Click(p, st, right + 20, ry + (rowH - 38) / 2, buttonW, 38, o.label, o.arg, o.arg >= 0 && !v.busy, o.arg == ClanArg(kClAccept, r.id));
		}
		p.Fill(x + 1, ry + rowH - 1, w - 2, 1, pal::hairline);
		ry += rowH;
	}
	TablePainted(kTableClans);
	if (have == count) return;
	if (!have && v.boardFailed && !v.boardLoading) {
		Failed(p, st, x, top, w, listH, "No connection to the league.");
		return;
	}
	std::vector<std::pair<int, int>> bars;
	for (const TableCell &c : cells) bars.push_back({c.x, c.w});
	PaintSkeletonRows(p, x + 1, ry, w - 2, rowH, count - have, bars);
}

// The pages of the ladder, up to `right`: where they are and, with room for it, which one is on show.
void PaintLadderPages(Painter &p, const State &st, int x, int y, int right)
{
	const int pages = ClanLadderPagesFor(st), page = st.clans.ladderPage, bw = 48;
	if (pages < 2) return;
	const std::string text = TrFmt("Page %s of %s", {std::to_string(page + 1), std::to_string(pages)});
	p.Font(3);
	p.raw = true;
	const int textW = p.TextWidth(text) + 4;
	p.raw = false;
	const bool told = right - x >= 2 * bw + 8 + 12 + textW;
	const int bx = right - 2 * bw - 8;
	Quiet(p, st, bx, y, bw, kBarH, "\xE2\x80\xB9", kClPrev, page > 0);
	Quiet(p, st, bx + bw + 8, y, bw, kBarH, "\xE2\x80\xBA", kClNext, page + 1 < pages);
	p.Font(3);
	if (told) RawText(p, bx - 12 - textW, y, textW, kBarH, text, pal::caption, kRight);
}
}

int ClanLadderRowsFor(const State &st)
{
	const ScreenLayout l = ScreenLayoutFor(st.viewW, st.viewH, false);
	return std::max(3, (l.h - l.margin - l.top - kBarH - 16 - kLadderHeadH - 1) / kLadderRowH);
}

int ClanLadderPagesFor(const State &st)
{
	const int rows = ClanLadderRowsFor(st), total = st.clans.view ? st.clans.view->board.total : 0;
	return std::max(1, (total + rows - 1) / rows);
}

namespace {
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
	std::string text = TrFmt("You leave %s.", {a.about});
	if (a.op == ClanOp::Leave && c.view->mine.role == ClanRole::Leader) text = TrFmt("You leave %s and another member will lead it.", {a.about});
	if (a.op == ClanOp::Disband) title = "Disband the clan", yes = "Disband", text = TrFmt("%s will be gone for good, with its battles and its place.", {a.about});
	if (a.op == ClanOp::Remove) title = "Remove from the clan", yes = "Expel", text = TrFmt("%s will be out of the clan.", {a.about});
	if (a.op == ClanOp::SetRole) title = yes = "Hand over the clan", text = TrFmt("%s will lead the clan and you will be an officer.", {a.about});
	if (a.op == ClanOp::DeclineChallenge) {
		// Only an attack of the war is asked about: `going` while it is the player's clan that gives its own province up.
		title = yes = a.going ? "Give the province up" : "Take the attack back";
		text = a.going ? TrFmt("%s will belong to whoever attacked it, without a fight.", {a.about}) : TrFmt("%s stays as it is, and the standard is spent.", {a.about});
	}
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 540, 210, title, pal::redText);
	p.raw = true;
	DialogText(p, d, 72, text, pal::body);
	p.raw = false;
	DialogButtons(p, d, {{yes, kClanAct, kClDo, true, !c.view->busy}, {"Cancel", kClanAct, kClClose}}, st.mouseX, st.mouseY);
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
	const ClanRow rival = ClansRowOf(c, static_cast<int>(c.ask.id));
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 720, 462, "Challenge", pal::redText);
	const int cx = d.x + d.w / 2, eh = 132, ew = ClanEmblemWidth(eh), off = 180;
	int y = d.y + 70;
	for (const bool other : {false, true}) {
		const ClanRow &r = other ? rival : mine;
		const int mid = other ? cx + off : cx - off;
		DrawClanGlow(p, mid, y + eh / 2, 100);
		DrawClanEmblem(p, mid - ew / 2, y, eh, ClanDressed(r));
		BigName(p, mid - 120, y + eh + 6, 240, 36, r.name, 32, kMiddle, ClanInkOf(r.ink));
	}
	Display(p, 52);
	p.TextCaps(cx - 60, y + eh / 2 - 34, 120, 60, "VS", pal::redText, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
	y += eh + 60;
	const int left = (d.BodyW() - 24) * 54 / 100, half = d.BodyW() - 24 - left, rx = d.BodyX() + left + 24;
	Caps(p, d.BodyX(), y, left, 20, "Players", pal::caption, kLeft, 1);
	Caps(p, rx, y, half, 20, "Battles", pal::caption, kLeft, 1);
	std::vector<std::pair<std::string, int>> sizes = {{Tr("2 vs 2"), ClanArg(kClSize, 2)}, {Tr("3 vs 3"), ClanArg(kClSize, 3)}, {Tr("4 vs 4"), ClanArg(kClSize, 4)}};
	sizes.resize(std::max(2, ChallengeSize(*c.view, rival)) - 1);
	Choices(p, st, d.BodyX(), y + 28, left, sizes, c.ask.size - 2);
	Choices(p, st, rx, y + 28, half, {{TrFmt("best of %s", {"3"}), ClanArg(kClBest, 3)}, {TrFmt("best of %s", {"5"}), ClanArg(kClBest, 5)}}, c.ask.bestOf == 5 ? 1 : 0);
	p.Font(3);
	p.TextWrapped(d.BodyX(), y + 84, d.BodyW(), 44, "They have 7 days to answer and then 14 to play it. The league makes the room as soon as both clans have their players ready.", pal::caption);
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
		if (known && r.backdrop) DrawClanBehind(p, x, top, leftW, ey + eh + 24 - top, r);
		DrawClanGlow(p, x + leftW / 2, ey + eh / 2, std::min(leftW / 2 - 4, eh * 3 / 4));
		if (known && r.frame != ClanFrame::None) DrawClanFramed(p, x + (leftW - ClanFramedWidth(eh + 6)) / 2, ey, eh + 6, ClanDressed(r), r.frame, r.level);
		else DrawClanEmblem(p, x + (leftW - ClanEmblemWidth(eh)) / 2, ey, eh, known ? ClanDressed(r) : mark.emblem);
		BigName(p, x, ey + eh + 8, leftW, 44, mark.name, 38, kMiddle, known ? ClanInkOf(r.ink) : pal::text);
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

namespace {
// What is open over the page being written.
void PaintDraftPanels(Painter &p, const State &st)
{
	const ClanPanel panel = ClansPanel(st);
	if (panel == ClanPanel::Colours || panel == ClanPanel::Pictures) PaintClanDraftPanel(p, st);
	if (panel != ClanPanel::Emojis) return;
	UseSharedFonts(p);
	PaintClanDraftEmojis(p, st);
	UseScreenFonts(p);
}
}

void PaintClans(Painter &p, const State &st)
{
	const ClansScreen &c = st.clans;
	if (!c.view) return;
	if (c.editing) {
		PaintClanEditor(p, st);
		PaintDraftPanels(p, st);
		if (c.dialog == kClanDropDialog) {
			UseSharedFonts(p);
			PaintDropDialog(p, st);
			UseScreenFonts(p);
		}
		return;
	}
	DropEditedEmblem();
	const ScreenLayout l = ScreenLayoutFor(st.viewW, st.viewH, false);
	const ClansView &v = *c.view;
	const int m = l.margin, inner = l.w - 2 * m, top = l.top, y = top + kBarH + 16, h = l.h - m - y;
	const bool in = OwnClan(v).Shown();
	if (c.guide) {
		const std::string back = Tr(c.page ? "Back" : c.war ? "The war" : c.ladder || !in ? "Ladder" : "My clan");
		BackButton(p, st, m, top, back, kClGuide);
		const int tx = m + LabelWidth(p, back, 120, 40 + kBackArrowW) + 24;
		Display(p, 30);
		p.TextCaps(tx, top, m + inner - tx, kBarH, "How it works", pal::text, kLeft, 1);
		PaintClanGuide(p, st, m, y, inner, h);
		return;
	}
	int barX = m;
	if (c.page && c.page != v.mine.clan.row.id) BackButton(p, st, m, top, Tr(c.war ? "The war" : c.ladder || !in ? "Ladder" : "My clan"), c.war ? kClWar : c.ladder || !in ? kClLadder : kClMine);
	else if (in || !v.warMissing) barX = Halves(p, st, m, top) + 16;
	const bool war = !c.page && c.war, page = war || c.page || (in && !c.ladder);
	const int guideW = LabelWidth(p, Tr("How it works"), 160, 40), guideRight = page ? m + inner : m + inner - kGap - std::min(420, std::max(340, inner * 420 / 1792));
	if (!ClanWarRulesShown(c)) Quiet(p, st, guideRight - guideW, top, guideW, kBarH, "How it works", kClGuide);
	if (!page) {
		const int sideW = std::min(420, std::max(340, inner * 420 / 1792)), tableW = inner - sideW - kGap;
		const int fieldW = std::min(sideW, inner), fx = m + tableW + kGap;
		if (!in && v.warMissing && !OwnClanUnknown(v) && v.boardLoaded && v.query.empty() && v.board.total) {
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
		PaintLadderPages(p, st, barX, top, guideRight - guideW - 16);
		PaintLadder(p, st, m, y, tableW, h);
		PaintClanSide(p, st, fx, y, sideW, h);
	}
	else if (war) PaintClanWar(p, st, m, y, inner, h);
	else PaintClanPage(p, st, m, y, inner, h);
	if (!c.dialog) return;
	UseSharedFonts(p);
	if (c.dialog == kClanInviteDialog) PaintInviteDialog(p, st);
	else if (c.dialog == kClanMemberDialog) PaintMemberDialog(p, st);
	else if (c.dialog == kClanAskDialog) PaintAskDialog(p, st);
	else if (c.dialog == kClanReportDialog) PaintReportDialog(p, st);
	else if (c.dialog == kClanAttackDialog) PaintAttackDialog(p, st);
	else if (c.dialog == kClanLinkDialog) PaintLinkDialog(p, st);
	else PaintChallengeDialog(p, st);
	UseScreenFonts(p);
}

}
