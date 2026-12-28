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
#include "core/clans.h"
#include "core/clanwar.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/leagueclient_clans.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/clanemblemart.h"
#include "ui/clanframeart.h"
#include "ui/gameart.h"
#include "ui/hovertip.h"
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
const int kHeadH = 50, kErrandH = 60, kStripH = 54, kSeekH = 66, kFace = 34;

// The parts that give way: how tall the emblem and the map are (0 for none, where it would push the rest out of sight), whether the
// clan's numbers show, which its row of the ladder has as well, and its place in the war when a battle of it is coming.
struct SideRoom {
	int emblem = 124, map = 0;
	bool numbers = true, standing = true;
	// The most clans looking for people.
	size_t seeking = 3;
};

// A part that opens something: lit under the mouse, whole.
void Opens(Painter &p, const State &st, int x, int y, int w, int h, int arg)
{
	if (p.Hover(x + 1, y, w - 2, h, st.mouseX, st.mouseY)) p.Fill(x + 1, y, w - 2, h, pal::raised);
	p.AddHit(x + 1, y, w - 2, h, kClanAct, arg);
}

// Who is in the clan, those of the player's friends who are playing with a dot.
void PaintFaces(Painter &p, const State &st, const ClanPage &page, int x, int y, int w)
{
	const std::vector<SteamFriendInfo> friends = SteamFriendsInfo();
	const int step = kFace + 6, count = static_cast<int>(page.members.size()), fit = std::max(1, (w + 6) / step), shown = count > fit ? fit - 1 : count;
	for (int i = 0; i < shown; i++) {
		const ClanMember &m = page.members[static_cast<size_t>(i)];
		const uint64_t id = IdOf(m.steamId);
		const std::string name = m.name.empty() ? Tr("Player") : m.name;
		const int fx = x + i * step;
		PaintPlayerAvatar(p, fx, y, kFace, id, name);
		const auto who = std::find_if(friends.begin(), friends.end(), [&](const SteamFriendInfo &f) { return f.id == id; });
		if (who != friends.end() && who->presence != FriendPresence::Offline) {
			p.Ellipse(fx + kFace - 9, y + kFace - 9, 12, 12, pal::panel);
			p.Ellipse(fx + kFace - 7, y + kFace - 7, 8, 8, PresenceLookOf(who->presence).dot);
		}
		p.AddHit(fx, y, kFace, kFace, kClanAct, ClanArg(kClPlayer, i));
		p.raw = true;
		HoverTip(p, fx, y, kFace, kFace, st.mouseX, st.mouseY, std::string(), name);
		p.raw = false;
	}
	if (shown == count) return;
	Body(p, 16, true);
	RawText(p, x + shown * step, y, kFace, kFace, "+" + std::to_string(count - shown), pal::textDim, kMiddle);
}

int PaintOwn(Painter &p, const State &st, int x, int y, int w, const SideRoom &room)
{
	const int eh = room.emblem;
	const ClansView &v = *st.clans.view;
	const ClanPage &page = v.mine.clan;
	const bool known = page.Present();
	const ClanMark own = OwnClan(v);
	const bool framed = known && page.row.frame != ClanFrame::None;
	const int top = y, fh = eh + 26, ew = framed ? ClanFramedWidth(fh) : ClanEmblemWidth(eh), tx = x + 22 + ew + 18, tw = x + w - 22 - tx;
	const int headH = eh + 32;
	ClanRow worn = page.row;
	worn.emblem = own.emblem;
	DrawClanBehind(p, x + 1, y + 1, w - 2, headH - 1, worn, true);
	p.AddHit(x + 1, y + 1, w - 2, headH, kClanAct, kClMine);
	const bool hot = p.Hover(x + 1, y + 1, w - 2, headH, st.mouseX, st.mouseY);
	DrawClanGlow(p, x + 22 + ew / 2, y + 16 + eh / 2, eh * 3 / 5);
	if (framed) DrawClanFramed(p, x + 22, y + 3, fh, ClanDressed(worn), page.row.frame, page.row.level);
	else DrawClanEmblem(p, x + 22, y + 16, eh, ClanDressed(worn));
	const bool levels = known && page.row.level > 0;
	int ty = y + 16 + (eh - (levels ? 116 : 68)) / 2;
	BigName(p, tx, ty, tw, 42, own.name, 36, kLeft, ClanInkOf(worn.ink));
	if (hot) p.Fill(tx, ty + 42, std::min(tw, 40), 2, pal::red);
	p.Font(1);
	RawText(p, tx, ty + 44, tw, 24, "[" + own.tag + "]", pal::caption);
	if (levels) PaintClanLevel(p, st, page, tx, ty + 80, tw);
	y += headH;
	if (!known) return y - top;
	const ClanRow &r = page.row;
	const struct {
		std::string value;
		const char *label;
	} stats[] = {{r.place ? std::to_string(r.place) : "\xE2\x80\x93", "Place"}, {r.points ? Thousands(r.points) : "\xE2\x80\x93", "Glory"}, {Dash(r.wins, r.losses), "Battles"}};
	p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	for (int i = 0; i < 3 && room.numbers; i++) {
		const int sw = (w - 2) / 3, sx = x + 1 + i * sw;
		if (i) p.Fill(sx, y, 1, 62, pal::hairline);
		Display(p, 28);
		RawText(p, sx + 4, y + 6, sw - 8, 32, stats[i].value, pal::text, kMiddle);
		Caps(p, sx + 4, y + 37, sw - 8, 18, stats[i].label, pal::caption, kMiddle, 1);
	}
	if (room.numbers) y += 62;
	p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	PaintFaces(p, st, page, x + 22, y + 11, w - 44);
	return y + kFace + 22 - top;
}

