// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/clanfight.h"
#include "core/guard.h"
#include "core/json.h"
#include "core/leagueteam.h"
#include "core/log.h"
#include "i18n/tr.h"
#include "net/leagueclient_clans.h"
#include "net/leagueclient_internal.h"
#include "net/steamnet.h"

using namespace leagueclient_impl;

namespace {

// Asking is also what keeps the player ready: the server forgets who did not for 45 s.
const DWORD kReadyPollMs = 5000, kFightPollMs = 3000, kPollCapMs = 20000;
const DWORD kPresenceMs = 30000, kRegisterCapMs = 15000;
// The game being played is told every few seconds (ClanFightPlaying).
const DWORD kPlayingMs = 20000;

struct State {
	std::string steamId;
	ClanNow now;
	// The number of the last request sent, and of the one whose answer is shown: an older one that comes later is not.
	unsigned sent = 0, shown = 0;
	DWORD nextPoll = 0;
	bool polling = false, answering = false, changed = false;
	int fails = 0;
	// The party's poll says there is a battle this computer knows nothing of: the game was closed in it.
	bool unknown = false;
	unsigned foundSerial = 0;
	int64_t calledOff = 0;
	uint64_t wantLobby = 0, roomLobby = 0;
	bool registering = false, registerStopped = false;
	int registerFails = 0;
	DWORD registerAt = 0;
	DWORD presenceNext = 0;
	int readyTold = -1;
	int64_t started = 0, reported = 0;
	bool wonHere = false;
	DWORD playedAt = 0;
	// The game open is a battle's, its final screens too.
	bool inside = false;
	DWORD lastCheck = 0;
	bool leaving = false;
	std::vector<LeagueDuoNotice> notices;
};
std::mutex g_mx;
State g_c;

// Under g_mx.
void Notice(const std::string &text, bool bad = false)
{
	if (g_c.notices.size() >= 8) g_c.notices.erase(g_c.notices.begin());
	g_c.notices.push_back({text, bad});
}

// Under g_mx: the battle this player follows, unless its result is already on its way.
bool Following()
{
	return g_c.now.fight && g_c.now.fight != g_c.reported;
}

bool Live()
{
	return Following() && (g_c.now.ticket.status == LeagueMatchStatus::Ready || g_c.now.ticket.status == LeagueMatchStatus::Playing);
}

// Under g_mx: what became of a battle that is no longer on.
void Ended(const ClanNow &was, const ClanNow &now)
{
	const bool played = g_c.started == was.fight, same = now.challenge == was.challenge;
	const bool won = same && now.wins > was.wins, lost = same && now.losses > was.losses;
	if (!played) g_c.calledOff = -was.fight;
	LogI("league", "clans: battle %lld is over%s", static_cast<long long>(was.fight), played ? "" : " before its game");
	g_c.changed = true;
	if (won || lost) {
		const std::vector<std::string> score = {std::to_string(now.wins), std::to_string(now.losses)};
		if (played) Notice(TrFmt(won ? "Your clan wins the battle: %s-%s." : "Your clan loses the battle: %s-%s.", score), lost);
		else Notice(TrFmt(won ? "The rivals were not in the room in time: your clan wins the battle, %s-%s." : "Your clan was not in the room in time: it loses the battle, %s-%s.", score), lost);
	}
	else if (played && !same) {
		// The battle that decided it: the server tells nothing more of the challenge.
		if (g_c.reported != was.fight) return;
		const std::string wins = std::to_string(was.wins + (g_c.wonHere ? 1 : 0)), losses = std::to_string(was.losses + (g_c.wonHere ? 0 : 1));
		if (g_c.wonHere) Notice(TrFmt("Your clan beats %s, %s-%s.", {was.rival.name, wins, losses}));
		else Notice(TrFmt("%s beats your clan, %s-%s.", {was.rival.name, losses, wins}), true);
	}
	else if (played) Notice(Tr("The game had no winner: the battle is played again."));
	else if (was.ticket.status == LeagueMatchStatus::Accepting) {
		if (now.meReady) Notice(Tr("Somebody did not accept: the battle starts as soon as there are enough players."));
		else Notice(Tr("You did not accept the battle: you are not ready any more."), true);
	}
	else if (same) Notice(Tr("The battle could not start: it is called again."));
}

// Under g_mx.
void Take(const ClanNow &now, unsigned request)
{
	if (static_cast<int>(request - g_c.shown) < 0) return;
	g_c.shown = request;
	const ClanNow was = g_c.now;
	g_c.now = now;
	if (was.challenge != now.challenge || was.ready.size() != now.ready.size() || was.wins != now.wins || was.losses != now.losses) g_c.changed = true;
	if (was.fight && was.fight != now.fight) Ended(was, now);
	if (now.fight && now.fight != was.fight) {
		g_c.foundSerial++;
		g_c.wantLobby = g_c.roomLobby = 0;
		g_c.registering = g_c.registerStopped = g_c.answering = false;
		g_c.registerFails = 0;
		g_c.presenceNext = 0;
		g_c.readyTold = -1;
		LogI("league", "clans: battle %lld of challenge %lld called (number %d, %d a side, host %s)", static_cast<long long>(now.fight), static_cast<long long>(now.challenge), now.no,
			now.size, now.ticket.host == OwnId() ? "this computer" : "another player");
	}
	if (now.fight && now.fight == was.fight && now.ticket.status != was.ticket.status) {
		LogI("league", "clans: battle %lld is %s", static_cast<long long>(now.fight), now.ticket.status == LeagueMatchStatus::Ready ? "accepted by everybody" : now.ticket.startedAt ? "being played" : "in its room");
	}
}

// Under g_mx.
unsigned Asked()
{
	return ++g_c.sent;
}

// Sends a request about the battles and takes what it answers; false (with `r`) when it was not taken.
bool Send(const char *method, const std::string &path, const std::string &body, unsigned request, HttpReply &r, LeagueError *error = nullptr)
{
	const std::string own = OwnId();
	const int64_t sent = NowMs();
	r = Http(method, path, body, true);
	const int64_t received = NowMs();
	Json j;
	const bool parsed = !r.body.empty() && Json::Parse(r.body, j);
	if (error && parsed) *error = LeagueParseError(j);
	ClanNow now;
	if (!r.Ok() || !parsed || !ParseClanNow(j.Get("now"), own, now)) return false;
	NoteServerClock(j.Get("now")->GetInt64("serverNow"), sent, received);
	std::lock_guard<std::mutex> lock(g_mx);
	if (own == g_c.steamId) Take(now, request);
	return true;
}

void PollThread(unsigned request)
{
	HttpReply r;
	const bool ok = Send("GET", "/v1/clans/fight", "", request, r);
	if (!ok) LogD("league", "clans: no answer about the battles (%s)", r.Describe().c_str());
	std::lock_guard<std::mutex> lock(g_mx);
	g_c.polling = false;
	g_c.fails = ok ? 0 : g_c.fails + 1;
	g_c.nextPoll = GetTickCount() + RetryDelayMs(r, g_c.fails, g_c.now.fight ? kFightPollMs : kReadyPollMs, kReadyPollMs, kPollCapMs);
	if (ok) g_c.unknown = false;
}

std::string FightPath(int64_t fight, const char *tail)
{
	return "/v1/clans/fights/" + std::to_string(static_cast<long long>(fight)) + tail;
}

void AnswerThread(int64_t fight, bool accept, unsigned request)
{
	HttpReply r;
	const bool ok = Send("POST", FightPath(fight, accept ? "/accept" : "/decline"), "", request, r);
	if (ok) LogI("league", "clans: battle %lld %s", static_cast<long long>(fight), accept ? "accepted" : "declined");
	else LogW("league", "clans: could not %s battle %lld (%s)", accept ? "accept" : "decline", static_cast<long long>(fight), r.Describe().c_str());
	std::lock_guard<std::mutex> lock(g_mx);
	g_c.answering = false;
	g_c.nextPoll = ok ? g_c.nextPoll : GetTickCount();
	if (!ok) Notice(Tr(FailureText(r)), true);
}

void RegisterThread(int64_t fight, uint64_t lobby, unsigned request)
{
	Json body = Json::MakeObject();
	body.Set("lobby", Json::MakeString(std::to_string(lobby)));
	HttpReply r;
	const bool ok = Send("PUT", FightPath(fight, "/room"), body.Dump(), request, r);
	std::lock_guard<std::mutex> lock(g_mx);
	if (fight != g_c.now.fight) return;
	g_c.registering = false;
	if (ok) {
		g_c.registerFails = 0;
		g_c.roomLobby = lobby;
		LogI("room", "clans: room %llu registered for battle %lld", lobby, static_cast<long long>(fight));
		return;
	}
	g_c.registerFails++;
	g_c.registerStopped = !LeagueRetriable(r.status);
	g_c.registerAt = GetTickCount() + RetryDelayMs(r, g_c.registerFails, 0, 3000, kRegisterCapMs);
	LogW("league", "clans: the server did not take the room (%s)%s", r.Describe().c_str(), g_c.registerStopped ? "; not asked again" : "");
}

// `ready`: -1 says nothing of it, 0 not ready, 1 ready in the room.
void PresenceThread(int64_t fight, bool started, int ready, unsigned request)
{
	Json body = Json::MakeObject();
	if (started) body.Set("started", Json::MakeBool(true));
	if (ready >= 0) body.Set("ready", Json::MakeBool(ready == 1));
	HttpReply r;
	if (Send("POST", FightPath(fight, "/presence"), body.Dump(), request, r)) return;
	LogD("league", "clans: the presence in battle %lld was not taken (%s)", static_cast<long long>(fight), r.Describe().c_str());
	std::lock_guard<std::mutex> lock(g_mx);
	if (fight != g_c.now.fight) return;
	// Told again at the next change or check.
	if (ready >= 0) g_c.readyTold = -1;
	if (started) g_c.presenceNext = GetTickCount() + RetryDelayMs(r, 1, kPresenceMs, 5000, kPresenceMs);
}

void UnreadyThread(int64_t challenge, unsigned request)
{
	HttpReply r;
	const bool ok = Send("POST", "/v1/clans/challenges/" + std::to_string(static_cast<long long>(challenge)) + "/unready", "", request, r);
	std::lock_guard<std::mutex> lock(g_mx);
	g_c.leaving = false;
	g_c.changed = true;
	// The server forgets a player who no longer asks.
	if (!ok) g_c.now = ClanNow();
}

// Under g_mx.
bool Playing()
{
	return g_c.started && GetTickCount() - g_c.playedAt < kPlayingMs && InGame();
}

}

