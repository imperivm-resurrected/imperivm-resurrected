// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/leaguesearchui.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

#include "addr/state.h"
#include "core/leagueranked.h"
#include "game/loadcurtain.h"
#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/leagueclient_clans.h"
#include "ui/leagueui.h"
#include "ui/modui.h"
#include "ui/mpui.h"
#include "ui/screenscale.h"
#include "ui/voiceui.h"
#include "ui/widgets.h"

using namespace ui;

namespace {

constexpr int kActOpen = 1, kActCancel = 2, kActAccept = 3, kActDecline = 4, kActHide = 5, kActRoom = 6, kActClan = 7, kActUnready = 8;
constexpr int kPillMaxW = 520, kPillH = 44, kPillEnd = 44, kBoxW = 620, kBoxH = 330;

struct State {
	LeagueRankedPhase phase = LeagueRankedPhase::Idle;
	std::string queue = "1v1";
	bool partnerSearch = false, accepted = false, answering = false;
	int64_t since = 0, acceptBy = 0, matchId = 0;
	// The window of a match found that the player closed (Ready: they go back to the main menu on their own).
	int64_t hiddenMatch = 0;
	std::vector<Hit> hits;
	int mouseX = -1, mouseY = -1;
	bool mouseDown = false, swallowUp = false;
	DWORD readAt = 0;
	// Out of the player's room: how many are in it and how many fit.
	bool roomAway = false;
	int roomPlayers = 0, roomMax = 0;
	// The player is ready for a challenge of their clan: how many are, of the players the battle needs.
	int64_t challenge = 0;
	int clanReady = 0, clanNeeds = 0;
	// The match found is a battle of their clan.
	bool clan = false;
};

std::mutex g_lock;
State g_s;
Canvas g_canvas;

bool InGame()
{
	return *reinterpret_cast<void **>(addr::kGame) != nullptr;
}

bool Searching(const State &s)
{
	return s.phase == LeagueRankedPhase::Joining || s.phase == LeagueRankedPhase::Searching;
}

bool Matched(const State &s)
{
	return s.phase == LeagueRankedPhase::Found || s.phase == LeagueRankedPhase::Accepted || s.phase == LeagueRankedPhase::Ready;
}

bool Shown(const State &s)
{
	return Searching(s) || s.challenge || (Matched(s) && s.matchId != s.hiddenMatch);
}

bool BoxShown(const State &s)
{
	return Matched(s) && s.matchId != s.hiddenMatch;
}

// A search goes first: a room and a search cannot both be on.
bool RoomShown(const State &s)
{
	return s.roomAway && !Shown(s);
}

// What goes on while the player moves around the menus, at the top centre: a ranked search, or the room they went out of. One pill for
// both, as Multiplayer's header draws them: a red edge, what it is, its figure (the time searched in large type, who is in the room), and
// its end (the cross that stops the search, the arrow back to the room).
struct Pill {
	bool spinner = false;
	std::string label, figure;
	int action = 0, crossAction = 0;
	// Who is talking in the room.
	std::vector<VoiceSpeaker> speakers;
};

// The pill's width as last painted: the canvas is made that wide before the pill can measure itself.
int g_pillW = 300;

int PaintPill(Painter &p, const Pill &pill, int mx, int my)
{
	const int w = std::min(kPillMaxW, g_pillW), h = kPillH;
	const int textX = pill.spinner ? 46 : 20, endW = pill.crossAction ? kPillEnd : 34;
	p.Font(4);
	const int labelW = p.CapsWidth(pill.label, 2) + 14;
	int figureW = 0;
	if (pill.spinner) {
		SelectObject(p.dc, BrandFont(BrandFace::Display, 26, p.s));
		p.raw = true;
		figureW = std::max(p.TextWidth("00:00"), p.TextWidth(pill.figure)) + 8;
	}
	else {
		p.raw = true;
		figureW = p.TextWidth(pill.figure) + 16;
	}
	p.raw = false;
	const bool hot = p.Hover(0, 0, w - (pill.crossAction ? kPillEnd : 0), h, mx, my);
	p.Fill(0, 0, w, h, hot ? pal::wellHover : pal::selected);
	p.Fill(0, 0, 3, h, pal::red);
	if (pill.spinner) p.Spinner(26, h / 2, 9, 4, GetTickCount());
	p.Font(4);
	p.TextCaps(textX, 0, labelW, h, pill.label, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 2);
	if (pill.spinner) SelectObject(p.dc, BrandFont(BrandFace::Display, 26, p.s));
	p.raw = true;
	p.Text(textX + labelW, 0, figureW, h, pill.figure, pill.spinner ? pal::text : pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	p.raw = false;
	const int bare = textX + labelW + figureW + endW, voiceW = VoiceLineWidth(p, pill.speakers, kPillMaxW - bare - 12);
	PaintVoiceLine(p, textX + labelW + figureW, 0, std::min(voiceW, w - bare), h, pill.speakers);
	if (!pill.crossAction) {
		PaintOrnament(p, kOrnamentChevron, w - 28, h / 2 - 6, 12, 12, hot ? pal::text : pal::textDim);
		p.AddHit(0, 0, w, h, pill.action, 0);
	}
	else {
		const bool crossHot = p.Hover(w - kPillEnd, 0, kPillEnd, h, mx, my);
		p.Line(w - 28, 15, w - 16, 27, crossHot ? pal::text : pal::textDim, 2);
		p.Line(w - 28, 27, w - 16, 15, crossHot ? pal::text : pal::textDim, 2);
		p.AddHit(w - kPillEnd, 0, kPillEnd, h, pill.crossAction, 0);
		p.AddHit(0, 0, w - kPillEnd, h, pill.action, 0);
	}
	return bare + (voiceW ? voiceW + 12 : 0);
}

// The cross ends the search for both of a duo.
Pill SearchPill(const State &st)
{
	Pill pill;
	pill.spinner = true;
	if (st.challenge) {
		pill.label = "Clan battle";
		pill.figure = std::to_string(st.clanReady) + "/" + std::to_string(st.clanNeeds);
		pill.action = kActClan;
		pill.crossAction = kActUnready;
		return pill;
	}
	pill.label = st.partnerSearch ? "Your partner is searching" : LeagueQueueIsTeam(st.queue) ? "Searching 2 vs 2" : "Searching 1 vs 1";
	pill.figure = LeagueClockText(LeagueServerNowMs() - st.since);
	pill.action = kActOpen;
	pill.crossAction = kActCancel;
	return pill;
}

Pill RoomPill(const State &st)
{
	Pill pill;
	pill.label = "Your room";
	pill.figure = std::to_string(st.roomPlayers) + "/" + std::to_string(st.roomMax);
	pill.action = kActRoom;
	pill.speakers = VoiceRoomSpeakers();
	return pill;
}

// The match found, over whatever screen is up: its countdown, Accept and Decline; then the wait for the others; then where to go.
void PaintBox(Painter &p, const State &st)
{
	const int mx = st.mouseX, my = st.mouseY, mid = kBoxW / 2;
	PaintWindowFrame(p, kBoxW, kBoxH);
	p.Fill(0, 0, kBoxW, 3, pal::red);
	SelectObject(p.dc, BrandFont(BrandFace::Display, 46, p.s));
	p.TextCaps(0, 26, kBoxW, 52, st.clan ? st.phase == LeagueRankedPhase::Ready ? "Battle ready" : "Battle found" : st.phase == LeagueRankedPhase::Ready ? "Match ready" : "Match found", pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
	const int64_t now = LeagueServerNowMs();
	if (st.phase == LeagueRankedPhase::Ready) {
		p.Font(1);
		p.raw = true;
		p.TextWrapped(48, 124, kBoxW - 96, 90,
			Tr("Go back to the main menu: Multiplayer opens by itself there, to choose your civilization and colour and enter the room."), pal::body);
		p.raw = false;
		p.Button(mid - 130, kBoxH - 84, 260, 52, "Understood", kActHide, 0, mx, my, true, true);
		return;
	}
	const int ringY = 170;
	PaintArc(p, mid, ringY, 50, 7, pal::hairline, 1.0f);
	PaintArc(p, mid, ringY, 50, 7, st.accepted ? pal::ok : pal::red, LeagueCountdownFraction(st.acceptBy, now));
	SelectObject(p.dc, BrandFont(BrandFace::Display, 48, p.s));
	p.raw = true;
	p.Text(mid - 60, ringY - 28, 120, 50, std::to_string(LeagueCountdownSeconds(st.acceptBy, now)), pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	p.raw = false;
	const int by = kBoxH - 84;
	if (st.accepted || st.phase == LeagueRankedPhase::Accepted) {
		p.Font(1);
		p.Text(0, by, kBoxW, 52, "Accepted: waiting for the others...", pal::ok, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		return;
	}
	p.fonts[5] = BrandFont(BrandFace::Display, 30, p.s);
	p.Button(mid - 250, by, 300, 52, "Accept", kActAccept, 0, mx, my, !st.answering, true, 5);
	p.Button(mid + 66, by, 184, 52, "Decline", kActDecline, 0, mx, my, !st.answering, false);
}

}

void LeagueSearchUiGameTick()
{
	const DWORD now = GetTickCount();
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (now - g_s.readAt < 250) return;
		g_s.readAt = now;
	}
	const LeagueRankedView v = LeagueRankedState();
	const ClanNow gathering = ClanNowState();
	int roomPlayers = 0, roomMax = 0;
	const bool roomAway = MpUiRoomAway(roomPlayers, roomMax);
	std::lock_guard<std::mutex> lock(g_lock);
	if (roomAway != g_s.roomAway) {
		g_s.hits.clear();
		g_s.mouseDown = false;
	}
	g_s.roomAway = roomAway;
	g_s.roomPlayers = roomPlayers;
	g_s.roomMax = roomMax;
	const LeagueRankedPhase was = g_s.phase;
	g_s.phase = v.phase;
	g_s.queue = v.searchQueue;
	g_s.partnerSearch = v.partnerSearch;
	g_s.since = v.since;
	g_s.matchId = v.matchId;
	g_s.acceptBy = v.found.acceptBy;
	g_s.accepted = v.found.accepted;
	g_s.answering = v.answering;
	g_s.clan = v.clan.on;
	const bool waits = v.phase == LeagueRankedPhase::Idle && gathering.meReady && !gathering.fight;
	g_s.challenge = waits ? gathering.challenge : 0;
	g_s.clanNeeds = 2 * gathering.size;
	g_s.clanReady = std::min(gathering.size, gathering.Count(true)) + std::min(gathering.size, gathering.Count(false));
	if ((was != g_s.phase || !g_s.challenge) && !Shown(g_s)) {
		g_s.hits.clear();
		g_s.mouseDown = false;
	}
}

bool LeagueSearchUiNeedsDraw()
{
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!Shown(g_s) && !RoomShown(g_s)) return false;
	}
	// Content opened from the multiplayer screens covers their own pill: this one shows over it.
	return !InGame() && (!MpUiIsOpen() || ModUiIsOpen()) && !LoadCurtainUp();
}

void LeagueSearchUiDraw(uint32_t *buf, int w, int h)
{
	State st;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		st = g_s;
	}
	const float s = ScreenViewFor(w, h).s;
	PanelRender r(g_canvas, buf, w, h);
	if (BoxShown(st)) {
		if (!r.Begin(kBoxW, kBoxH, 24, true, s)) return;
		r.Press(st.hits, st.mouseDown, {st.mouseX, st.mouseY});
		PaintBox(r.p, st);
	}
	else {
		if (!r.Begin(std::min(kPillMaxW, g_pillW), kPillH, 0, false, s)) return;
		r.oy = r.p.oy = static_cast<int>(18 * s);
		r.Press(st.hits, st.mouseDown, {st.mouseX, st.mouseY});
		g_pillW = PaintPill(r.p, Searching(st) || st.challenge ? SearchPill(st) : RoomPill(st), st.mouseX, st.mouseY);
	}
	r.End();
	std::lock_guard<std::mutex> lock(g_lock);
	g_s.hits = std::move(r.hits);
}