int PaintErrands(Painter &p, const State &st, int x, int y, int w)
{
	const ClanErrands &all = st.clans.view->mine.errands;
	if (all.list.empty()) return 0;
	const int64_t left = all.endsAt - LeagueServerNowMs();
	const int top = y, bodyH = static_cast<int>(all.list.size()) * kErrandH + 8;
	p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	Opens(p, st, x, y + kHeadH, w, bodyH, kClErrands);
	Heading(p, x, y, w, Tr("Errands"), left > 0 ? TrFmt("%s left", {ClanTimeText(left)}) : std::string());
	y += kHeadH + 4;
	for (const ClanErrand &e : all.list) {
		const int tx = x + 22 + 54, right = x + w - 22, bw = right - tx;
		DrawGameArt(p, x + 22, y + 7, 46, ClanErrandArt(e.kind));
		Body(p, 16, true);
		p.raw = true;
		const std::string count = std::to_string(e.progress) + " / " + std::to_string(e.target);
		const int cw = e.done ? 24 : p.TextWidth(count) + 4;
		if (!e.done) p.Text(right - cw, y + 7, cw, 26, count, pal::textDim, kRight);
		else PaintStrokes(p, right - 22, y + 8, 22, {{4, 13, 10, 19}, {10, 19, 21, 7}}, 3, pal::ok);
		const std::string asked = TrFmt(ClanErrandText(e.kind, e.target), {std::to_string(e.target)});
		p.Text(tx, y + 7, bw - cw - 8, 26, asked, pal::text, kLeft);
		if (p.TextWidth(asked) > bw - cw - 8) HoverTip(p, x + 22, y, right - x - 22, kErrandH, st.mouseX, st.mouseY, std::string(), asked);
		p.raw = false;
		p.Fill(tx, y + 40, bw, 8, pal::shadow);
		p.Fill(tx, y + 40, e.target > 0 ? static_cast<int>(static_cast<int64_t>(bw) * std::min(e.progress, e.target) / e.target) : 0, 8, e.done ? pal::ok : pal::red);
		y += kErrandH;
	}
	return y + 4 - top;
}

// The next battle of the clan's war with its hour picked, if there is one.
const ClanChallenge *NextBattle(const ClanMine &mine)
{
	const ClanChallenge *next = nullptr;
	for (const ClanChallenge &c : mine.challenges) {
		if (c.War() && c.province < kProvinces && c.on && !c.done && c.playAt && (!next || c.playAt < next->playAt)) next = &c;
	}
	return next;
}