namespace leagueclient_impl {

void ClanFightTick(bool linked, bool searching)
{
	const DWORD now = GetTickCount();
	const std::string own = linked ? OwnId() : std::string();
	std::lock_guard<std::mutex> lock(g_mx);
	if (own != g_c.steamId) {
		const unsigned sent = g_c.sent, serial = g_c.foundSerial;
		g_c = State();
		g_c.steamId = own;
		g_c.sent = g_c.shown = sent + 1;
		g_c.foundSerial = serial;
	}
	if (own.empty() || (!g_c.now.challenge && !g_c.unknown)) return;
	const bool playing = Playing();
	if (!InGame()) g_c.inside = false;
	if (now - g_c.lastCheck > 500) {
		g_c.lastCheck = now;
		if (g_c.now.meReady && !g_c.now.fight && !playing && !g_c.leaving) {
			// In something else the player cannot be called to a battle.
			const OnlineRoom room = SteamCurrentRoom();
			LeagueMatchKind kind = LeagueMatchKind::Normal;
			int64_t id = 0;
			const bool elsewhere = room.id && !(LeagueParseRoomTag(room.info.leagueTag, kind, id) && kind == LeagueMatchKind::Clan);
			if (searching || elsewhere || (InGame() && !g_c.inside)) {
				g_c.leaving = true;
				Notice(Tr("You are not ready for your clan's battle any more: you are in another game."));
				LogI("league", "clans: not ready any more (%s)", searching ? "searching a ranked match" : elsewhere ? "in another room" : "in another game");
				SafeThread(UnreadyThread, g_c.now.challenge, Asked()).detach();
			}
		}
	}
	if (!playing && !g_c.polling && static_cast<int>(now - g_c.nextPoll) >= 0) {
		g_c.polling = true;
		SafeThread(PollThread, Asked()).detach();
	}
	if (Live() && g_c.now.ticket.host == own && g_c.wantLobby && g_c.roomLobby != g_c.wantLobby && !g_c.registering && !g_c.registerStopped && static_cast<int>(now - g_c.registerAt) >= 0) {
		g_c.registering = true;
		SafeThread(RegisterThread, g_c.now.fight, g_c.wantLobby, Asked()).detach();
	}
}

bool ClanFightChanged()
{
	std::lock_guard<std::mutex> lock(g_mx);
	const bool changed = g_c.changed;
	g_c.changed = false;
	return changed;
}

void ClanFightKnown(int64_t fight)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (!fight || g_c.now.fight == fight || g_c.unknown) return;
	g_c.unknown = true;
	g_c.nextPoll = GetTickCount();
}

