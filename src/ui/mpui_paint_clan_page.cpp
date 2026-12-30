// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "core/clanlife.h"
#include "core/clantext.h"
#include "core/clanwar.h"
#include "core/leagueteam.h"
#include "core/matchhistory.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/leagueclient_clans.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/clanemblemart.h"
#include "ui/clanframeart.h"
#include "ui/colorwheel.h"
#include "ui/gameart.h"
#include "ui/emojipanel.h"
#include "ui/emptystate.h"
#include "ui/fullscreen.h"
#include "ui/gameline.h"
#include "ui/gestures.h"
#include "ui/hovertip.h"
#include "ui/leaguemodsprep.h"
#include "ui/leagueui.h"
#include "ui/mpui_clan_page.h"
#include "ui/mpui_clans.h"
#include "ui/mpui_clans_kit.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/mpui_tourney_kit.h"
#include "ui/tableview.h"

using namespace mpui_impl;
using namespace mpui_impl::clans_kit;

namespace mpui_impl {
namespace {

// The clan itself, on the left of its page.
void PaintClanCard(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const ClanRow r = ClanTrying(st, page.row);
	const bool mine = v.mine.clan.Present() && r.id == v.mine.clan.row.id, linked = LeagueLinked();
	const ClanRole role = v.mine.role;
	const int ix = x + 24, iw = w - 48;
	struct Do {
		std::string label;
		int arg;
		bool strong, enabled;
	};
	std::vector<Do> buttons;
	std::string bar;
	if (mine) {
		if (v.mine.Runs()) buttons.push_back({"Invite", kClInviteOpen, true, r.members < kClanMembers});
		if (v.mine.Runs()) buttons.push_back({"Edit the clan", kClEdit, false, true});
	}
	else if (v.mineLoaded && v.mine.clan.Present()) {
		if (ChallengeOffered(v, r)) {
			bar = ChallengeBar(v, r);
			buttons.push_back({"Challenge", ClanArg(kClChallenge, r.id), true, bar.empty()});
		}
	}
	else if (v.mineLoaded) {
		const Offer o = OfferOf(v, r);
		if (!o.label.empty()) buttons.push_back({o.label, o.arg, o.strong, o.arg >= 0});
	}
	const bool discord = !ClanTextDiscord(page.about).empty();
	if (discord) buttons.push_back({"Discord", kClDiscord, false, true});
	const bool link = linked && (mine || v.mineLoaded), framed = r.frame != ClanFrame::None;
	// Two to a row when there is no room for one under the other.
	const int count = static_cast<int>(buttons.size());
	const bool pairs = count > 1 && h < 720;
	const int linkH = link ? 44 : 20, buttonsH = (pairs ? (count + 1) / 2 : count) * 54, levelH = r.level > 0 ? 48 : 0;
	const int below = levelH + 2 * kClanStatH + buttonsH + linkH + 12, room = h - below - 84;
	// The framed emblem has the air it needs in its own box.
	const int eh = std::max(framed ? 150 : 96, std::min(framed ? 320 : 230, room - (framed ? 16 : 52)));
	int cy = y + std::max(8, std::min(framed ? 24 : 46, (room - eh) / 2));
	DrawClanBehind(p, x + 1, y + 1, w - 2, std::min(h - 2, cy - y + eh + (r.backdrop ? 40 : 20)), r);
	p.Frame(x, y, w, h, pal::hairline);
	DrawClanGlow(p, x + w / 2, cy + eh / 2, std::min(w / 2 - 4, eh * 3 / 5));
	if (framed) DrawClanFramed(p, x + (w - ClanFramedWidth(eh)) / 2, cy, eh, ClanDressed(r), r.frame, r.level);
	else DrawClanEmblem(p, x + (w - ClanEmblemWidth(eh)) / 2, cy, eh, ClanDressed(r));
	cy += eh + (framed ? 0 : 12);
	BigName(p, ix, cy, iw, 48, r.name, 46, kMiddle, ClanInkOf(r.ink));
	p.Font(1);
	RawText(p, ix, cy + 47, iw, 24, "[" + r.tag + "]", pal::caption, kMiddle);

	int sy = y + h - below;
	sy += PaintClanLevel(p, st, page, ix, sy, iw);
	PaintClanStats(p, st, r, x, sy, w);
	sy += 2 * kClanStatH;
	p.Fill(x + 1, sy, w - 2, 1, pal::hairline);
	sy += 14;
	for (int i = 0; i < count; i++) {
		const Do &b = buttons[static_cast<size_t>(i)];
		const int half = (iw - 10) / 2, bw = pairs && (i % 2 || i + 1 < count) ? half : iw, bx = pairs && i % 2 ? ix + iw - half : ix;
		if (b.strong) Click(p, st, bx, sy, bw, 44, b.label, b.arg, b.enabled && !v.busy, true);
		else Click(p, st, bx, sy, bw, 44, b.label, b.arg, b.enabled && (!v.busy || b.arg == kClDiscord));
		if (!bar.empty() && b.arg == ClanArg(kClChallenge, r.id)) HoverTip(p, bx, sy, bw, 44, st.mouseX, st.mouseY, std::string(), bar);
		if (!pairs || i % 2 || i + 1 == count) sy += 54;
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

// Nothing to show in the middle of the page yet, or why.
bool PaintWaiting(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	if (page.Present()) return false;
	if (v.pageGone) Empty(p, x, y, w, h, "This clan is no more.");
	else if ((v.pageFailed && !v.pageLoading) || (!v.pageId && v.mineFailed)) Failed(p, st, x, y, w, h, "No connection to the league.");
	else PaintSkeletonRows(p, x + 1, y, w - 2, 44, std::min(6, h / 44), {{x + 40, w * 5 / 9}});
	return true;
}

enum { kColMember, kColRole, kColSince, kColActivity, kColGlory };

// The members as the table has them, by their place in the page: from the leader down as they come, or by what the player chose.
std::vector<int> MemberRows(const ClanPage &page)
{
	std::vector<int> rows(page.members.size());
	for (size_t i = 0; i < rows.size(); i++) rows[i] = static_cast<int>(i);
	const TablePrefs order = TableOf(kTableMembers).prefs;
	if (order.sort < 0) return rows;
	std::stable_sort(rows.begin(), rows.end(), [&](int i, int j) {
		const ClanMember &a = page.members[order.desc ? j : i], &b = page.members[order.desc ? i : j];
		switch (order.sort) {
		case kColMember: return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
		case kColRole: return a.role < b.role;
		case kColSince: return a.joinedAt < b.joinedAt;
		case kColActivity: return a.seenDay > b.seenDay;
		default: return a.glory < b.glory;
		}
	});
	return rows;
}

void PaintMemberCell(Painter &p, const State &st, const TableCell &c, const ClanPage &page, const ClanMember &m, int ry, int rowH)
{
	const int mx = st.mouseX, my = st.mouseY;
	const auto width = [&](const std::string &text) {
		p.raw = true;
		const int w = p.TextWidth(text) + 4;
		p.raw = false;
		return w;
	};
	switch (c.column) {
	case kColMember: {
		const std::string name = m.name.empty() ? Tr("Player") : m.name;
		PaintPlayerAvatar(p, c.x, ry + (rowH - 37) / 2, 37, IdOf(m.steamId), name);
		Body(p, 18, m.counts);
		const int nameW = width(name);
		TableSaw(kTableMembers, c.column, 53 + nameW);
		// A box one line high: a long name goes smaller and is told whole under the mouse, instead of on two lines.
		PaintPlayerName(p, st, c.x + 53, ry + (rowH - 32) / 2, c.w - 53, 32, IdOf(m.steamId), name, false);
		if (nameW > c.w - 53) HoverTip(p, c.x, ry, c.w, rowH, mx, my, std::string(), name);
		break;
	}
	case kColRole: {
		const bool plain = m.role == ClanRole::Member;
		const int iconW = plain ? 0 : 40;
		if (!plain) DrawClanRole(p, c.x, ry + (rowH - 32) / 2, 32, m.role);
		p.Font(0);
		const std::string text = Tr(ClanRoleName(m.role));
		TableSaw(kTableMembers, c.column, iconW + width(text));
		RawText(p, c.x + iconW, ry, c.w - iconW, rowH - 1, text, plain ? pal::caption : pal::text, kLeft);
		break;
	}
	case kColSince: {
		p.Font(0);
		std::string text = m.joinedAt ? DateText(m.joinedAt) : "\xE2\x80\x93";
		const int full = width(text);
		TableSaw(kTableMembers, c.column, full);
		// In a narrow column, the year with its two last digits.
		if (m.joinedAt && full > c.w && text.size() > 4) text.erase(text.size() - 4, 2);
		RawText(p, c.x, ry, c.w, rowH - 1, text, pal::textDim, kLeft);
		break;
	}
	case kColActivity: {
		p.Font(0);
		const int64_t days = LeagueServerNowMs() / 86400000 - m.seenDay;
		const bool known = m.seenDay > 0, lately = known && days < 7;
		const std::string text = known ? MatchAgeText(MatchAgeOfDays(days)) : "\xE2\x80\x93";
		p.Ellipse(c.x, ry + rowH / 2 - 5, 8, 8, lately ? pal::ok : pal::caption);
		TableSaw(kTableMembers, c.column, 16 + width(text));
		RawText(p, c.x + 16, ry + (rowH - 32) / 2, c.w - 16, 32, text, lately ? pal::textDim : pal::caption, kLeft);
		break;
	}
	case kColGlory: {
		Body(p, 18, m.counts);
		const std::string text = m.glory >= 0 ? Thousands(m.glory) : "\xE2\x80\x93";
		const int tw = width(text);
		TableSaw(kTableMembers, c.column, tw + 36);
		// Those whose Glory makes the clan's: its emblem before it.
		if (m.counts) {
			DrawClanEmblem(p, c.x + c.w - tw - 34, ry + (rowH - 28) / 2, 28, page.row.emblem);
			HoverTip(p, c.x, ry, c.w, rowH, mx, my, Tr("Counts for the clan"), Tr("One of the three members with the most Glory."));
		}
		else if (m.glory < 0) HoverTip(p, c.x, ry, c.w, rowH, mx, my, std::string(), Tr("In placement"));
		RawText(p, c.x, ry, c.w, rowH - 1, text, m.counts ? pal::text : pal::caption, kRight);
		break;
	}
	default: break;
	}
}

void PaintMembers(Painter &p, const State &st, const ClanPage &page, bool mine, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const int mx = st.mouseX, my = st.mouseY;
	const int count = static_cast<int>(page.members.size());
	const int headH = 44, top = y + headH, listH = h - headH;
	const TablePages pages = TablePaged(count, listH, kPagerUnderRows, 56);
	const int shown = pages.Clamp(st.pages[kPagesMembers]);
	const bool runs = mine && v.mine.Runs();
	const int right = x + w - 24 - (runs ? 48 : 0);
	const bool gone = !count && (v.pageGone || (v.pageFailed && !v.pageLoading) || (!v.pageId && v.mineFailed));
	if (gone) {
		if (v.pageGone) Empty(p, x, y, w, h, "This clan is no more.");
		else Failed(p, st, x, y, w, h, "No connection to the league.");
		return;
	}
	const std::vector<TableCell> cells = TableLayout(kTableMembers, x + 24, right - x - 24, kTableGap);
	PaintTableHead(p, kTableMembers, x, y, w, headH, listH, kTable, mx, my);
	if (!count) {
		std::vector<std::pair<int, int>> bars;
		for (const TableCell &c : cells) bars.push_back({c.x, c.w});
		PaintSkeletonRows(p, x + 1, top, w - 2, pages.rowH, std::min(8, listH / pages.rowH), bars);
		return;
	}
	std::vector<uint64_t> ids;
	for (const ClanMember &m : page.members) ids.push_back(IdOf(m.steamId));
	PatronsWatch(ids);
	const std::string own = std::to_string(SteamOwnId());
	const std::vector<int> rows = MemberRows(page);
	int ry = top;
	for (int r = pages.First(shown); r < pages.End(shown); ry += pages.Tall(r++)) {
		const int i = rows[static_cast<size_t>(r)], rowH = pages.Tall(r);
		const ClanMember &m = page.members[static_cast<size_t>(i)];
		const bool you = m.steamId == own, hot = p.Hover(x + 1, ry, w - 2, rowH, mx, my);
		if (you || hot) p.Fill(x + 1, ry, w - 2, rowH - 1, you ? pal::selected : pal::raised);
		if (you) p.Fill(x + 1, ry, 3, rowH - 1, pal::red);
		p.AddHit(x + 1, ry, w - 2, rowH - 1, kClanAct, ClanArg(kClPlayer, i));
		for (const TableCell &c : cells) PaintMemberCell(p, st, c, page, m, ry, rowH);
		if (runs && !you && (ClanCanRemove(v.mine.role, m.role) || v.mine.role == ClanRole::Leader)) {
			const int bx = right + 14, by = ry + (rowH - 34) / 2;
			const bool over = p.Hover(bx, by, 34, 34, mx, my);
			p.Well(bx, by, 34, 34, over);
			for (int d = 0; d < 3; d++) p.Ellipse(bx + 8 + d * 7, by + 15, 4, 4, over ? pal::text : pal::textDim);
			p.AddHit(bx, by, 34, 34, kClanAct, ClanArg(kClMember, i));
		}
		p.Fill(x + 1, ry + rowH - 1, w - 2, 1, pal::hairline);
	}
	PaintPages(p, st, kPagesMembers, pages, x, y, w, h);
	TablePainted(kTableMembers);
}

PaneSpec PaneIn(const State &st, int id, int x, int y, int w, int h, int contentH)
{
	PaneSpec spec;
	spec.id = id;
	spec.x = x + 1;
	spec.y = y;
	spec.w = w - 2;
	spec.h = h;
	spec.contentH = contentH;
	spec.drag = &st.dropBar;
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	return spec;
}

// The colour of a clan to write in: the liveliest of its emblem, as light as it takes to be read on the page.
COLORREF ClanInk(const std::string &code)
{
	static std::string kept;
	static COLORREF ink = RGB(0xe0, 0xb6, 0x52);
	if (kept == code) return ink;
	kept = code;
	ClanEmblem e;
	if (!ParseClanEmblem(code, e)) return ink = RGB(0xe0, 0xb6, 0x52);
	const auto life = [](uint32_t c) {
		const int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
		return std::max({r, g, b}) - std::min({r, g, b});
	};
	uint32_t best = e.a;
	if (life(e.b) > life(best)) best = e.b;
	for (const ClanLayer &l : e.layers) {
		if (life(l.ink) > life(best) + 40) best = l.ink;
	}
	uint32_t lit = best;
	for (int i = 1; i < 10 && ClanContrast(lit, 0x141210) < 5.5; i++) lit = ClanTint(best, i / 10.0);
	return ink = colorwheel::Ref(lit);
}

// The text of a clan, or the one being written, with what is chosen of it.
void PaintAbout(Painter &p, const State &st, const std::string &text, bool writing, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	const int side = std::max(20, std::min(44, w / 18)), tw = std::min(780, w - 2 * side - 8);
	ClanTextShown &shown = ClanTextOnScreen();
	std::lock_guard<std::mutex> lock(shown.mx);
	const bool focused = writing && st.focus == kClanAboutField;
	const int th = shown.view.Layout(p, text, tw, writing, ClanInk(ClansPageShown(c).row.emblem), writing && c.drag == kClText ? ClanTextView::kAsItWas : focused ? st.edit.caret : ClanTextView::kNowhere);
	ScrollPane pane(p, PaneIn(st, kPaneClanText, x, y, w, h, th + 2 * kClanTextPad), st.scrolls.Of(kPaneClanText));
	p.AddHit(x + 1, y, w - 2, h, kClanAct, kClText);
	if (writing && text.empty() && !focused) {
		Body(p, 18);
		p.Text(x + side, pane.Top() + kClanTextPad, tw, 27, "Who you are, when you play and where to find you...", pal::textDim, kLeft);
	}
	shown.view.Paint(p, x + side, pane.Top() + kClanTextPad, writing ? &st.edit : &c.read, focused, st.mouseX, st.mouseY);
	if (writing || c.dialog || !p.Hover(x + 1, y, w - 2, h, st.mouseX, st.mouseY)) return;
	const std::string link = shown.view.LinkAt({st.mouseX, st.mouseY});
	if (link.empty()) return;
	p.raw = true;
	HoverTip(p, static_cast<int>((st.mouseX - p.ox) / p.s) - 8, static_cast<int>((st.mouseY - p.oy) / p.s) - 14, 16, 28, st.mouseX, st.mouseY, std::string(), link);
	p.raw = false;
}

void PaintFront(Painter &p, const State &st, const ClanPage &page, bool mine, int x, int y, int w, int h)
{
	if (PaintWaiting(p, st, page, x, y, w, h)) return;
	if (!page.about.empty()) PaintAbout(p, st, page.about, false, x, y, w, h);
	else if (mine && st.clans.view->mine.Runs()) PaintEmptyState(p, x, y, w, h, Tr("Tell who you are"), st.mouseX, st.mouseY, {"Write the page", kClanAct, kClWrite}, EmptyArt::Crown);
	else Empty(p, x, y, w, h, "This clan has not written its page yet.");
}

// The pages to begin with, under the first line of an empty one.
void PaintTemplates(Painter &p, const State &st, int x, int y, int w, int h)
{
	const struct {
		const char *art, *title;
	} cards[kClanTemplates] = {{"standard", "Recruiting"}, {"campaign", "Timetable"}, {"scroll", "Rules"}, {"eagle", "History"}};
	const int side = std::max(20, std::min(44, w / 18)), iw = std::min(780, w - 2 * side - 8), gap = 14, top = y + kClanTextPad + 64;
	const int columns = iw >= 640 ? 4 : 2, rows = kClanTemplates / columns, cw = (iw - gap * (columns - 1)) / columns, ch = std::min(190, (y + h - 20 - top - 30 - gap * (rows - 1)) / rows);
	if (ch < 80) return;
	Caps(p, x + side, top - 6, iw, 22, "Templates", pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 1);
	for (int i = 0; i < kClanTemplates; i++) {
		const int cx = x + side + i % columns * (cw + gap), cy = top + 28 + i / columns * (ch + gap);
		const bool hot = p.Hover(cx, cy, cw, ch, st.mouseX, st.mouseY);
		p.Fill(cx, cy, cw, ch, hot ? pal::button : pal::raised);
		p.Frame(cx, cy, cw, ch, hot ? pal::edgeHot : pal::hairline);
		const int art = ch - 68;
		if (art >= 30) DrawGameArtAt(p, cx + cw / 2, cy + 14 + art / 2, art, cards[i].art);
		Body(p, 17, true);
		p.Text(cx + 8, cy + ch - 48, cw - 16, 36, cards[i].title, hot ? pal::text : pal::body, kMiddle | DT_END_ELLIPSIS);
		p.AddHit(cx, cy, cw, ch, kClanAct, ClanArg(kClTemplate, i));
	}
}

// The clan with what is being changed of it.
void PaintFace(Painter &p, const State &st, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	ClanRow r = c.view->mine.clan.row;
	r.emblem = ClanEmblemCode(c.ed.emblem);
	const std::string emblem = ClanDressed(r);
	const bool framed = r.frame != ClanFrame::None;
	const int eh = std::max(120, std::min(framed ? 320 : 230, h - 160)), cy = y + std::min(46, (h - eh - 100) / 2);
	DrawClanBehind(p, x + 1, y + 1, w - 2, std::min(h - 2, cy - y + eh + (r.backdrop ? 40 : 20)), r);
	p.Frame(x, y, w, h, pal::hairline);
	DrawClanGlow(p, x + w / 2, cy + eh / 2, std::min(w / 2 - 4, eh * 3 / 5));
	if (framed) DrawClanFramed(p, x + (w - ClanFramedWidth(eh)) / 2, cy, eh, emblem, r.frame, r.level);
	else DrawClanEmblem(p, x + (w - ClanEmblemWidth(eh)) / 2, cy, eh, emblem);
	BigName(p, x + 24, cy + eh + 12, w - 48, 48, c.name, 46, kMiddle, ClanInkOf(r.ink));
	p.Font(1);
	RawText(p, x + 24, cy + eh + 59, w - 48, 24, "[" + c.tag + "]", pal::caption, kMiddle);
}

// The pictures of the game, each put where the caret is.
void PaintPictures(Painter &p, const State &st, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	Heading(p, x, y, w, Tr("Pictures of the game"));
	const int pad = 22, gap = 10, iw = w - 2 * pad, room = h - 50 - 2 * pad;
	// As many to a row as make them the largest.
	int columns = 1, ah = 0;
	for (int n = 3; n <= 10; n++) {
		const int rows = (kClanPictureCount + n - 1) / n;
		int size = std::min(112, (room - (rows - 1) * gap) / rows);
		while (size > 0 && n * GameArtWidth(size) + (n - 1) * gap > iw) size--;
		if (size > ah) {
			ah = size;
			columns = n;
		}
	}
	if (ah < 20) return;
	const int aw = GameArtWidth(ah), step = (iw - aw) / (columns - 1);
	for (int i = 0; i < kClanPictureCount; i++) {
		const int cx = x + pad + i % columns * step, cy = y + 50 + pad + i / columns * (ah + gap);
		DrawGameArt(p, cx, cy, ah, ClanPictureName(i));
		if (p.Hover(cx, cy, aw, ah, st.mouseX, st.mouseY)) p.Frame(cx - 2, cy - 2, aw + 4, ah + 4, pal::text);
		p.AddHit(cx, cy, aw, ah, kClanAct, ClanArg(kClPicture, i));
	}
}

// The page being written: its tools, the text and what is left of it. The pictures have a tool where they are not beside it.
void PaintWriting(Painter &p, const State &st, int x, int y, int w, int h, bool pictures)
{
	const ClansScreen &c = st.clans;
	// Seventeen tools of 48 and three gaps; narrower ones where the page is, and in two rows where even those don't fit.
	const int kTools = 17, kGaps = 3, one = (w - 32 - kGaps * 15) / kTools;
	const bool two = one < 38;
	const int step = two ? 44 : std::min(48, one), wide = step - 4, toolsH = two ? 102 : 58;
	// What is left only shows once it matters.
	const int room = static_cast<int>(kClanTextBytes) - static_cast<int>(c.draft.text.size()), footH = room < 300 ? 40 : 0;
	int ty = y + 10;
	p.Fill(x + 1, y + 1, w - 2, toolsH - 1, pal::raised);
	p.Fill(x + 1, y + toolsH, w - 2, 1, pal::hairline);
	int tx = x + 16;
	const auto letter = [&](const char *text, int tool, const char *label, ControlKey keys, HFONT font) {
		PaintIcon(p, st, tx, ty, wide, {}, label, keys, ClanArg(kClTool, tool));
		SelectObject(p.dc, font);
		const bool hot = p.Hover(tx, ty, wide, 38, st.mouseX, st.mouseY);
		RawText(p, tx, ty, wide, 38, text, hot ? pal::text : pal::textDim, kMiddle);
		tx += step;
	};
	const auto icon = [&](const std::vector<Stroke> &strokes, int arg, const char *label, ControlKey keys, bool enabled = true, bool on = false) {
		PaintIcon(p, st, tx, ty, wide, strokes, label, keys, arg, enabled, on);
		tx += step;
	};
	const auto gap = [&] {
		p.Fill(tx + 5, ty + 7, 1, 24, pal::edge);
		tx += 15;
	};
	letter("T", kClanTitle, "Title", {}, BrandFont(BrandFace::Display, 27, p.s));
	letter("T", kClanSubtitle, "Subtitle", {}, BrandFont(BrandFace::Display, 20, p.s));
	letter("B", kClanBold, "Bold", {'B', kKeyCtrl}, BrandFont(BrandFace::BodyBold, 19, p.s));
	letter("I", kClanItalic, "Italic", {'I', kKeyCtrl}, BrandFont(BrandFace::BodyItalic, 19, p.s));
	letter("U", kClanUnder, "Underline", {'U', kKeyCtrl}, BrandFont(BrandFace::Body, 19, p.s));
	p.Fill(tx - step + wide / 2 - 7, ty + 29, 14, 2, pal::textDim);
	letter("S", kClanStruck, "Strikethrough", {}, BrandFont(BrandFace::Body, 19, p.s));
	p.Fill(tx - step + wide / 2 - 9, ty + 19, 18, 2, pal::textDim);
	letter("A", kClanTools, "Colour", {}, BrandFont(BrandFace::BodyBold, 18, p.s));
	{
		// The letter over a band of the colours, as what it opens.
		const int bx = tx - step, n = kClanHues - 1, bw = std::max(n, wide - 16), by = ty + 30;
		p.AddHit(bx, ty, wide, 38, kClanAct, kClWriteColours);
		if (c.draft.panel == ClanPanel::Colours) p.Frame(bx, ty, wide, 38, pal::red);
		for (int i = 0; i < n; i++) p.Fill(bx + (wide - bw) / 2 + i * bw / n, by, (i + 1) * bw / n - i * bw / n, 3, ClanTextView::Ink(static_cast<ClanHue>(i + 1), ClanInk(ClansPageShown(c).row.emblem)));
	}
	gap();
	icon({{2.5f, 5, 3.5f, 5}, {7.5f, 5, 18, 5}, {2.5f, 10, 3.5f, 10}, {7.5f, 10, 18, 10}, {2.5f, 15, 3.5f, 15}, {7.5f, 15, 18, 15}}, ClanArg(kClTool, kClanList), "List", {});
	icon({{2, 4, 3.6f, 3}, {3.6f, 3, 3.6f, 8}, {8, 5.5f, 18, 5.5f}, {8, 14.5f, 18, 14.5f}, {2, 12.6f, 3.2f, 11.8f}, {3.2f, 11.8f, 4.6f, 12.6f}, {4.6f, 12.6f, 4.4f, 14}, {4.4f, 14, 2, 17}, {2, 17, 5, 17}}, ClanArg(kClTool, kClanNumbers), "Numbered list", {});
	icon({{3, 3, 3, 17}, {8, 5.5f, 18, 5.5f}, {8, 10, 18, 10}, {8, 14.5f, 14, 14.5f}}, ClanArg(kClTool, kClanQuote), "Quote", {});
	icon({{2.5f, 4, 17.5f, 4}, {6, 8, 14, 8}, {2.5f, 12, 17.5f, 12}, {6, 16, 14, 16}}, ClanArg(kClTool, kClanCentre), "In the middle", {});
	icon({{1.5f, 10, 6, 10}, {14, 10, 18.5f, 10}, {10, 6.5f, 13.5f, 10}, {13.5f, 10, 10, 13.5f}, {10, 13.5f, 6.5f, 10}, {6.5f, 10, 10, 6.5f}}, ClanArg(kClTool, kClanRule), "Dividing line", {});
	if (two) tx = x + 16, ty += 44;
	else gap();
	icon({{8, 12, 12, 8}, {9, 5.5f, 11.4f, 3.1f}, {11.4f, 3.1f, 14, 2.6f}, {14, 2.6f, 16.6f, 3.8f}, {16.6f, 3.8f, 17.5f, 6.4f}, {17.5f, 6.4f, 16.9f, 8.6f}, {16.9f, 8.6f, 14.5f, 11}, {11, 14.5f, 8.6f, 16.9f}, {8.6f, 16.9f, 6, 17.4f}, {6, 17.4f, 3.4f, 16.2f}, {3.4f, 16.2f, 2.5f, 13.6f}, {2.5f, 13.6f, 3.1f, 11.4f}, {3.1f, 11.4f, 5.5f, 9}},
		ClanArg(kClTool, kClanLink), "Link", {'K', kKeyCtrl});
	PaintIcon(p, st, tx, ty, wide, {}, "Emojis", {}, kClWriteEmojis, true, c.draft.panel == ClanPanel::Emojis);
	PaintEmojiButtonFace(p, tx, ty, wide, 38, 22);
	tx += step;
	if (pictures) {
		PaintIcon(p, st, tx, ty, wide, {}, "Pictures of the game", {}, kClWritePictures, true, c.draft.panel == ClanPanel::Pictures);
		DrawGameArtAt(p, tx + wide / 2, ty + 19, 30, "legionary");
		tx += step;
	}
	gap();
	icon(TurnBackStrokes(false), ClanArg(kClTool, kClanUndoText), "Undo", {'Z', kKeyCtrl}, !c.draft.undo.empty());
	icon(TurnBackStrokes(true), ClanArg(kClTool, kClanRedoText), "Redo", {'Y', kKeyCtrl}, !c.draft.redo.empty());

	PaintAbout(p, st, c.draft.text, true, x, y + toolsH + 1, w, h - toolsH - footH - 2);
	if (c.draft.text.empty()) PaintTemplates(p, st, x, y + toolsH + 1, w, h - toolsH - footH - 2);
	if (!footH) return;
	const int fy = y + h - footH;
	p.Fill(x + 1, fy, w - 2, footH - 1, pal::raised);
	p.Fill(x + 1, fy, w - 2, 1, pal::hairline);
	p.Font(3);
	RawText(p, x + 24, fy, w - 48, footH, TrFmt("Room for %s more characters", {std::to_string(std::max(0, room))}), room < 100 ? pal::redText : pal::caption);
}

const COLORREF kGold = RGB(0xd9, 0xb0, 0x4a);

const ClanMember *MemberOf(const ClanPage &page, const std::string &steamId)
{
	for (const ClanMember &m : page.members) {
		if (m.steamId == steamId) return &m;
	}
	return nullptr;
}

void PaintErrand(Painter &p, const State &st, const ClanPage &page, const ClanErrand &e, int xp, int x, int y, int w, int h)
{
	const COLORREF lit = e.done ? pal::ok : pal::red;
	p.Fill(x, y, w, h, pal::raised);
	p.Frame(x, y, w, h, e.done ? RGB(0x4c, 0x6a, 0x42) : pal::hairline);
	DrawGameArt(p, x + 18, y + 16, 76, ErrandArt(e));
	// What it gives, each with its own picture: the experience and a standard for the war.
	const struct {
		std::string text;
		const char *art;
		int side;
	} gives[] = {{"+1", "standard", 30}, {"+" + std::to_string(xp), "experience", 34}};
	const bool stacked = w < 250;
	const int right = x + w - 18, artW = GameArtWidth(34);
	int from = right, edge = right, row = y + 16 + (stacked ? 34 : 0);
	Body(p, 17, true);
	p.raw = true;
	for (const auto &g : gives) {
		const int tw = p.TextWidth(g.text) + 4, gw = GameArtWidth(g.side);
		DrawGameArt(p, edge - (artW + gw) / 2, row + 14 - g.side / 2, g.side, g.art, GameArtLook::Cut);
		edge -= artW + 3 + tw;
		p.Text(edge, row, tw, 28, g.text, kGold, kRight);
		from = std::min(from, edge);
		if (stacked) {
			edge = right;
			row -= 34;
		}
		else edge -= 12;
	}
	p.raw = false;
	HoverTip(p, from - 4, y + 12, right - from + 8, stacked ? 70 : 36, st.mouseX, st.mouseY, Tr("Rewards"), TrFmt("%s of experience for the clan and one standard for the war.", {std::to_string(xp)}));
	Display(p, 27);
	p.raw = true;
	p.TextWrapped(x + 18, y + 102, w - 36, 64, ErrandAsked(e), pal::text);
	p.raw = false;
	// Who did it, each their part of the bar.
	const int bx = x + 18, bw = w - 36, by = y + h - 68;
	p.Fill(bx, by, bw, 12, pal::shadow);
	int done = 0, faces = 0;
	const int most = std::max(1, (bw - 70) / 30);
	for (const ClanErrand::Share &s : e.shares) {
		const int from = std::min(done, e.target), to = std::min(done + s.n, e.target), sx = bx + bw * from / e.target, sw = bw * to / e.target - bw * from / e.target;
		done += s.n;
		const ClanMember *m = MemberOf(page, s.steamId);
		const std::string name = m && !m->name.empty() ? m->name : Tr("Player"), said = name + ": " + std::to_string(s.n);
		if (sw > 0) p.Fill(sx, by, std::max(1, sw - (to < e.target ? 2 : 0)), 12, lit);
		p.raw = true;
		if (sw > 0) HoverTip(p, sx, by - 6, sw, 24, st.mouseX, st.mouseY, std::string(), said);
		if (faces < most) {
			PaintPlayerAvatar(p, bx + faces * 30, by + 24, 26, IdOf(s.steamId), name);
			HoverTip(p, bx + faces * 30, by + 24, 26, 26, st.mouseX, st.mouseY, std::string(), said);
			faces++;
		}
		p.raw = false;
	}
	if (done < e.progress) p.Fill(bx + bw * done / e.target, by, bw * e.progress / e.target - bw * done / e.target, 12, lit);
	Body(p, 17, true);
	if (e.done) PaintStrokes(p, bx + bw - 26, by + 24, 26, {{5, 13, 11, 19}, {11, 19, 22, 7}}, 3, pal::ok);
	else RawText(p, bx + bw - 70, by + 22, 70, 28, std::to_string(e.progress) + " / " + std::to_string(e.target), pal::textDim, kRight);
}

// What makes the clan grow, told by what each thing gives.
const int kGainsH = 200;
void PaintGains(Painter &p, int errand, int x, int y, int w, int h)
{
	const struct {
		const char *art, *label, *more;
		int xp;
	} gains[] = {
		{"medal", "League or cup game won", "For each member who plays it, and 10 if it is lost. The first 6 games of each one in a day count.", 20},
		{"battle", "Battle won", "Two or more of the clan together against another clan. It gives 20 if it is lost.", 40},
		{"scroll", "Errand done", "It also gives a standard: taking or attacking a province of the war costs one.", errand},
	};
	const int n = static_cast<int>(std::size(gains)), art = std::min(84, h - 124), top = y + (h - art - 116) / 2;
	for (int i = 0; i < n; i++) {
		const int cx = x + 1 + (w - 2) * i / n, cw = x + 1 + (w - 2) * (i + 1) / n - cx, side = GameArtWidth(art) + 16;
		if (i) p.Fill(cx, y, 1, h, pal::hairline);
		const std::string gives = "+" + std::to_string(gains[i].xp);
		Display(p, 46);
		p.raw = true;
		const int gw = std::max(p.TextWidth(gives) + 4, 92), gx = cx + (cw - side - gw) / 2;
		p.raw = false;
		DrawGameArt(p, gx, top, art, gains[i].art);
		RawText(p, gx + side, top + art / 2 - 36, gw + 20, 46, gives, kGold);
		p.Font(3);
		p.Text(gx + side, top + art / 2 + 10, gw + 20, 22, Tr("experience"), pal::caption);
		Caps(p, cx + 8, top + art + 10, cw - 16, 20, gains[i].label, pal::text, kMiddle, 1);
		p.Font(3);
		p.TextWrapped(cx + 22, top + art + 36, cw - 44, 80, gains[i].more, pal::caption, DT_CENTER);
	}
}

int PaintErrandsList(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const ClanErrands &all = v.mine.errands;
	const int top = y, n = static_cast<int>(all.list.size());
	const int64_t left = all.endsAt - LeagueServerNowMs();
	Heading(p, x, y, w, Tr("Errands of the week"), left > 0 && n ? TrFmt("%s left", {ClanTimeText(left)}) : std::string());
	y += 50;
	if (!n) {
		Empty(p, x, y, w, 220, "The errands come on Monday.");
		y += 220;
	}
	else {
		const int perRow = w >= 700 ? 3 : 1, gap = 14, cw = (w - 48 - (perRow - 1) * gap) / perRow, ch = perRow == 1 ? 222 : 246;
		for (int i = 0; i < n; i++) PaintErrand(p, st, page, all.list[static_cast<size_t>(i)], all.xp, x + 24 + i % perRow * (cw + gap), y + 20 + i / perRow * (ch + gap), cw, ch);
		y += 20 + (n + perRow - 1) / perRow * (ch + gap) + 8;
	}
	if (page.row.level > 0) {
		p.Fill(x + 1, y, w - 2, 1, pal::hairline);
		y += PaintLevelStrip(p, st, page, x, y, w);
		if (all.xp > 0) {
			const int tall = std::max(kGainsH, top + h - y);
			p.Fill(x + 1, y, w - 2, 1, pal::hairline);
			PaintGains(p, all.xp, x, y + 1, w, tall - 1);
			y += tall;
		}
	}
	return y - top;
}

int PaintHistoryList(Painter &p, const State &st, const ClanHistory &h, int x, int y, int w)
{
	const int top = y, cells = 5, shelfH = 152;
	const struct {
		const char *art, *label;
		std::string value;
		bool any;
	} shelf[cells] = {
		{"cup", "Cups", std::to_string(h.cups), h.cups > 0},
		{"victory", "Victories", std::to_string(h.wins), h.wins > 0},
		{"streak", "Longest streak", std::to_string(h.bestStreak), h.bestStreak > 0},
		{"throne", "Best place", h.bestPlace ? std::to_string(h.bestPlace) : "\xE2\x80\x93", h.bestPlace > 0},
		{"campaign", "Conquests", std::to_string(h.conquests), h.conquests > 0},
	};
	for (int i = 0; i < cells; i++) {
		const int cx = x + 1 + (w - 2) * i / cells, cw = x + 1 + (w - 2) * (i + 1) / cells - cx;
		if (i) p.Fill(cx, y, 1, shelfH, pal::hairline);
		DrawGameArtAt(p, cx + cw / 2, y + 50, 72, shelf[i].art, shelf[i].any ? GameArtLook::Tile : GameArtLook::Faded);
		Display(p, 30);
		RawText(p, cx, y + 90, cw, 32, shelf[i].value, pal::text, kMiddle);
		Caps(p, cx + 2, y + 123, cw - 4, 18, shelf[i].label, pal::caption, kMiddle, 0);
	}
	y += shelfH;
	p.Fill(x + 1, y, w - 2, 1, pal::lineStrong);
	if (h.events.empty()) {
		Empty(p, x, y, w, 240, "Its history starts today.");
		return y + 240 - top;
	}
	const int cx = x + 58, tx = cx + 48, rowH = 66, first = y + 26;
	std::string month;
	int last = first;
	// The line first, for the circles to go over it: as long as what follows makes it.
	{
		int end = y + 10;
		std::string m;
		for (const ClanEvent &e : h.events) {
			const std::string of = MonthOf(e.at);
			if (of != m) end += 44, m = of;
			last = end + rowH / 2;
			end += rowH;
		}
	}
	p.Fill(cx - 1, first, 2, last - first, pal::lineStrong);
	y += 10;
	for (const ClanEvent &e : h.events) {
		const std::string of = MonthOf(e.at);
		if (of != month) {
			month = of;
			p.Diamond(cx, y + 24, 6, pal::lineStrong);
			Display(p, 25);
			RawText(p, tx, y + 4, w - (tx - x) - 24, 40, month, pal::caption);
			y += 44;
		}
		const ClanEventLook look = ClanEventTold(e);
		const int my = y + rowH / 2;
		DrawGameArtAt(p, cx, my, 54, look.art, look.tone == ClanEventLook::Bad ? GameArtLook::CoinBad : GameArtLook::Coin);
		const bool whom = e.rival.Shown() && e.rival.id > 0;
		const int dateW = 92, ew = whom ? 50 : 0, right = x + w - 28, tw = right - dateW - ew - 10 - tx;
		if (whom && p.Hover(tx - 6, y + 2, right - tx + 12, rowH - 4, st.mouseX, st.mouseY)) p.Fill(tx - 6, y + 2, right - tx + 12, rowH - 4, pal::raised);
		Body(p, 18, look.tone != ClanEventLook::Plain);
		RawText(p, tx, look.under.empty() ? y : y + 8, tw, look.under.empty() ? rowH : 26, look.text, pal::text);
		p.Font(3);
		if (!look.under.empty()) RawText(p, tx, y + 34, tw, 22, look.under, pal::caption);
		if (whom) DrawClanEmblem(p, right - dateW - 42, my - 21, 42, e.rival.emblem);
		p.Font(3);
		RawText(p, right - dateW, y, dateW, rowH, mpui_tourney_impl::DayText(e.at), pal::caption, kRight);
		if (whom) p.AddHit(tx - 6, y + 2, right - tx + 12, rowH - 4, kClanAct, ClanArg(kClOpen, e.rival.id));
		y += rowH;
	}
	return y + 16 - top;
}

void PaintHistory(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	if (PaintWaiting(p, st, page, x, y, w, h)) return;
	if (!v.historyLoaded || v.historyId != page.row.id) {
		if (v.historyFailed) Failed(p, st, x, y, w, h, "No connection to the league.");
		else PaintSkeletonRows(p, x + 1, y, w - 2, 66, std::min(8, h / 66), {{x + 34, 46}, {x + 106, 260}, {x + w - 110, 80}});
		return;
	}
	const int need = MeasuredHeight(p, [&] { return PaintHistoryList(p, st, v.history, x, 0, w); });
	ScrollPane pane(p, PaneIn(st, kPaneClanHistory, x, y, w, h, need), st.scrolls.Of(kPaneClanHistory));
	PaintHistoryList(p, st, v.history, x, pane.Top(), w);
}

// As many as the league keeps.
const int kBattleLines = 5;
const char *const kNoBattles = "No battles yet", *const kWhatBattle = "Two or more of a clan together against another clan: that game is a battle.";
const char *const kWhyNotCounted = "Only the first three battles a day against the same clan count.";

// The last battles of a clan, each with its page behind it.
void PaintBattles(Painter &p, const State &st, const ClanPage &page, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const int pad = 16, gap = 10;
	if (!page.Present() && !v.pageGone && !(v.pageFailed && !v.pageLoading) && (v.pageId || !v.mineFailed)) {
		PaintGameLineBones(p, x + pad, y + pad, w - 2 * pad, h - 2 * pad, kBattleLines);
		return;
	}
	if (PaintWaiting(p, st, page, x, y, w, h)) return;
	const int count = static_cast<int>(page.battles.size());
	if (!count) {
		PaintEmptyState(p, x, y, w, h, Tr(kNoBattles), -1, -1, {}, EmptyArt::Swords);
		HoverTip(p, x + 1, y, w - 2, h, st.mouseX, st.mouseY, std::string(), Tr(kWhatBattle));
		return;
	}
	const int lineH = std::clamp((h - 2 * pad + gap) / count - gap, kGameLineMinH, kGameLineH);
	int ly = y + pad;
	for (const ClanBattle &b : page.battles) {
		if (ly + lineH > y + h) break;
		GameLine g;
		g.result = b.won ? GameLine::Won : GameLine::Lost;
		g.clans = true;
		g.rival = b.rival;
		g.kind = Tr(SizeText(b.size));
		g.mapType = b.map;
		if (!b.map.empty()) g.map = LeagueMapText(b.map);
		g.durationMs = b.durationMs;
		g.when = Ago(b.at);
		PaintGameLine(p, x + pad, ly, w - 2 * pad, lineH, g, kClanAct, ClanArg(kClBattle, static_cast<int>(b.id)), st.mouseX, st.mouseY);
		if (!b.counted) HoverTip(p, x + pad, ly, w - 2 * pad, lineH, st.mouseX, st.mouseY, Tr("Not counted"), Tr(kWhyNotCounted));
		ly += lineH + gap;
	}
}

struct MeetingFace {
	uint64_t id = 0;
	std::string name;
};

// Who is ready on each side, this clan's on the left: a place for each player the battle needs, empty until somebody takes it.
int PaintReadyFaces(Painter &p, const State &st, const std::vector<MeetingFace> &mine, const std::vector<MeetingFace> &theirs, int need, int x, int y, int w)
{
	const int half = (w - 24) / 2, step = std::min(48, half / std::max(1, need)), size = step - 8;
	for (const bool own : {true, false}) {
		const std::vector<MeetingFace> &faces = own ? mine : theirs;
		const int row = need * step - 8, fx = own ? x + (half - row) / 2 : x + w - half + (half - row) / 2;
		for (int i = 0; i < need; i++) {
			const int cx = fx + i * step;
			if (i >= static_cast<int>(faces.size())) {
				p.Fill(cx, y, size, size, pal::well);
				p.Frame(cx, y, size, size, pal::lineStrong);
				continue;
			}
			const MeetingFace &f = faces[static_cast<size_t>(i)];
			p.raw = true;
			PaintPlayerAvatar(p, cx, y, size, f.id, f.name);
			p.Frame(cx - 2, y - 2, size + 4, size + 4, pal::ok);
			p.raw = false;
			HoverTip(p, cx, y, size, size, st.mouseX, st.mouseY, f.name, Tr("Ready"));
		}
	}
	p.Fill(x + w / 2, y + 4, 1, size - 8, pal::lineStrong);
	return size;
}

// A challenge that was accepted: who is ready on both sides and the button to be; an attack of the war first has its hour, and who is coming.
int PaintMeeting(Painter &p, const State &st, const ClanPage &page, int index, int x, int y, int w)
{
	const ClansView &v = *st.clans.view;
	const ClanChallenge &c = v.mine.challenges[static_cast<size_t>(index)];
	const int top = y, ix = x + 24, iw = w - 48, cx = x + w / 2, eh = 78, ew = ClanEmblemWidth(eh);
	const int64_t now = LeagueServerNowMs();
	const bool open = !c.War() || now >= c.playAt - kWarMeet;
	const ClanNow going = ClanNowState();
	const bool here = going.challenge == c.id;
	const int wins = here ? going.wins : c.wins, losses = here ? going.losses : c.losses;
	const bool played = wins + losses > 0;
	Heading(p, x, y, w, c.War() ? TrFmt("Battle for %s", {Tr(WarProvinces()[c.province].name)}) : Tr("Clan challenge"), Tr(SizeText(c.size)));
	y += 66;
	DrawClanEmblem(p, cx - 56 - ew, y, eh, page.row.emblem);
	DrawClanEmblem(p, cx + 56, y, eh, c.rival.emblem);
	Display(p, played ? 50 : 36);
	RawText(p, cx - 54, y, 108, eh, played ? Dash(wins, losses) : std::string("VS"), !played ? pal::text : wins > losses ? pal::ok : wins < losses ? pal::redText : pal::text, kMiddle);
	p.AddHit(cx + 56, y, ew, eh, kClanAct, ClanArg(kClOpen, c.rival.id));
	y += eh + 12;
	BigName(p, ix, y, iw, 36, c.War() && !open ? mpui_tourney_impl::WhenText(c.playAt) : c.rival.name, 32, kMiddle);
	y += 36;
	p.Font(3);
	PaintPiecesMiddle(p, ix, y, iw, 22, {c.War() && !open ? c.rival.name : std::string(), TrFmt("Best of %s", {std::to_string(c.bestOf)}), open ? TrFmt("%s left", {ClanTimeText(std::max<int64_t>(0, c.endsAt - now))}) : std::string()});
	// The mods it is played with: without them nobody can be ready.
	const LeagueModsRule &mods = v.mine.mods;
	const LeagueModsCheck fit = LeagueModsFitNow(mods);
	const LeagueModsPrepView prep = LeagueModsPrepState(kClanWarModsOwner);
	const bool fits = fit.fit == LeagueModsFit::Ok;
	if (mods.set) {
		y += 24;
		const std::string line = prep.line.empty() ? fits ? LeagueModsRuleText(mods) : LeagueModsProblemText(mods, fit) : prep.line;
		const int lines = std::min(44, p.Measure(iw, line) + 2);
		p.raw = true;
		p.Text(ix, y, iw, std::max(22, lines), line, prep.failed || (prep.line.empty() && !fits) ? pal::bad : prep.line.empty() ? pal::caption : pal::ok, DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS);
		p.raw = false;
		y += std::max(0, lines - 22);
	}
	y += 34;
	const auto nameOf = [&](const std::string &steamId) {
		for (const ClanMember &k : page.members) {
			if (k.steamId == steamId && !k.name.empty()) return k.name;
		}
		return Tr("Player");
	};
	if (open) {
		std::vector<MeetingFace> mine, theirs;
		if (here) {
			for (const ClanNow::Ready &r : going.ready) (r.mine ? mine : theirs).push_back({IdOf(r.steamId), r.name.empty() ? Tr("Player") : r.name});
		}
		else {
			for (const ClanChallenge::Person &o : c.people) {
				if (o.here) mine.push_back({IdOf(o.steamId), nameOf(o.steamId)});
			}
			for (const ClanAsker &o : c.rivals) theirs.push_back({IdOf(o.steamId), o.name.empty() ? Tr("Player") : o.name});
		}
		y += PaintReadyFaces(p, st, mine, theirs, c.size, ix, y, iw) + 16;
	}
	else if (!c.people.empty()) {
		// The faces of those who said something, the ones coming first.
		std::vector<const ClanChallenge::Person *> people;
		for (const ClanChallenge::Person &o : c.people) people.push_back(&o);
		std::stable_sort(people.begin(), people.end(), [](const auto *a, const auto *b) { return a->going > b->going; });
		const int size = 38, step = 46, n = std::min(static_cast<int>(people.size()), iw / step);
		int fx = cx - (n * step - 8) / 2;
		p.raw = true;
		for (int i = 0; i < n; i++, fx += step) {
			const ClanChallenge::Person &o = *people[static_cast<size_t>(i)];
			const std::string name = nameOf(o.steamId);
			PaintPlayerAvatar(p, fx, y, size, IdOf(o.steamId), name);
			if (o.going == 0) PaintVeil(p, fx, y, size, size, pal::panel, 170);
			p.Frame(fx - 2, y - 2, size + 4, size + 4, o.going == 1 ? pal::ok : pal::lineStrong);
			HoverTip(p, fx, y, size, size, st.mouseX, st.mouseY, name, Tr(o.going == 1 ? "Will attend" : "Won't attend"));
		}
		p.raw = false;
		y += size + 14;
	}
	const ClanChallenge::Person *me = c.Of(std::to_string(SteamOwnId()));
	const int half = (iw - 10) / 2;
	if (RecoverOfferedOf(st, kClanWarRoomMode)) {
		p.Button(ix, y, iw, 44, "Return to the game", kRecoverYes, 0, st.mouseX, st.mouseY, !SteamDisconnected(), true, 4);
	}
	else if (here && going.fight) {
		p.Button(ix, y, iw, 44, going.ticket.startedAt ? "Back to the game" : "Go to the battle", kRankedAct, kRkRoom, st.mouseX, st.mouseY, true, true, 4);
	}
	else if (open && !fits) Click(p, st, ix, y, iw, 44, "Prepare mods (restarts the game)", ClanArg(kClWarMods), !prep.busy, true);
	else if (open) {
		if (here && going.meReady) Quiet(p, st, ix, y, iw, 44, Tr("Not ready"), kClUnready, !v.busy);
		else Click(p, st, ix, y, iw, 44, "Ready", ClanArg(kClReady, index), !v.busy, true);
	}
	else {
		const int says = me ? me->going : -1;
		if (says == 1) Quiet(p, st, ix, y, half, 40, Tr("Confirmed"), kClClose, false);
		else Click(p, st, ix, y, half, 40, "I will attend", ClanArg(kClGoing, index), !v.busy, true);
		Quiet(p, st, ix + iw - half, y, half, 40, Tr("I can't attend"), ClanArg(kClNotGoing, index), !v.busy && says != 0);
		if (!fits && !prep.busy) {
			Link(p, st, ix, y + 48, iw, 28, Tr("Prepare mods (restarts the game)"), ClanArg(kClWarMods));
			y += 36;
		}
	}
	y += 44 + 18;
	p.Fill(x + 1, y - 1, w - 2, 1, pal::hairline);
	return y - top;
}

// The three hours the attacker offers, for the defender to pick one.
int PaintHours(Painter &p, const State &st, const ClanChallenge &c, int index, int x, int y, int w)
{
	const ClansView &v = *st.clans.view;
	const int top = y;
	const int64_t now = LeagueServerNowMs();
	for (size_t i = 0; i < c.times.size(); i++) {
		Click(p, st, x, y, w, 38, mpui_tourney_impl::WhenText(c.times[i]), ClanArg(kClPick, index | static_cast<int>(i) << 8), !v.busy && c.times[i] > now);
		y += 44;
	}
	if (v.mine.role != ClanRole::Leader) return y + 8 - top;
	Link(p, st, x, y, w, 28, Tr("Give the province up"), ClanArg(kClCede, index));
	return y + 38 - top;
}

// On the right of a clan's page: who asks to join, the challenges and, while the middle does not show them, the last battles.
int PaintNewsList(Painter &p, const State &st, const ClanPage &page, bool mine, bool battles, int x, int y, int w, int viewH)
{
	const ClansView &v = *st.clans.view;
	const int top = y, ix = x + 24, iw = w - 48;
	const bool runs = mine && v.mine.Runs();
	const auto title = [&](const char *text) {
		Heading(p, x, y, w, Tr(text));
		y += 50;
	};
	if (mine) {
		for (size_t i = 0; i < v.mine.challenges.size(); i++) {
			if (v.mine.challenges[i].on) y += PaintMeeting(p, st, page, static_cast<int>(i), x, y, w);
		}
	}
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
			// Those accepted are above, on their own.
			if (c.on) continue;
			if (!any) title("Challenges");
			any = true;
			const int eh = 48, ew = ClanEmblemWidth(eh), tx = ix + ew + 14, tw = iw - ew - 14;
			DrawClanEmblem(p, ix, y + 12, eh, c.rival.emblem);
			Body(p, 18, true);
			const int scoreW = c.done ? 56 : 0;
			RawText(p, tx, y + 12, tw - scoreW, 26, c.rival.name, pal::text);
			if (scoreW) {
				Display(p, 32);
				RawText(p, ix + iw - scoreW, y + 12, scoreW, 48, Dash(c.wins, c.losses), c.wins > c.losses ? pal::ok : c.wins < c.losses ? pal::redText : pal::text, kRight);
			}
			p.Font(3);
			const int64_t left = c.endsAt - LeagueServerNowMs();
			std::vector<std::string> under = {Tr(SizeText(c.size)), TrFmt("Best of %s", {std::to_string(c.bestOf)}), left > 0 ? ClanTimeText(left) : std::string()};
			if (c.War()) under.insert(under.begin(), Tr(WarProvinces()[c.province].name));
			if (c.done) under = {c.War() ? Tr(WarProvinces()[c.province].name) : std::string(), c.outcome.empty() && c.War() ? Tr("Nobody came") : Tr(c.wins > c.losses ? "Victory" : c.wins < c.losses ? "Defeat" : "Draw")};
			if (!PaintPiecesLine(p, tx, y + 38, tw - scoreW, 20, under, pal::caption) && !c.done && left > 0) {
				HoverTip(p, ix, y + 6, iw, 58, st.mouseX, st.mouseY, c.rival.name, ClanTimeText(left));
			}
			p.AddHit(ix, y + 6, iw, 58, kClanAct, ClanArg(kClOpen, c.rival.id));
			y += 72;
			if (!c.done) {
				const int half = (iw - 10) / 2, arg = static_cast<int>(i);
				if (c.War() && !c.sent && runs) y += PaintHours(p, st, c, arg, ix, y, iw);
				else if (!runs) {
					RawText(p, tx, y - 14, tw, 20, Tr(c.sent ? "Waiting for their answer" : "Waiting for your leader's answer"), pal::caption);
					y += 14;
				}
				else if (c.sent) {
					Quiet(p, st, ix, y, iw, 38, Tr("Take it back"), ClanArg(c.War() ? kClCede : kClBattleNo, arg), !v.busy);
					y += 52;
				}
				else {
					Click(p, st, ix, y, half, 38, "Accept", ClanArg(kClBattleYes, arg), !v.busy, true);
					Quiet(p, st, ix + iw - half, y, half, 38, Tr("Decline"), ClanArg(kClBattleNo, arg), !v.busy);
					y += 52;
				}
			}
			p.Fill(x + 1, y - 1, w - 2, 1, pal::hairline);
		}
	}
	if (battles) title("Last battles");
	if (battles && page.battles.empty()) {
		if (!page.members.empty()) {
			// All the room the column has left, when nothing goes under it.
			const int eh = std::max(300, page.seasons.empty() ? viewH - (y - top) : 0);
			PaintEmptyState(p, x, y, w, eh, Tr(kNoBattles));
			HoverTip(p, x + 1, y, w - 2, eh, st.mouseX, st.mouseY, std::string(), Tr(kWhatBattle));
			y += eh;
		}
	}
	for (size_t i = 0; battles && i < page.battles.size(); i++) {
		const ClanBattle &b = page.battles[i];
		const int eh = 42, ew = ClanEmblemWidth(eh), tx = ix + ew + 14, wonW = 84, tw = iw - ew - 14 - wonW - 8;
		// The row opens the battle, and the emblem its clan.
		const bool onClan = b.rival.id && p.Hover(ix - 8, y, ew + 16, 63, st.mouseX, st.mouseY);
		if (onClan) p.Fill(ix - 8, y, ew + 16, 63, pal::raised);
		else if (p.Hover(x + 1, y, w - 2, 63, st.mouseX, st.mouseY)) p.Fill(x + 1, y, w - 2, 63, pal::raised);
		p.Fill(x + 1, y, 3, 63, b.won ? pal::ok : pal::redText);
		DrawClanEmblem(p, ix, y + 11, eh, b.rival.emblem);
		Body(p, 18, true);
		RawText(p, tx, y + 8, tw, 26, b.rival.name.empty() ? Tr("Clan") : b.rival.name, pal::text);
		p.Font(3);
		PaintPiecesLine(p, tx, y + 34, tw, 20, {Tr(SizeText(b.size)), b.map.empty() ? std::string() : LeagueMapText(b.map)}, pal::caption);
		Caps(p, ix + iw - wonW, y + 8, wonW, 26, b.won ? "Victory" : "Defeat", b.won ? pal::ok : pal::redText, kRight, 1);
		p.Font(3);
		RawText(p, ix + iw - wonW, y + 34, wonW, 20, Ago(b.at), pal::caption, kRight);
		if (!b.counted) HoverTip(p, x + 1, y, w - 2, 63, st.mouseX, st.mouseY, Tr("Not counted"), Tr(kWhyNotCounted));
		p.AddHit(x + 1, y, w - 2, 63, kClanAct, ClanArg(kClBattle, static_cast<int>(b.id)));
		if (b.rival.id) p.AddHit(ix - 8, y, ew + 16, 63, kClanAct, ClanArg(kClOpen, b.rival.id));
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

void PaintNews(Painter &p, const State &st, const ClanPage &page, bool mine, bool battles, int x, int y, int w, int h)
{
	PaintGlassCard(p, x, y, w, h);
	PaneSpec spec;
	spec.id = kPaneClanNews;
	spec.x = x + 1;
	spec.y = y;
	spec.w = w - 2;
	spec.h = h - 1;
	spec.contentH = MeasuredHeight(p, [&] { return PaintNewsList(p, st, page, mine, battles, x, 0, w, spec.h); });
	spec.drag = &st.dropBar;
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanNews));
	PaintNewsList(p, st, page, mine, battles, x, pane.Top(), w, spec.h);
}

// The middle of the page: its tabs, or the page being written.
void PaintMiddle(Painter &p, const State &st, const ClanPage &page, bool mine, int x, int y, int w, int h)
{
	const ClansScreen &c = st.clans;
	PaintGlassCard(p, x, y, w, h);
	p.Fill(x + 1, y + 49, w - 2, 1, pal::lineStrong);
	const int top = y + 50, bodyH = h - 51;
	const int shown = ClansTabShown(c);
	const struct {
		int tab;
		const char *label;
		std::string count;
	} tabs[] = {{kTabFront, "Front page", ""}, {kTabMembers, "Members", page.Present() ? std::to_string(page.row.members) : ""}, {kTabBattles, "Battles", ""}, {kTabErrands, "Errands", ""}, {kTabLevels, "Levels", ""}, {kTabHistory, "History", ""}};
	int spacing = 2, pad = 32;
	const auto width = [&](const std::string &label) {
		p.Font(4);
		return p.CapsWidth(label, spacing) + pad;
	};
	const size_t count = std::size(tabs);
	const auto hidden = [&](int tab) { return tab == kTabErrands ? !mine : tab == kTabLevels && page.Present() && page.row.level <= 0; };
	const auto label = [&](size_t i) { return tabs[i].count.empty() ? Tr(tabs[i].label) : Tr(tabs[i].label) + "  " + tabs[i].count; };
	for (;; spacing--, pad -= 8) {
		int total = 0;
		for (size_t i = 0; i < count; i++) total += hidden(tabs[i].tab) ? 0 : width(label(i));
		if (!spacing || total + 16 <= w) break;
	}
	int tx = x + 8;
	p.raw = true;
	for (size_t i = 0; i < count; i++) {
		if (hidden(tabs[i].tab)) continue;
		const std::string text = label(i);
		const int tw = width(text);
		const bool on = tabs[i].tab == shown, hot = !on && p.Hover(tx, y, tw, 49, st.mouseX, st.mouseY);
		Caps(p, tx, y, tw, 49, text, on ? pal::redText : hot ? pal::text : pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE, spacing);
		if (on) p.Fill(tx + 6, y + 47, tw - 12, 3, pal::red);
		else p.AddHit(tx, y, tw, 49, kClanAct, ClanArg(kClTab, tabs[i].tab));
		tx += tw;
	}
	p.raw = false;
	if (shown == kTabFront) PaintFront(p, st, page, mine, x, top, w, bodyH);
	else if (shown == kTabMembers) PaintMembers(p, st, page, mine, x, top, w, bodyH);
	else if (shown == kTabBattles) PaintBattles(p, st, page, x, top, w, bodyH);
	else if (shown == kTabHistory) PaintHistory(p, st, page, x, top, w, bodyH);
	else if (PaintWaiting(p, st, page, x, top, w, bodyH)) return;
	else if (shown == kTabLevels) PaintLevels(p, st, page, x, top, w, bodyH);
	else {
		const int need = MeasuredHeight(p, [&] { return PaintErrandsList(p, st, page, x, 0, w, bodyH); });
		ScrollPane pane(p, PaneIn(st, kPaneClanErrands, x, top, w, bodyH, need), st.scrolls.Of(kPaneClanErrands));
		PaintErrandsList(p, st, page, x, pane.Top(), w, bodyH);
	}
}

}

void PaintClanPage(Painter &p, const State &st, int x, int y, int w, int h)
{
	const ClansView &v = *st.clans.view;
	const ClanPage &shown = ClansPageShown(st.clans);
	const bool mine = v.mine.clan.Present() && shown.row.id == v.mine.clan.row.id;
	const int cardW = std::min(400, std::max(290, w * 400 / 1792)), newsW = std::min(460, std::max(310, w * 460 / 1792));
	PaintGlassCard(p, x, y, cardW, h);
	if (shown.Present()) PaintClanCard(p, st, shown, x, y, cardW, h);
	// The last battles are in their tab or beside the others, never twice; with nothing beside it, the tab has the whole width.
	const bool battles = ClansTabShown(st.clans) != kTabBattles;
	const bool news = battles || !shown.seasons.empty() || (mine && (!v.mine.challenges.empty() || (v.mine.Runs() && !v.mine.requests.empty())));
	const int mx = x + cardW + kGap, midW = w - cardW - kGap - (news ? newsW + kGap : 0);
	PaintMiddle(p, st, shown, mine, mx, y, midW, h);
	if (news) PaintNews(p, st, shown, mine, battles, mx + midW + kGap, y, newsW, h);
}

void PaintClanWriting(Painter &p, const State &st, int x, int y, int w, int h)
{
	// The page as it is outside: the clan on the left, the text in the middle as wide as it is read, and the pictures at hand on the right.
	const int cardW = std::min(400, std::max(290, w * 400 / 1792)), sideW = std::min(460, std::max(310, w * 460 / 1792));
	int left = x, midW = w;
	const bool beside = midW - sideW - kGap >= 620;
	if (beside) {
		midW -= sideW + kGap;
		PaintPictures(p, st, x + w - sideW, y, sideW, h);
	}
	if (midW - cardW - kGap >= 620) {
		midW -= cardW + kGap;
		left += cardW + kGap;
		PaintGlassCard(p, x, y, cardW, h);
		PaintFace(p, st, x, y, cardW, h);
	}
	PaintGlassCard(p, left, y, midW, h);
	PaintWriting(p, st, left, y, midW, h, !beside);
}

// Over the page being written, under its button.
void PaintClanDraftEmojis(Painter &p, const State &st)
{
	RECT at = {};
	for (const Hit &h : *p.hits) {
		if (h.action == kClanAct && h.arg == kClWriteEmojis) at = h.r;
	}
	if (at.right <= at.left) return;
	const auto units = [&](LONG v, int off) { return static_cast<int>((v - off) / p.s); };
	EmojiPanelSpec spec;
	spec.x = std::max(8, std::min(st.viewW - kEmojiPanelW - 8, units(at.left, p.ox)));
	spec.y = std::min(st.viewH - kEmojiPanelH - 8, units(at.bottom, p.oy) + 8);
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	spec.scroll = st.scrolls.Of(kPaneEmojis);
	spec.bar = st.dropBar;
	spec.blankAction = kNone;
	spec.tabAction = kEmojiTab;
	spec.pickAction = kEmojiPick;
	spec.forgetAction = kEmojiForget;
	p.hits->clear();
	if (p.panes) p.panes->clear();
	p.AddHit(0, 0, st.viewW, st.viewH, kEmojiClose, 0);
	SetGestureLook(0xc4161c, static_cast<int>(GetTickCount() & 0xffffff));
	p.Fill(spec.x + 4, spec.y + 4, kEmojiPanelW, kEmojiPanelH, pal::shadow);
	PaintEmojiPanel(p, st.emojis, spec);
}

// Under its button too: a row of colours, or the pictures of the game.
void PaintClanDraftPanel(Painter &p, const State &st)
{
	const bool colours = st.clans.draft.panel == ClanPanel::Colours;
	RECT at = {};
	for (const Hit &h : *p.hits) {
		if (h.action == kClanAct && h.arg == (colours ? kClWriteColours : kClWritePictures)) at = h.r;
	}
	if (at.right <= at.left) return;
	const auto units = [&](LONG v, int off) { return static_cast<int>((v - off) / p.s); };
	const int pad = 14, cell = 44, artH = 76, artW = GameArtWidth(artH), columns = colours ? kClanHues - 1 : 8, gap = 8;
	const int cw = colours ? cell : artW, ch = colours ? cell : artH, count = colours ? kClanHues - 1 : kClanPictureCount, rows = (count + columns - 1) / columns;
	const int w = 2 * pad + columns * cw + (columns - 1) * gap, h = 2 * pad + rows * ch + (rows - 1) * gap;
	const int x = std::max(8, std::min(st.viewW - w - 8, units(at.left, p.ox))), y = std::min(st.viewH - h - 8, units(at.bottom, p.oy) + 8);
	p.hits->clear();
	if (p.panes) p.panes->clear();
	p.AddHit(0, 0, st.viewW, st.viewH, kClanAct, kClWriteClose);
	p.Fill(x + 4, y + 4, w, h, pal::shadow);
	p.Fill(x, y, w, h, pal::panel);
	p.Frame(x, y, w, h, pal::edgeHot);
	p.AddHit(x, y, w, h, kNone);
	const COLORREF clan = ClanInk(ClansPageShown(st.clans).row.emblem);
	static const char *const names[kClanHues] = {"", "Gold", "Red", "Orange", "Green", "Blue", "Purple", "The clan's"};
	for (int i = 0; i < count; i++) {
		const int cx = x + pad + i % columns * (cw + gap), cy = y + pad + i / columns * (ch + gap);
		const bool hot = p.Hover(cx, cy, cw, ch, st.mouseX, st.mouseY);
		if (colours) {
			p.Fill(cx, cy, cw, ch, ClanTextView::Ink(static_cast<ClanHue>(i + 1), clan));
			p.Frame(cx, cy, cw, ch, hot ? pal::text : pal::edge);
			p.AddHit(cx, cy, cw, ch, kClanAct, ClanArg(kClHue, i + 1));
			HoverTip(p, cx, cy, cw, ch, st.mouseX, st.mouseY, std::string(), Tr(names[i + 1]));
			continue;
		}
		DrawGameArt(p, cx, cy, ch, ClanPictureName(i));
		if (hot) p.Frame(cx - 2, cy - 2, cw + 4, ch + 4, pal::text);
		p.AddHit(cx, cy, cw, ch, kClanAct, ClanArg(kClPicture, i));
	}
}

void PaintLinkDialog(Painter &p, const State &st)
{
	const std::string &link = st.clans.link;
	Body(p, 17);
	p.raw = true;
	const int w = 640, th = std::min(160, p.Measure(w - 48 - 32, link));
	p.raw = false;
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, w, 206 + th + 28, "This link opens your browser");
	Display(p, 34);
	p.raw = true;
	p.Text(d.BodyX(), d.y + 64, d.BodyW(), 42, ClanLinkHost(link), pal::text, kLeft);
	p.Fill(d.BodyX(), d.y + 116, d.BodyW(), th + 28, pal::well);
	Body(p, 17);
	p.TextWrapped(d.BodyX() + 16, d.y + 130, d.BodyW() - 32, th + 4, link, pal::body);
	p.raw = false;
	DialogButtons(p, d, {{"Open it", kClanAct, kClLinkOpen, true}, {"Copy", kClanAct, kClLinkCopy}, {"Cancel", kClanAct, kClClose}}, st.mouseX, st.mouseY);
}

void PaintDropDialog(Painter &p, const State &st)
{
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 520, 190, "The changes are not saved", pal::redText);
	DialogText(p, d, 72, "What you have changed in the clan will be lost.", pal::body);
	DialogButtons(p, d, {{"Go on editing", kClanAct, kClClose, true}, {"Leave it", kClanAct, kClEditDrop}}, st.mouseX, st.mouseY);
}

}