bool LeagueSearchUiHandleMessage(UINT msg, WPARAM, LPARAM lp)
{
	if (msg == WM_LBUTTONUP) {
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.mouseDown = false;
		if (g_s.swallowUp) {
			g_s.swallowUp = false;
			return true;
		}
	}
	if (!LeagueSearchUiNeedsDraw()) return false;
	const POINT at = {static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
	int action = 0;
	bool modal = false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		modal = BoxShown(g_s);
		if (msg == WM_MOUSEMOVE) {
			g_s.mouseX = at.x;
			g_s.mouseY = at.y;
			return false;
		}
		const bool press = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK;
		if (press) {
			for (auto it = g_s.hits.rbegin(); it != g_s.hits.rend() && !action; ++it) {
				if (PtInRect(&it->r, at)) action = it->action;
			}
			if (action || modal) {
				g_s.mouseDown = true;
				g_s.swallowUp = true;
			}
		}
		if (action == kActHide) g_s.hiddenMatch = g_s.matchId;
	}
	if (action == kActCancel) LeagueQueueLeave();
	else if (action == kActAccept) LeagueMatchAnswer(true);
	else if (action == kActDecline) LeagueMatchAnswer(false);
	else if (action == kActOpen) MpUiOpenRanked();
	else if (action == kActClan) MpUiOpenClan();
	else if (action == kActUnready) {
		ClanAsk a;
		a.op = ClanOp::Unready;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			a.id = g_s.challenge;
		}
		if (a.id) ClanDo(a);
	}
	else if (action == kActRoom) MpUiBackToRoom();
	// The window of a match found keeps the mouse and keys of the screen under it; the pill only its own clicks.
	if (modal) return msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEMOVE ? true : msg == WM_KEYDOWN || msg == WM_CHAR;
	return action != 0;
}