void ClanNowTake(const Json &answer)
{
	ClanNow now;
	if (!ParseClanNow(answer.Get("now"), OwnId(), now)) return;
	std::lock_guard<std::mutex> lock(g_mx);
	Take(now, Asked());
	g_c.nextPoll = GetTickCount() + (now.fight ? 0 : kReadyPollMs);
}

std::vector<LeagueDuoNotice> ClanFightNotices()
{
	std::lock_guard<std::mutex> lock(g_mx);
	std::vector<LeagueDuoNotice> out;
	out.swap(g_c.notices);
	return out;
}

void ClanFightOverlay(LeagueRankedView &v)
{
	std::lock_guard<std::mutex> lock(g_mx);
	v.foundSerial += g_c.foundSerial;
	if (g_c.calledOff) v.calledOff = g_c.calledOff;
	if (!Following()) return;
	const ClanNow &n = g_c.now;
	const LeagueMatchTicket &t = n.ticket;
	switch (t.status) {
	case LeagueMatchStatus::Accepting: v.phase = n.accepted ? LeagueRankedPhase::Accepted : LeagueRankedPhase::Found; break;
	case LeagueMatchStatus::Ready: v.phase = LeagueRankedPhase::Ready; break;
	case LeagueMatchStatus::Playing: v.phase = LeagueRankedPhase::Playing; break;
	default: return;
	}
	v.clan.on = true;
	v.clan.own = n.own;
	v.clan.rival = n.rival;
	v.clan.size = n.size;
	v.clan.bestOf = n.bestOf;
	v.clan.no = n.no;
	v.clan.wins = n.wins;
	v.clan.losses = n.losses;
	v.clan.province = n.province;
	v.clan.attacking = n.attacking;
	v.matchId = t.id;
	v.searchQueue = kLeagueQueueTeam;
	v.partnerSearch = false;
	v.practiceBot = false;
	v.found = LeagueQueueAnswer();
	v.found.status = LeagueQueueStatus::Found;
	v.found.queue = kLeagueQueueTeam;
	v.found.matchId = t.id;
	v.found.map = t.map;
	v.found.acceptBy = t.acceptBy;
	v.found.accepted = n.accepted;
	v.found.teams = t.teams;
	v.found.mySide = t.mySide;
	v.ticketLoaded = true;
	v.ticket = t;
	v.ticket.queue = kLeagueQueueTeam;
	v.me = v.opponent = LeaguePlayerCard();
	if (const LeaguePlayerCard *p = LeagueTicketCard(t, g_c.steamId)) v.me = *p;
	v.host = t.host == g_c.steamId;
	v.roomRegistered = g_c.roomLobby != 0;
	v.startedHere = g_c.started == n.fight;
	v.answering = g_c.answering;
	v.abandoning = false;
	v.notice.clear();
}

