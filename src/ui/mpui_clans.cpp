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
#include <vector>

#include "ui/mpui_clans.h"
#include "core/clanemblem_data.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/clanemblemart.h"
#include "ui/colorwheel.h"
#include "ui/modui.h"
#include "ui/mpui_internal.h"
#include "ui/profileui.h"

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
}

void Save()
{
	ClansScreen &c = Screen();
	const ClanPage &mine = Mine().clan;
	ClanAsk a;
	a.op = c.founding ? ClanOp::Found : ClanOp::Change;
	a.join = c.join;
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

void ClansFrame()
{
	ClansScreen &c = Screen();
	// The answers first: what they changed is then in the view.
	const std::vector<ClanAnswer> answers = ClanTakeAnswers();
	c.view = ClansState();
	if (g_s.setupDialog == kSetupOpenClan) ClansWatch(false, c.card.id);
	c.view = ClansState();
	const bool shown = g_s.open && g_s.view == kViewClans && (!g_s.room.id || RoomAway(g_s));
	if (!shown) return;
	if (c.searchAt && GetTickCount() - c.searchAt >= kSearchRestMs) {
		c.searchAt = 0;
		ClansSearch(c.search);
	}
	const bool in = Mine().clan.Present();
	if (c.view->mineLoaded && !in && c.editing && !c.founding) c.editing = false;
	for (const ClanAnswer &a : answers) {
		if (!a.ok) continue;
		if (a.op == ClanOp::Found || a.op == ClanOp::Change) c.editing = false;
		if (a.op == ClanOp::Found || a.op == ClanOp::Join || a.op == ClanOp::Accept) {
			// Whoever is now in a clan sees it.
			if (in) {
				c.page = 0;
				c.ladder = false;
			}
		}
		// Inviting several friends keeps their list open.
		if (a.op != ClanOp::Invite) Close();
	}
	const int page = c.page && c.page != Mine().clan.row.id ? c.page : 0;
	ClansWatch(!c.editing && !page && (c.ladder || !in), page);
	c.view = ClansState();
}

bool ClansBack()
{
	ClansScreen &c = Screen();
	if (c.dialog) Close();
	else if (c.wheel >= 0) c.wheel = -1;
	else if (c.editing) c.editing = false;
	else if (c.guide) c.guide = false;
	else if (c.page) c.page = 0;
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
		c.ladder = false;
		break;
	case kClLadder:
		c.guide = false;
		c.page = 0;
		c.ladder = true;
		break;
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
	case kClMore: ClansMore(); break;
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
		g_s.scrolls.pos[kPaneClanFriends] = 0;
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
	case kClCancel: c.editing = false; break;
	default: break;
	}
}

bool ClansOwnField(int field) { return field == kClanSearchField || field == kClanFriendField || field == kClanNameField || field == kClanTagField; }

std::string &ClansFieldText(int field)
{
	ClansScreen &c = Screen();
	return field == kClanSearchField ? c.search : field == kClanFriendField ? c.friendSearch : field == kClanTagField ? c.tag : c.name;
}

void ClansFieldEdited(int field)
{
	ClansScreen &c = Screen();
	std::string &text = ClansFieldText(field);
	const std::string kept = field == kClanTagField ? ClanTagTyped(text) : field == kClanNameField ? ClanNameTyped(text) : field == kClanSearchField ? ClanSearchTyped(text) : text;
	if (kept != text) {
		// What was left out was just typed before the caret.
		const int cut = static_cast<int>(text.size()) - static_cast<int>(kept.size());
		text = kept;
		g_s.edit.caret = std::max(0, std::min(static_cast<int>(text.size()), g_s.edit.caret - std::max(0, cut)));
		g_s.edit.anchor = g_s.edit.caret;
	}
	if (field == kClanSearchField) c.searchAt = std::max<DWORD>(1, GetTickCount());
	if (field == kClanFriendField) g_s.scrolls.pos[kPaneClanFriends] = 0;
}

void ClansFieldEnter(int field)
{
	if (field == kClanSearchField) Screen().searchAt = std::max<DWORD>(1, GetTickCount() - kSearchRestMs);
	if (field == kClanNameField) FocusField(kClanTagField);
	else g_s.focus = kNoField;
}

bool ClansKey(WPARAM key, bool ctrl)
{
	ClansScreen &c = Screen();
	if (!c.editing || c.dialog) return false;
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

bool ClansMouseDown(const ui::Hit &hit, POINT at)
{
	ClansScreen &c = Screen();
	const int click = hit.arg & 0xff;
	if (hit.action != kClanAct || (click != kClStage && click != kClHandle && !ClanBar(click) && click != kClWheel && click != kClStrip)) return false;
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
	if (Screen().drag >= 0) DragTo(at);
}

void ClansMouseUp() { Screen().drag = -1; }

bool ClansWheel(POINT at, int delta, bool turn, const std::vector<ui::Hit> &hits)
{
	ClansScreen &c = Screen();
	if (!c.editing || c.dialog || c.wheel >= 0) return false;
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