// The player's clan in the war, or whoever is ahead.
void PaintStanding(Painter &p, const State &st, int x, int y, int w)
{
	const ClansView &v = *st.clans.view;
	const ClanWar &war = v.war;
	const int ix = x + 22, right = x + w - 22, own = v.mine.clan.row.id;
	size_t place = 0;
	for (size_t i = 0; i < war.clans.size(); i++) {
		if (own && war.clans[i].id == own) place = i;
	}
	int edge = right;
	if (own) {
		const std::string n = std::to_string(v.mine.war.standards);
		Display(p, 26);
		p.raw = true;
		const int nw = p.TextWidth(n) + 4;
		p.Text(right - nw, y, nw, kStripH, n, v.mine.war.standards ? pal::text : pal::disabled, kRight);
		p.raw = false;
		DrawGameArt(p, right - nw - 32, y + (kStripH - 32) / 2, 32, "standard", v.mine.war.standards ? GameArtLook::Cut : GameArtLook::CutFaded);
		HoverTip(p, right - nw - 36, y + 6, nw + 38, kStripH - 12, st.mouseX, st.mouseY, Tr("Standards"), Tr("What a clan moves with: one for each province it takes or attacks. Each errand of the week gives one."));
		edge = right - nw - 48;
	}
	if (war.clans.empty()) {
		p.Font(0);
		RawText(p, ix, y, edge - ix, kStripH, Tr("The whole map is free."), pal::textDim);
	}
	else {
		const WarClan &k = war.clans[place];
		Display(p, 26);
		RawText(p, ix, y, 26, kStripH, std::to_string(place + 1), place ? pal::textDim : kGold);
		DrawClanEmblem(p, ix + 30, y + 8, 38, k.emblem);
		const int tx = ix + 30 + ClanEmblemWidth(38) + 12;
		Body(p, 17, true);
		RawText(p, tx, y + 6, edge - tx, 22, k.name, pal::text);
		p.Font(3);
		RawText(p, tx, y + 28, edge - tx, 20, Thousands(k.points) + " " + Tr("points") + " \xC2\xB7 " + (k.provinces == 1 ? Tr("1 province") : TrFmt("%s provinces", {std::to_string(k.provinces)})), pal::caption);
	}
}

int PaintWar(Painter &p, const State &st, int x, int y, int w, const SideRoom &room)
{
	const int mapH = room.map;
	const ClansView &v = *st.clans.view;
	if (v.warMissing) return 0;
	const ClanWar &war = v.war;
	const int64_t now = LeagueServerNowMs();
	const int top = y;
	const bool live = v.warLoaded && war.id;
	p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	Opens(p, st, x, y + kHeadH, w, mapH + (v.warLoaded ? kStripH : 0), kClWar);
	Heading(p, x, y, w, Tr("The war"), live && war.endsAt > now ? TrFmt("%s left", {ClanTimeText(war.endsAt - now)}) : std::string());
	y += kHeadH;
	if (mapH) {
		ProvinceMapSpec spec;
		spec.x = x + 1;
		spec.y = y;
		spec.w = w - 2;
		spec.h = mapH;
		const std::vector<uint32_t> colours = WarColours(war.clans);
		for (int i = 0; i < kProvinces && live; i++) {
			const WarClan *owner = war.Clan(war.held[i].clan);
			if (owner) spec.looks[i] = {owner->id, colours[static_cast<size_t>(owner - war.clans.data())]};
		}
		PaintProvinceMap(p, spec);
		if (live) {
			// Where it is being fought.
			const ProvinceMapPlace at = ProvinceMapIn(spec.x, spec.y, spec.w, spec.h);
			for (const WarAttack &a : war.attacks) {
				if (a.province < 0 || a.province >= kProvinces) continue;
				const WarProvince &k = WarProvinces()[static_cast<size_t>(a.province)];
				const int cx = std::max(x + 14, std::min(x + w - 14, at.X(k.x))), cy = std::max(y + 13, std::min(y + mapH - 13, at.Y(k.y)));
				DrawGameArtAt(p, cx, cy, 24, "battle", GameArtLook::CoinBad);
			}
		}
		y += mapH;
	}
	if (!v.warLoaded) return y - top;
	const int ix = x + 22, right = x + w - 22;
	p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	if (!live) {
		const std::string when = war.nextAt > now ? mpui_tourney_impl::LongDayText(war.nextAt) : std::string();
		BigName(p, ix, y, right - ix, kStripH, when.empty() ? Tr("It starts soon") : TrFmt("It starts on %s", {when}), 28, kMiddle);
		return y + kStripH - top;
	}
	const ClanChallenge *next = NextBattle(v.mine);
	if (room.standing || !next) {
		PaintStanding(p, st, x, y, w);
		y += kStripH;
	}
	if (next) {
		p.Fill(x + 1, y, w - 2, 1, pal::hairline);
		Opens(p, st, x, y + 1, w, kStripH - 1, kClMine);
		DrawGameArtAt(p, ix + 18, y + kStripH / 2, 36, "battle", GameArtLook::CoinBad);
		Body(p, 17, true);
		RawText(p, ix + 48, y + 6, right - ix - 48, 22, Tr(WarProvinces()[static_cast<size_t>(next->province)].name) + std::string(" \xC2\xB7 ") + next->rival.name, pal::text);
		p.Font(3);
		RawText(p, ix + 48, y + 28, right - ix - 48, 20, mpui_tourney_impl::WhenText(next->playAt), pal::caption);
		y += kStripH;
	}
	return y - top;
}