unsigned ClanFightSerial()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return g_c.foundSerial;
}

bool ClanFightOn()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return Following();
}

void ClanFightAnswer(bool accept)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (!Following() || g_c.now.ticket.status != LeagueMatchStatus::Accepting || g_c.now.accepted || g_c.answering) return;
	g_c.answering = true;
	SafeThread(AnswerThread, g_c.now.fight, accept, Asked()).detach();
}

void ClanFightRoomOpened(uint64_t lobby)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (!lobby || g_c.wantLobby == lobby) return;
	g_c.wantLobby = lobby;
	g_c.registerAt = 0;
	g_c.registerFails = 0;
	g_c.registerStopped = false;
	LogI("room", "clans: room %llu opened for battle %lld", lobby, static_cast<long long>(g_c.now.fight));
}

void ClanFightRetryRoom()
{
	std::lock_guard<std::mutex> lock(g_mx);
	g_c.nextPoll = 0;
	g_c.registerAt = 0;
	g_c.registerStopped = false;
}

void ClanFightInRoom()
{
	std::lock_guard<std::mutex> lock(g_mx);
	const DWORD now = GetTickCount();
	if (!Live() || (g_c.presenceNext && static_cast<int>(now - g_c.presenceNext) < 0)) return;
	g_c.presenceNext = now + kPresenceMs;
	SafeThread(PresenceThread, g_c.now.fight, false, -1, Asked()).detach();
}

void ClanFightReady(bool ready)
{
	std::lock_guard<std::mutex> lock(g_mx);
	const int value = ready ? 1 : 0;
	if (!Live() || g_c.readyTold == value) return;
	g_c.readyTold = value;
	SafeThread(PresenceThread, g_c.now.fight, false, value, Asked()).detach();
}

void ClanFightPlaying(int64_t fight)
{
	std::lock_guard<std::mutex> lock(g_mx);
	const DWORD now = GetTickCount();
	g_c.playedAt = now;
	g_c.inside = true;
	if (g_c.started != fight) {
		g_c.started = fight;
		g_c.presenceNext = 0;
		LogI("league", "clans: the game of battle %lld is on", static_cast<long long>(fight));
	}
	if (g_c.steamId.empty() || (g_c.presenceNext && static_cast<int>(now - g_c.presenceNext) < 0)) return;
	g_c.presenceNext = now + kPresenceMs;
	SafeThread(PresenceThread, fight, true, -1, Asked()).detach();
}

void ClanFightReported(int64_t fight, bool won)
{
	std::lock_guard<std::mutex> lock(g_mx);
	g_c.reported = fight;
	g_c.wonHere = won;
	g_c.nextPoll = 0;
	LogI("league", "clans: battle %lld was played; waiting for the server", static_cast<long long>(fight));
}

bool ClanFightTicket(int64_t fight, LeagueMatchTicket &out)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (!fight || g_c.now.fight != fight) return false;
	out = g_c.now.ticket;
	return true;
}

}

ClanNow ClanNowState()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return g_c.now;
}
