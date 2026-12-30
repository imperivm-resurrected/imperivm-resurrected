// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "ui/mpui_clans.h"
#include "core/clanemblem_data.h"
#include "core/clantext.h"
#include "i18n/tr.h"
#include "mods/modsleague.h"
#include "net/leagueclient.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/clanemblemart.h"
#include "ui/colorwheel.h"
#include "ui/emojipanel.h"
#include "ui/gamepage.h"
#include "ui/leaguemodsprep.h"
#include "ui/modui.h"
#include "ui/mpui_clan_page.h"
#include "ui/mpui_internal.h"
#include "ui/tableview.h"
#include "ui/profileui.h"
#include "ui/provincemap.h"

using namespace mpui_impl;

namespace mpui_impl {
namespace {

const DWORD kSearchRestMs = 450;
const char *const kReasons[] = {"name", "emblem", "other"};

ClansScreen &Screen() { return g_s.clans; }

const ClanMine &Mine() { return Screen().view->mine; }

void Close()
{
	ClansScreen &c = Screen();
	c.dialog = kClanNoDialog;
	c.friendSearch.clear();
	if (g_s.focus == kClanFriendField) g_s.focus = kNoField;
}

// Sends what the player asked; a dialog open stays until it is answered.
void Ask(const ClanAsk &a) { ClanDo(a); }

ClanAsk OfClan(ClanOp op, int id, const std::string &name)
{
	ClanAsk a;
	a.op = op;
	a.id = id;
	a.about = name;
	return a;
}

std::string ClanName(int id)
{
	const ClansView &v = *Screen().view;
	if (v.page.row.id == id) return v.page.row.name;
	for (const ClanRow &r : v.board.rows) {
		if (r.id == id) return r.name;
	}
	for (const ClanInvite &i : v.mine.invites) {
		if (i.clan.id == id) return i.clan.name;
	}
	return std::string();
}

ClanAsk OfPlayer(ClanOp op, const std::string &id, const std::string &name)
{
	ClanAsk a;
	a.op = op;
	a.steamId = id;
	a.about = name;
	return a;
}

void AskFirst(const ClanAsk &a)
{
	Screen().ask = a;
	Screen().dialog = kClanAskDialog;
}

void ShowHalf(bool front)
{
	ClansScreen &c = Screen();
	c.front = front;
	c.wheel = -1;
	c.draft.panel = ClanPanel::None;
	if (front) {
		FocusField(kClanAboutField);
		g_s.edit = EditState();
	}
	else g_s.focus = kNoField;
}

void Edit(bool founding)
{
	ClansScreen &c = Screen();
	const ClanPage &mine = Mine().clan;
	c.editing = true;
	c.founding = founding;
	c.wheel = -1;
	c.drag = -1;
	c.seed = GetTickCount();
	ClanEmblem e;
	if (founding || !ParseClanEmblem(mine.row.emblem, e)) e = RandomClanEmblem(c.seed);
	c.ed.Begin(e);
	c.name = founding ? std::string() : mine.row.name;
	c.tag = founding ? std::string() : mine.row.tag;
	c.join = founding ? ClanJoin::Request : mine.row.join;
	c.defence = founding ? -1 : Mine().defence;
	c.page = 0;
	c.saving = false;
	if (!founding) ClanWriteBegin();
	// An officer only has the page to change.
	ShowHalf(!founding && Mine().role != ClanRole::Leader);
}

void StopEditing()
{
	ClansScreen &c = Screen();
	c.editing = c.saving = false;
	c.wheel = -1;
	c.draft = ClanDraft();
	g_s.focus = kNoField;
}

void Save()
{
	ClansScreen &c = Screen();
	const ClanPage &mine = Mine().clan;
	if (!c.founding) {
		if (c.view->busy || !ClansDataGood(c)) return;
		if (!ClanWriteFits()) {
			if (!c.front) ShowHalf(true);
			return;
		}
		if (!ClansDataChanged(c)) {
			if (ClansFrontChanged(c)) ClanWriteSend();
			else StopEditing();
			return;
		}
		c.saving = true;
	}
	ClanAsk a;
	a.op = c.founding ? ClanOp::Found : ClanOp::Change;
	a.join = c.join;
	if (!c.founding && c.defence != Mine().defence) a.defence = c.defence;
	const std::string code = ClanEmblemCode(c.ed.emblem);
	if (c.founding || c.name != mine.row.name) a.name = c.name;
	if (c.founding || c.tag != mine.row.tag) a.tag = c.tag;
	if (c.founding || code != mine.row.emblem) a.emblem = code;
	Ask(a);
}

void SetColor(int which, uint32_t rgb)
{
	ClansScreen &c = Screen();
	ClanEmblem &e = c.ed.emblem;
	if (which == kClanA) e.a = rgb;
	else if (which == kClanB) e.b = rgb;
	else if (which == kClanRim) e.rim = rgb;
	else if (ClanLayer *l = c.ed.Selected()) l->ink = rgb;
}

// The colour typed, once it is one.
void ApplyHex()
{
	ClansScreen &c = Screen();
	uint32_t rgb = 0;
	if (c.wheel < 0 || !ClanHexColour(c.hex, rgb) || ClansColorOf(c, c.wheel) == rgb) return;
	c.ed.Keep();
	SetColor(c.wheel, rgb);
}

void PickSymbol(int symbol)
{
	ClansScreen &c = Screen();
	if (ClanLayer *l = c.ed.Selected()) {
		if (l->symbol == symbol) return;
		c.ed.Keep();
		l->symbol = symbol;
	}
	else c.ed.Add(symbol, ClansColorOf(c, kClanInk));
}

// The part of a bar the mouse is at, 0 to 1.
double BarPart(const RECT &r, int x)
{
	const double w = std::max(1L, r.right - r.left - 1);
	return std::max(0.0, std::min(1.0, (x - r.left) / w));
}

bool ClanBar(int click) { return click == kClWideBar || click == kClHighBar || click == kClTurnBar || click == kClOpacityBar; }

// A point of the stage in the units of the emblem's box, which is as tall and in its middle.
ClanSpot InBox(const RECT &stage, POINT at)
{
	const double unit = kClanBoxH / static_cast<double>(std::max(1L, stage.bottom - stage.top));
	return {(at.x - (stage.left + stage.right) / 2.0) * unit + kClanBoxW / 2.0, (at.y - stage.top) * unit};
}

void DragTo(POINT at)
{
	ClansScreen &c = Screen();
	const RECT &r = c.dragRect;
	const ClanLayer *l = c.ed.Selected();
	if (c.drag == kClStage) {
		if (!l) return;
		if (!c.dragMoved && std::abs(at.x - c.dragFrom.x) + std::abs(at.y - c.dragFrom.y) < 4) return;
		if (!c.dragMoved) c.ed.Keep();
		c.dragMoved = true;
		const double unit = kClanBoxH / static_cast<double>(std::max(1L, r.bottom - r.top));
		// The middle catches the layer that passes near it.
		const auto snap = [](double v) { return std::fabs(v) < 1.6 ? 0.0 : v; };
		c.ed.Place(snap(c.dragLayer.x + (at.x - c.dragFrom.x) * unit), snap(c.dragLayer.y + (at.y - c.dragFrom.y) * unit));
		return;
	}
	if (c.drag == kClHandle) {
		if (!l || (!c.dragMoved && at.x == c.dragFrom.x && at.y == c.dragFrom.y)) return;
		if (!c.dragMoved) c.ed.Keep();
		c.dragMoved = true;
		const ClanSpot from = InBox(r, c.dragFrom), to = InBox(r, at);
		c.ed.Pull(c.handle, c.dragLayer, from.x, from.y, to.x, to.y);
		return;
	}
	if (c.drag == kClWheel || c.drag == kClStrip) {
		if (!c.dragMoved) c.ed.Keep();
		c.dragMoved = true;
		SetColor(c.wheel, colorwheel::Pick(c.drag == kClStrip, r, at.x, at.y, ClansColorOf(c, c.wheel)));
		return;
	}
	if (!l) return;
	if (!c.dragMoved) c.ed.Keep();
	c.dragMoved = true;
	const double part = BarPart(r, at.x);
	const double size = kClanMinSize + part * part * (kClanMaxSize - kClanMinSize);
	if (c.drag == kClWideBar) c.ed.Stretch(size, l->high);
	else if (c.drag == kClHighBar) c.ed.Stretch(l->wide, size);
	else if (c.drag == kClOpacityBar) c.ed.Opacity(kClanMinOpacity + part * (100 - kClanMinOpacity));
	else {
		const double turn = -kClanMaxTurn + part * 2 * kClanMaxTurn;
		c.ed.Turn(std::fabs(turn) < 5 ? 0 : turn);
	}
}

}

bool ClansDataChanged(const ClansScreen &c)
{
	const ClanRow &row = c.view->mine.clan.row;
	return c.view->mine.role == ClanRole::Leader && (c.name != row.name || c.tag != row.tag || c.join != row.join || c.defence != c.view->mine.defence || ClanEmblemCode(c.ed.emblem) != row.emblem);
}

bool ClansFrontChanged(const ClansScreen &c) { return c.draft.text != c.view->mine.clan.about; }
bool ClansDataGood(const ClansScreen &c) { return ClanNameOk(c.name) && ClanTagOk(c.tag); }

uint32_t ClansColorOf(const ClansScreen &c, int which)
{
	const ClanEmblem &e = c.ed.emblem;
	if (which == kClanA) return e.a;
	if (which == kClanB) return e.b;
	if (which == kClanRim) return e.rim;
	return c.ed.selected >= 0 && c.ed.selected < static_cast<int>(e.layers.size()) ? e.layers[c.ed.selected].ink : ClanContrast(0xf1eee8, e.a) > 3 ? 0xf1eee8 : 0x171514;
}

double ClanSizePart(int size) { return std::sqrt((size - kClanMinSize) / static_cast<double>(kClanMaxSize - kClanMinSize)); }

const ClanPage &ClansPageShown(const ClansScreen &c)
{
	const ClansView &v = *c.view;
	return c.page && c.page != v.mine.clan.row.id ? v.page : v.mine.clan;
}

ClanRow ClansRowOf(const ClansScreen &screen, int id)
{
	ClanRow found;
	found.id = id;
	if (!screen.view) return found;
	const ClansView &v = *screen.view;
	if (v.mine.clan.row.id == id) return v.mine.clan.row;
	if (v.page.row.id == id) return v.page.row;
	for (const ClanRow &r : v.board.rows) {
		if (r.id == id) return r;
	}
	const auto take = [&](const ClanMark &m) {
		if (m.id == id && !found.Shown()) static_cast<ClanMark &>(found) = m;
	};
	for (const WarClan &k : v.war.clans) take(k);
	for (const ClanChallenge &c : v.mine.challenges) take(c.rival);
	for (const ClanBattle &b : ClansPageShown(screen).battles) take(b.rival);
	for (const OnlineMember &m : g_s.room.members) take(PlayerClanOf(m.id));
	return found;
}

int ClansTabShown(const ClansScreen &c)
{
	const ClansView &v = *c.view;
	const ClanPage &page = ClansPageShown(c);
	const bool mine = v.mine.clan.Present() && page.row.id == v.mine.clan.row.id;
	if (c.tab == kTabErrands && !mine) return kTabFront;
	if (c.tab >= 0) return c.tab;
	return page.Present() && page.about.empty() && !(mine && v.mine.Runs()) ? kTabMembers : kTabFront;
}

bool ClanWears(const ClanRow &r, int level)
{
	if (level == kClanWarPrize) return r.frame == ClanFrame::Conqueror;
	const ClanPrize &prize = ClanPrizeOf(level);
	switch (prize.look) {
	case ClanLook::Backdrop: return r.backdrop == level;
	case ClanLook::Ink: return r.ink == level;
	case ClanLook::Metal: return r.metal == level;
	default: return r.frame == ClanFrameFrom(prize.id);
	}
}

ClanPanel ClansPanel(const State &st)
{
	const bool shown = st.view == kViewClans && (!st.room.id || RoomAway(st)) && st.clans.Writing() && !st.clans.dialog;
	return shown ? st.clans.draft.panel : ClanPanel::None;
}

bool ClansEmojis(const State &st) { return ClansPanel(st) == ClanPanel::Emojis; }

bool ClansKeepsField(int arg)
{
	const int click = arg & 0xff;
	return click == kClInvite || click == kClTool || click == kClWriteEmojis || click == kClSave || click == kClText || click == kClWriteColours || click == kClWritePictures || click == kClWriteClose || click == kClHue || click == kClPicture || click == kClTemplate;
}

void ClansFrame()
{
	ClansScreen &c = Screen();
	// The answers first: what they changed is then in the view.
	const std::vector<ClanAnswer> answers = ClanTakeAnswers();
	c.view = ClansState();
	if (g_s.setupDialog == kSetupOpenClan) {
		ClansWatched card;
		card.page = c.card.id;
		ClansWatch(card);
	}
	c.view = ClansState();
	const bool shown = g_s.open && g_s.view == kViewClans && (!g_s.room.id || RoomAway(g_s));
	if (!shown) {
		c.trying = 0;
		return;
	}
	if (c.searchAt && GetTickCount() - c.searchAt >= kSearchRestMs) {
		c.searchAt = 0;
		g_s.pages[kPagesClans] = 0;
		ClansSearch(c.search);
	}
	const bool in = Mine().clan.Present();
	if (c.view->mineLoaded && c.editing && !c.founding && (!in || !c.view->mine.Runs())) StopEditing();
	for (const ClanAnswer &a : answers) {
		const bool saving = a.op == ClanOp::Change && std::exchange(c.saving, false);
		if (!a.ok) continue;
		if (saving && c.editing && ClansFrontChanged(c)) ClanWriteSend();
		else if (a.op == ClanOp::Found || a.op == ClanOp::Change || a.op == ClanOp::Write) {
			if (c.editing && c.front) c.tab = kTabFront;
			if (c.editing) StopEditing();
		}
		if (a.op == ClanOp::Found || a.op == ClanOp::Join || a.op == ClanOp::Accept) {
			// Whoever is now in a clan sees it.
			if (in) {
				c.page = 0;
				c.ladder = false;
				c.tab = -1;
			}
		}
		// Inviting several friends keeps their list open.
		if (a.op != ClanOp::Invite) Close();
	}
	const int page = c.page && c.page != Mine().clan.row.id ? c.page : 0;
	if (page || c.ladder || c.war || c.editing || ClansTabShown(c) != kTabLevels) c.trying = 0;
	const bool war = !c.editing && !page && c.war, ladder = !c.editing && !page && !war && (c.ladder || !in);
	ClansWatched watched;
	watched.board = ladder;
	// Beside the ladder there is a small map of it.
	watched.war = war || ladder;
	watched.page = page;
	watched.campaign = war ? c.past : 0;
	if (!ladder && !war && !c.editing && ClansTabShown(c) == kTabHistory) watched.history = page ? page : Mine().clan.row.id;
	ClansWatch(watched);
	c.view = ClansState();
	ClanTextFrame();
	if (!ladder || !c.view->boardLoaded) return;
	const TablePages pages = ClanLadderPagesFor(g_s);
	int &rowsPage = g_s.pages[kPagesClans];
	rowsPage = pages.Clamp(rowsPage);
	// The page on show may be past what was read; and in any order but the ladder's own, what comes first may be too.
	const ui::TableView table = ui::TableOf(ui::kTableClans);
	const bool past = pages.End(rowsPage) > static_cast<int>(c.view->board.rows.size());
	if (!c.view->boardLoading && !c.view->boardFailed && (past || table.prefs.sort != table.start.sort || table.prefs.desc)) ClansMore();
}

bool ClansBack()
{
	ClansScreen &c = Screen();
	if (c.dialog) Close();
	else if (c.wheel >= 0) {
		c.wheel = -1;
		if (g_s.focus == kClanHexField) g_s.focus = kNoField;
	}
	else if (c.Writing() && c.draft.panel != ClanPanel::None) c.draft.panel = ClanPanel::None;
	else if (c.editing) {
		if (!c.founding && (ClansDataChanged(c) || ClansFrontChanged(c))) c.dialog = kClanDropDialog;
		else StopEditing();
	}
	else if (c.guide) c.guide = false;
	else if (c.page) {
		c.page = 0;
		c.tab = -1;
		g_s.pages[kPagesMembers] = 0;
	}
	else if (c.war && c.past) c.past = 0;
	else return false;
	return true;
}

void ClansOpen(int id)
{
	ClansScreen &c = Screen();
	g_s.view = kViewClans;
	c.view = ClansState();
	c.editing = false;
	c.dialog = kClanNoDialog;
	c.guide = false;
	c.page = id;
	c.tab = -1;
	g_s.pages[kPagesMembers] = 0;
	if (!id) c.war = false;
}

void ClansInvite(uint64_t id, const std::string &name)
{
	Screen().view = ClansState();
	Ask(OfPlayer(ClanOp::Invite, std::to_string(id), name));
}

void ClansAction(int arg)
{
	ClansScreen &c = Screen();
	if (!c.view) c.view = ClansState();
	const ClansView &v = *c.view;
	const int click = arg & 0xff, value = arg >> 8;
	const size_t at = static_cast<size_t>(value);
	const auto asker = [&]() { return at < v.mine.requests.size() ? v.mine.requests[at] : ClanAsker(); };
	switch (click) {
	case kClShow:
		ClansOpen(0);
		c.ladder = true;
		break;
	case kClGuide: c.guide = !c.guide; break;
	case kClMine:
		c.guide = false;
		c.page = 0;
		c.ladder = c.war = false;
		c.tab = -1;
		g_s.pages[kPagesMembers] = 0;
		break;
	case kClErrands:
		c.page = 0;
		c.ladder = c.war = false;
		c.tab = kTabErrands;
		break;
	case kClLadder:
		c.guide = false;
		c.page = 0;
		c.ladder = true;
		c.war = false;
		break;
	case kClWar:
		c.guide = false;
		c.page = 0;
		c.war = true;
		break;
	case kClProvince: {
		int province = value;
		if (province == kProvinces) {
			// The map itself: the one under the mouse.
			province = -1;
			for (const Hit &h : g_s.hits) {
				if (h.action != kClanAct || h.arg != arg) continue;
				const ui::ProvinceMapPlace m = ui::ProvinceMapIn(h.r.left, h.r.top, h.r.right - h.r.left, h.r.bottom - h.r.top);
				province = ui::ProvinceAt((g_s.mouseX - m.x) / m.scale, (g_s.mouseY - m.y) / m.scale);
			}
		}
		c.province = province < 0 || province >= kProvinces || (value == kProvinces && province == c.province) ? -1 : province;
		g_s.scrolls.pos.erase(kPaneClanWar);
		break;
	}
	case kClPast:
		c.past = value > 0 && at <= v.war.past.size() ? v.war.past[at - 1].id : 0;
		c.province = -1;
		g_s.scrolls.pos.erase(kPaneClanWar);
		break;
	case kClClaim:
	case kClAttack: {
		const WarMove move = WarMoveOn(v.war, v.mine.war, v.mine.clan.row.id, v.mine.clan.row.members, value, LeagueServerNowMs());
		if (move.why || move.claim != (click == kClClaim)) break;
		ClanAsk a = OfClan(click == kClClaim ? ClanOp::Claim : ClanOp::Attack, value, Tr(WarProvinces()[value].name));
		if (click == kClClaim) {
			Ask(a);
			break;
		}
		a.size = 2;
		a.bestOf = 3;
		a.times = WarTimes(v.war.Clan(v.war.held[value].clan)->defence, LeagueServerNowMs(), v.war.endsAt);
		c.ask = a;
		c.dialog = kClanAttackDialog;
		break;
	}
	case kClAttackDay:
	case kClAttackHour: {
		const size_t i = at >> 1;
		if (i >= c.ask.times.size()) break;
		const WarClan *rival = c.ask.id >= 0 && c.ask.id < kProvinces ? v.war.Clan(v.war.held[static_cast<size_t>(c.ask.id)].clan) : nullptr;
		if (!rival) break;
		const int64_t to = WarHourStep(rival->defence, c.ask.times, i, click == kClAttackDay, value & 1 ? 1 : -1, LeagueServerNowMs(), v.war.endsAt);
		if (to) c.ask.times[i] = to;
		break;
	}
	case kClAttackDo: Ask(c.ask); break;
	case kClPick: {
		const size_t i = at & 0xff, hour = at >> 8;
		if (i >= v.mine.challenges.size() || hour >= v.mine.challenges[i].times.size()) break;
		ClanAsk a = OfClan(ClanOp::AcceptChallenge, 0, v.mine.challenges[i].rival.name);
		a.id = v.mine.challenges[i].id;
		a.times = {v.mine.challenges[i].times[hour]};
		Ask(a);
		break;
	}
	case kClCede:
		if (at < v.mine.challenges.size() && v.mine.challenges[at].War()) {
			const ClanChallenge &b = v.mine.challenges[at];
			ClanAsk a = OfClan(ClanOp::DeclineChallenge, 0, Tr(WarProvinces()[b.province].name));
			a.id = b.id;
			a.going = !b.sent;
			AskFirst(a);
		}
		break;
	case kClGoing:
	case kClNotGoing:
	case kClReady:
		if (at < v.mine.challenges.size()) {
			if (click == kClReady) {
				if (g_s.room.id || RoomAway(g_s)) {
					ModUiToast("Leave your room first.");
					break;
				}
				// One of the two calls the player: the search of a ranked match ends.
				LeagueQueueLeave();
			}
			ClanAsk a = OfClan(click == kClReady ? ClanOp::Ready : ClanOp::Going, 0, v.mine.challenges[at].rival.name);
			a.id = v.mine.challenges[at].id;
			a.going = click == kClGoing;
			if (click == kClReady) a.mods = ModsOwnLeagueMods();
			Ask(a);
		}
		break;
	case kClUnready:
		if (const int64_t challenge = ClanNowState().challenge) {
			ClanAsk a = OfClan(ClanOp::Unready, 0, std::string());
			a.id = challenge;
			Ask(a);
		}
		break;
	case kClDefence: c.defence = ((value % 24) + 24) % 24; break;
	case kClWarMods: LeagueModsPrepStart(v.mine.mods, kClanWarModsOwner); break;
	case kClOpen: ClansOpen(value); break;
	case kClCard:
		if (!g_s.game.active || value <= 0) break;
		c.card = ClanMark();
		for (const OnlineMember &m : g_s.room.members) {
			if (PlayerClanOf(m.id).id == value) c.card = PlayerClanOf(m.id);
		}
		// Of somebody of the chat who has left.
		c.card.id = value;
		g_s.setupDialog = kSetupOpenClan;
		g_s.dropOpen = false;
		break;
	case kClRetry: ClansRetry(); break;
	case kClSearchClear:
		c.search.clear();
		c.searchAt = GetTickCount() - kSearchRestMs;
		if (g_s.focus == kClanSearchField) EditToEnd(c.search, g_s.edit);
		break;
	case kClJoin: Ask(OfClan(ClanOp::Join, value, ClanName(value))); break;
	case kClUnask: Ask(OfClan(ClanOp::Unask, value, ClanName(value))); break;
	case kClAccept: Ask(OfClan(ClanOp::Accept, value, ClanName(value))); break;
	case kClDecline: Ask(OfClan(ClanOp::Decline, value, ClanName(value))); break;
	case kClFound: Edit(true); break;
	case kClEdit: Edit(false); break;
	case kClInviteOpen:
		c.dialog = kClanInviteDialog;
		c.friendSearch.clear();
		g_s.pages[kPagesFriends] = 0;
		FocusField(kClanFriendField);
		break;
	case kClInvite: {
		// The hit holds the low 24 bits of the account: the friend is the one that ends in them.
		const uint64_t low = static_cast<uint32_t>(value) & 0xffffff;
		for (const SteamFriendInfo &f : SteamFriendsInfo()) {
			if ((f.id & 0xffffff) == low) {
				Ask(OfPlayer(ClanOp::Invite, std::to_string(f.id), f.name));
				break;
			}
		}
		break;
	}
	case kClAskYes: Ask(OfPlayer(ClanOp::AcceptRequest, asker().steamId, asker().name)); break;
	case kClAskNo: Ask(OfPlayer(ClanOp::DeclineRequest, asker().steamId, asker().name)); break;
	case kClBattle: GamePageOpenBattle(value); break;
	case kClPlayer: {
		const ClanPage &page = ClansPageShown(c);
		if (at < page.members.size()) ProfileUiOpenPublic(_strtoui64(page.members[at].steamId.c_str(), nullptr, 10), page.members[at].name);
		break;
	}
	case kClMember:
		if (at < v.mine.clan.members.size()) {
			const ClanMember &m = v.mine.clan.members[at];
			c.who = m.steamId;
			c.whoName = m.name;
			c.whoRole = m.role;
			c.dialog = kClanMemberDialog;
		}
		break;
	case kClRole: {
		ClanAsk a = OfPlayer(ClanOp::SetRole, c.who, c.whoName);
		a.role = value ? ClanRole::Officer : ClanRole::Member;
		Ask(a);
		break;
	}
	case kClHandOver: {
		ClanAsk a = OfPlayer(ClanOp::SetRole, c.who, c.whoName);
		a.role = ClanRole::Leader;
		AskFirst(a);
		break;
	}
	case kClRemove: AskFirst(OfPlayer(ClanOp::Remove, c.who, c.whoName)); break;
	case kClLeave: AskFirst(OfClan(ClanOp::Leave, v.mine.clan.row.id, v.mine.clan.row.name)); break;
	case kClDisband: AskFirst(OfClan(ClanOp::Disband, v.mine.clan.row.id, v.mine.clan.row.name)); break;
	case kClReport:
		c.ask = OfClan(ClanOp::Report, value, ClanName(value));
		c.ask.reason = kReasons[0];
		c.dialog = kClanReportDialog;
		break;
	case kClReason:
		if (at < 3) c.ask.reason = kReasons[at];
		break;
	case kClChallenge:
		c.ask = OfClan(ClanOp::Challenge, value, ClanName(value));
		c.ask.size = 2;
		c.ask.bestOf = 3;
		c.dialog = kClanChallengeDialog;
		break;
	case kClSize: c.ask.size = value; break;
	case kClBest: c.ask.bestOf = value; break;
	case kClDo: Ask(c.ask); break;
	case kClClose: Close(); break;
	case kClTab: c.tab = value; break;
	case kClWrite:
		Edit(false);
		ShowHalf(true);
		break;
	case kClTool: ClanWriteTool(value); break;
	case kClWriteEmojis:
		c.draft.panel = c.draft.panel == ClanPanel::Emojis ? ClanPanel::None : ClanPanel::Emojis;
		if (c.draft.panel == ClanPanel::Emojis) {
			EmojiPanelOpen(g_s.emojis);
			g_s.emojis.open = false;
			g_s.scrolls.pos.erase(kPaneEmojis);
		}
		break;
	case kClWriteColours: c.draft.panel = c.draft.panel == ClanPanel::Colours ? ClanPanel::None : ClanPanel::Colours; break;
	case kClWritePictures: c.draft.panel = c.draft.panel == ClanPanel::Pictures ? ClanPanel::None : ClanPanel::Pictures; break;
	case kClWriteClose: c.draft.panel = ClanPanel::None; break;
	case kClHue: ClanWriteColour(value); break;
	case kClPicture: ClanWritePicture(value); break;
	case kClTemplate: ClanWriteTemplate(value); break;
	case kClEditDrop:
		StopEditing();
		Close();
		break;
	case kClDiscord:
		c.link = ClanTextDiscord(ClansPageShown(c).about);
		if (!c.link.empty()) c.dialog = kClanLinkDialog;
		break;
	case kClLinkOpen:
		// Only what the text could hold: the browser is never handed anything else.
		if (c.link.compare(0, 8, "https://") == 0) ShellExecuteW(nullptr, L"open", W(c.link).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		Close();
		break;
	case kClLinkCopy:
		ClipboardSet(c.link);
		Close();
		break;
	case kClPrize: {
		const ClanRow &r = v.mine.clan.row;
		const bool war = value == kClanWarPrize, has = war ? v.mine.clan.champion : r.level >= value;
		// What is not won yet, or is not the player's to change, is only tried on.
		if (!has || v.mine.role != ClanRole::Leader) {
			c.trying = c.trying == value || ClanWears(r, value) ? 0 : value;
			break;
		}
		c.trying = 0;
		const ClanLook look = war ? ClanLook::Frame : ClanPrizeOf(value).look;
		const bool on = ClanWears(r, value);
		// A frame goes only when another comes.
		if (on && look == ClanLook::Frame) break;
		ClanAsk a = OfClan(ClanOp::Wear, r.id, r.name);
		a.look = ClanLookId(look);
		if (!on) a.worn = war ? ClanFrameId(ClanFrame::Conqueror) : ClanPrizeOf(value).id;
		Ask(a);
		break;
	}
	case kClBattleYes:
	case kClBattleNo:
		if (at < v.mine.challenges.size()) {
			const ClanChallenge &b = v.mine.challenges[at];
			ClanAsk a;
			a.op = click == kClBattleYes ? ClanOp::AcceptChallenge : ClanOp::DeclineChallenge;
			a.id = b.id;
			a.about = b.rival.name;
			Ask(a);
		}
		break;
	case kClSymbol: PickSymbol(value); break;
	case kClShape:
	case kClField: {
		ClanEmblem e = c.ed.emblem;
		(click == kClShape ? e.shape : e.field) = value;
		if (e == c.ed.emblem) break;
		c.ed.Keep();
		c.ed.emblem = e;
		break;
	}
	case kClInk: {
		const int which = value & 7, i = value >> 3;
		const uint32_t rgb = which == kClanRim ? kClanRims[i & 3] : kClanInks[std::min(i, 13)];
		if (ClansColorOf(c, which) == rgb) break;
		c.ed.Keep();
		SetColor(which, rgb);
		break;
	}
	case kClFree:
		c.wheel = c.wheel == value ? -1 : value;
		for (const Hit &h : g_s.hits) {
			if (h.action == kClanAct && h.arg == arg) c.wheelAt = h.r;
		}
		break;
	case kClWheelClose: c.wheel = -1; break;
	case kClLayer:
		if (at >= c.ed.emblem.layers.size()) break;
		c.ed.selected = value;
		c.group = kClanSymbols[c.ed.emblem.layers[at].symbol].group;
		break;
	case kClGroup: c.group = std::max(0, std::min(kClanGroups - 1, value)); break;
	case kClAdd: {
		int symbol = 0;
		while (kClanSymbols[symbol].group != c.group) symbol++;
		c.ed.Add(symbol, ClansColorOf(c, kClanInk));
		break;
	}
	case kClFlip:
		if (ClanLayer *l = c.ed.Selected()) {
			c.ed.Keep();
			l->flip = !l->flip;
		}
		break;
	case kClCentre:
		c.ed.Keep();
		c.ed.Place(0, 0);
		break;
	case kClCopy: c.ed.Duplicate(); break;
	case kClMirror: c.ed.Mirror(); break;
	case kClShadow:
	case kClCut:
		if (ClanLayer *l = c.ed.Selected()) {
			const ClanStyle style = click == kClCut ? ClanStyle::Cut : ClanStyle::Flat;
			c.ed.Keep();
			l->style = l->style == style ? ClanStyle::Raised : style;
		}
		break;
	case kClUp: c.ed.Raise(1); break;
	case kClDown: c.ed.Raise(-1); break;
	case kClDrop: c.ed.Remove(); break;
	case kClUndo: c.ed.Undo(); break;
	case kClRedo: c.ed.Redo(); break;
	case kClRandom: c.ed.Whole(RandomClanEmblem(c.seed = c.seed * 1664525u + 1013904223u + GetTickCount())); break;
	case kClJoinMode: c.join = static_cast<ClanJoin>(value); break;
	case kClSave: Save(); break;
	case kClCancel: ClansBack(); break;
	case kClHalf: ShowHalf(value != 0); break;
	default: break;
	}
}

bool ClansOwnField(int field) { return field == kClanSearchField || field == kClanFriendField || field == kClanNameField || field == kClanTagField || field == kClanHexField || field == kClanAboutField; }

size_t ClansFieldBytes(int field) { return field == kClanAboutField ? kClanTextBytes : 96; }

std::string &ClansFieldText(int field)
{
	ClansScreen &c = Screen();
	return field == kClanAboutField ? c.draft.text : field == kClanSearchField ? c.search : field == kClanFriendField ? c.friendSearch : field == kClanTagField ? c.tag : field == kClanHexField ? c.hex : c.name;
}

void ClansFieldEdited(int field)
{
	ClansScreen &c = Screen();
	std::string &text = ClansFieldText(field);
	const std::string kept = field == kClanTagField ? ClanTagTyped(text) : field == kClanHexField ? ClanHexTyped(text) : field == kClanNameField ? ClanNameTyped(text) : field == kClanSearchField ? ClanSearchTyped(text) : text;
	if (kept != text) {
		// What was left out was just typed before the caret.
		const int cut = static_cast<int>(text.size()) - static_cast<int>(kept.size());
		text = kept;
		g_s.edit.caret = std::max(0, std::min(static_cast<int>(text.size()), g_s.edit.caret - std::max(0, cut)));
		g_s.edit.anchor = g_s.edit.caret;
	}
	if (field == kClanHexField && text.size() == 6) ApplyHex();
	if (field == kClanSearchField) c.searchAt = std::max<DWORD>(1, GetTickCount());
	if (field == kClanFriendField) g_s.pages[kPagesFriends] = 0;
}

void ClansFieldEnter(int field)
{
	if (field == kClanSearchField) Screen().searchAt = std::max<DWORD>(1, GetTickCount() - kSearchRestMs);
	// The short form, "F80", is only known to be one once it is entered.
	if (field == kClanHexField) ApplyHex();
	if (field == kClanNameField) FocusField(kClanTagField);
	else g_s.focus = kNoField;
}

bool ClansKey(WPARAM key, bool ctrl)
{
	ClansScreen &c = Screen();
	if (!c.editing) return ClanReadKey(key, ctrl);
	if (c.dialog) return false;
	if (ctrl && key == 'S' && !c.founding) {
		Save();
		return true;
	}
	if (c.front) return false;
	if (ctrl && key == 'Z') c.ed.Undo();
	else if (ctrl && key == 'Y') c.ed.Redo();
	else if (key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN) {
		const ClanLayer *l = c.ed.Selected();
		if (!l) return false;
		// A held key is one step to undo.
		if (GetTickCount() - c.wheelTick > 700) c.ed.Keep();
		c.wheelTick = GetTickCount();
		c.ed.Place(l->x + (key == VK_RIGHT) - (key == VK_LEFT), l->y + (key == VK_DOWN) - (key == VK_UP));
	}
	else if (key == VK_DELETE) c.ed.Remove();
	else return false;
	return true;
}

bool ClansMouseDown(const ui::Hit &hit, POINT at, bool twice)
{
	ClansScreen &c = Screen();
	const int click = hit.arg & 0xff;
	if (hit.action == kClanAct && click == kClText) {
		c.drag = click;
		c.dragRect = hit.r;
		c.dragFrom = at;
		c.dragMoved = false;
		ClanTextDown(at, twice);
		return true;
	}
	if (hit.action != kClanAct || (click != kClStage && click != kClHandle && !ClanBar(click) && click != kClWheel && click != kClStrip)) return false;
	g_s.focus = kNoField;
	c.drag = click;
	c.dragRect = hit.r;
	c.dragFrom = at;
	c.dragMoved = false;
	if (click == kClStage) {
		const ClanSpot p = InBox(hit.r, at);
		c.ed.selected = ClanLayerAt(c.ed.emblem, p.x, p.y);
	}
	if (const ClanLayer *l = c.ed.Selected()) c.dragLayer = *l;
	if (click == kClHandle) {
		c.handle = std::max(0, std::min(kClanHandles - 1, hit.arg >> 8));
		for (const Hit &h : g_s.hits) {
			if (h.action == kClanAct && h.arg == kClStage) c.dragRect = h.r;
		}
	}
	else if (click != kClStage) DragTo(at);
	return true;
}

void ClansMouseMove(POINT at)
{
	if (Screen().drag == kClText) ClanTextMove(at);
	else if (Screen().drag >= 0) DragTo(at);
}

void ClansMouseUp()
{
	if (Screen().drag == kClText) ClanTextUp({g_s.mouseX, g_s.mouseY});
	Screen().drag = -1;
}

bool ClansWheel(POINT at, int delta, bool turn, const std::vector<ui::Hit> &hits)
{
	ClansScreen &c = Screen();
	if (!c.editing || c.front || c.dialog || c.wheel >= 0) return false;
	for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
		if (!PtInRect(&it->r, at)) continue;
		const int click = it->arg & 0xff;
		if (it->action != kClanAct || (click != kClStage && click != kClHandle && !ClanBar(click))) return false;
		const ClanLayer *l = c.ed.Selected();
		if (!l) return true;
		if (GetTickCount() - c.wheelTick > 700) c.ed.Keep();
		c.wheelTick = GetTickCount();
		const double steps = delta / static_cast<double>(WHEEL_DELTA);
		if (turn || click == kClTurnBar) c.ed.Turn(l->turn - 5 * steps);
		else if (click == kClOpacityBar) c.ed.Opacity(l->opacity + 5 * steps);
		else {
			// Never the same size again: a small layer grows by one at least.
			const auto next = [&](int size) { return size + (steps > 0 ? 1 : -1) * std::max(1.0, std::fabs(size * (std::pow(1.06, steps) - 1))); };
			if (click == kClWideBar) c.ed.Stretch(next(l->wide), l->high);
			else if (click == kClHighBar) c.ed.Stretch(l->wide, next(l->high));
			else c.ed.Scale(*l, next(std::min(l->wide, l->high)) / std::min(l->wide, l->high));
		}
		return true;
	}
	return false;
}

void ClansGameThreadTick()
{
	for (const LeagueDuoNotice &n : ClanTakeNotices()) ModUiToast(n.text, n.bad);
}

}