int PaintInvites(Painter &p, const State &st, int x, int y, int w)
{
	const ClansView &v = *st.clans.view;
	const std::vector<ClanInvite> &invites = v.mine.invites;
	if (invites.empty()) return 0;
	const int top = y, ix = x + 24, iw = w - 48, half = (iw - 10) / 2;
	Heading(p, x, y, w, Tr("Invitations"));
	y += kHeadH;
	for (const ClanInvite &i : invites) {
		const int eh = 58, ew = ClanEmblemWidth(eh), tx = ix + ew + 14;
		DrawClanEmblem(p, ix, y + 14, eh, i.clan.emblem);
		Body(p, 19, true);
		RawText(p, tx, y + 16, iw - ew - 14, 26, i.clan.name, pal::text);
		p.Font(3);
		RawText(p, tx, y + 44, iw - ew - 14, 22, "[" + i.clan.tag + "]  \xC2\xB7  " + (i.members == 1 ? Tr("1 player") : TrFmt("%s players", {std::to_string(i.members)})), pal::caption);
		p.AddHit(ix, y + 12, iw, 62, kClanAct, ClanArg(kClOpen, i.clan.id));
		Click(p, st, ix, y + 84, half, 40, "Accept", ClanArg(kClAccept, i.clan.id), !v.busy, true);
		Quiet(p, st, ix + iw - half, y + 84, half, 40, "Decline", ClanArg(kClDecline, i.clan.id), !v.busy);
		y += 140;
		p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	}
	return y - top;
}

// Three emblems by lot, others each time the screen opens, for what can be made of one.
int PaintFound(Painter &p, const State &st, int x, int y, int w, int mid)
{
	const ClansView &v = *st.clans.view;
	static const uint32_t seed = GetTickCount();
	const int top = y, ix = x + 24, iw = w - 48, side = mid * 3 / 4, cx = x + w / 2, midW = ClanEmblemWidth(mid), sideW = ClanEmblemWidth(side);
	y += 24;
	DrawClanGlow(p, cx, y + mid / 2, mid * 14 / 15);
	DrawClanEmblem(p, cx - midW / 2 - sideW + 22, y + mid / 6, side, ClanEmblemCode(RandomClanEmblem(seed + 1)));
	DrawClanEmblem(p, cx + midW / 2 - 22, y + mid / 6, side, ClanEmblemCode(RandomClanEmblem(seed + 2)));
	DrawClanEmblem(p, cx - midW / 2, y, mid, ClanEmblemCode(RandomClanEmblem(seed)));
	y += mid + 14;
	BigName(p, ix, y, iw, 44, Tr("Your own clan"), 38, kMiddle);
	y += 54;
	Click(p, st, ix, y, iw, 48, "Found a clan", kClFound, v.mineLoaded && !v.busy, true);
	return y + 48 + 22 - top;
}

// Clans with room that take people in: the open ones first, and of two alike the one with more who play.
std::vector<const ClanRow *> SeekingClans(const ClansView &v, size_t most)
{
	std::vector<const ClanRow *> rows;
	// A search leaves only what it found.
	if (!v.query.empty()) return rows;
	for (const ClanRow &r : v.board.rows) {
		if (r.join != ClanJoin::Invite && r.members < kClanMembers) rows.push_back(&r);
	}
	std::stable_sort(rows.begin(), rows.end(), [](const ClanRow *a, const ClanRow *b) {
		if ((a->join == ClanJoin::Open) != (b->join == ClanJoin::Open)) return a->join == ClanJoin::Open;
		return a->active > b->active;
	});
	if (rows.size() > most) rows.resize(most);
	return rows;
}

int PaintSeeking(Painter &p, const State &st, int x, int y, int w, size_t most)
{
	const ClansView &v = *st.clans.view;
	const std::vector<const ClanRow *> rows = SeekingClans(v, most);
	if (rows.empty() || !v.mineLoaded) return 0;
	const int top = y;
	p.Fill(x + 1, y, w - 2, 1, pal::hairline);
	Heading(p, x, y, w, Tr("Clans looking for people"));
	y += kHeadH;
	int bw = 0;
	for (const ClanRow *r : rows) bw = std::max(bw, LabelWidth(p, OfferOf(v, *r).label, 90, 28));
	bw = std::min(bw, w / 2 - 20);
	for (const ClanRow *r : rows) {
		const int eh = 46, tx = x + 22 + ClanEmblemWidth(eh) + 12, right = x + w - 22 - bw;
		Opens(p, st, x, y, w, kSeekH, ClanArg(kClOpen, r->id));
		DrawClanEmblem(p, x + 22, y + (kSeekH - eh) / 2, eh, r->emblem);
		Body(p, 17, true);
		RawText(p, tx, y + 11, right - 10 - tx, 24, r->name, pal::text);
		p.Font(3);
		RawText(p, tx, y + 35, right - 10 - tx, 20, std::to_string(r->members) + " / " + std::to_string(kClanMembers), pal::caption);
		const Offer o = OfferOf(v, *r);
		Click(p, st, right, y + (kSeekH - 36) / 2, bw, 36, o.label, o.arg, o.arg >= 0 && !v.busy);
		p.Fill(x + 1, y + kSeekH - 1, w - 2, 1, pal::hairline);
		y += kSeekH;
	}
	return y - top;
}

int PaintColumn(Painter &p, const State &st, int x, int y, int w, const SideRoom &room)
{
	const LeagueLinkActions actions = {kLeagueLink, kLeagueOpen, kLeagueCancel, kLeagueUnlink};
	const ClansView &v = *st.clans.view;
	const int top = y;
	if (!LeagueLinked()) y += PaintLeagueAccount(p, x + 24, y + 20, w - 48, actions, st.mouseX, st.mouseY) + 40;
	else if (OwnClanUnknown(v)) {
		PaintSkeletonRows(p, x + 1, y + 16, w - 2, kErrandH, 4, {{x + 22, 46}, {x + 82, w - 160}});
		y += 4 * kErrandH + 32;
	}
	else if (OwnClan(v).Shown()) {
		y += PaintOwn(p, st, x, y, w, room);
		y += PaintErrands(p, st, x, y, w);
	}
	else {
		y += PaintInvites(p, st, x, y, w);
		y += PaintFound(p, st, x, y, w, std::min(room.emblem, w * 9 / 20));
		y += PaintSeeking(p, st, x, y, w, room.seeking);
	}
	return y + PaintWar(p, st, x, y, w, room) - top;
}

}

void PaintClanSide(Painter &p, const State &st, int x, int y, int w, int h)
{
	const auto tall = [&](const SideRoom &room) { return MeasuredHeight(p, [&] { return PaintColumn(p, st, x, 0, w, room); }); };
	// The whole map if it fits, a little of its edges less if not, and none before its middle is lost.
	const int whole = (w - 2) * kWarMapH / kWarMapW, least = whole * 3 / 5, inner = h - 2;
	SideRoom room;
	int bare = tall(room);
	for (bool *gives : {&room.numbers, &room.standing}) {
		if (inner - bare >= least) break;
		*gives = false;
		bare = tall(room);
	}
	while (bare > inner && room.seeking) {
		room.seeking--;
		bare = tall(room);
	}
	if (!st.clans.view->warMissing && inner - bare >= least) room.map = std::min(whole, inner - bare);
	if (!room.map) {
		// Nothing was won by hiding them.
		SideRoom all = room;
		all.numbers = all.standing = true;
		const int full = tall(all);
		if (full <= inner) room = all, bare = full;
	}
	room.emblem += std::max(0, std::min(OwnClan(*st.clans.view).Shown() ? 40 : 76, inner - bare - room.map));
	const int need = tall(room), cardH = std::min(h, need + 2);
	PaintGlassCard(p, x, y, w, cardH);
	PaneSpec spec;
	spec.id = kPaneClanSide;
	spec.x = x + 1;
	spec.y = y + 1;
	spec.w = w - 2;
	spec.h = cardH - 2;
	spec.contentH = need;
	spec.drag = &st.dropBar;
	spec.mx = st.mouseX;
	spec.my = st.mouseY;
	ScrollPane pane(p, spec, st.scrolls.Of(kPaneClanSide));
	PaintColumn(p, st, x, pane.Top(), w, room);
	p.Frame(x, y, w, cardH, pal::hairline);
}

}
