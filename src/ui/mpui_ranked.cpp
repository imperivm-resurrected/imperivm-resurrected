// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "addr/state.h"
#include "core/clanwar.h"
#include "core/league.h"
#include "core/leagueseasons.h"
#include "core/leaguemaps.h"
#include "core/leagueplay.h"
#include "core/leagueranked.h"
#include "core/leagueroomoptions.h"
#include "core/leagueteam.h"
#include "core/log.h"
#include "core/names.h"
#include "core/tournament.h"
#include "game/roomcountdown.h"
#include "hooks/alerts.h"
#include "hooks/dmshim.h"
#include "i18n/tr.h"
#include "mods/modoptions.h"
#include "mods/mods.h"
#include "net/leagueclient.h"
#include "net/leagueclient_clans.h"
#include "net/leagueclient_seasons.h"
#include "net/rejoin.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/gamepage.h"
#include "ui/leaguemapthumb.h"
#include "ui/leaguemastery.h"
#include "ui/leaguemodsprep.h"
#include "ui/leaguerewards.h"
#include "ui/leagueui.h"
#include "ui/modui.h"
#include "ui/profileui.h"

#include "ui/mpui_clans.h"
#include "ui/hovertip.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_league_room.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/mpui_tourney.h"
#include "ui/patronui.h"

using namespace mpui_impl;

namespace mpui_impl {

// When a ranked game ended with its result still to be shown; 0 once it is open.
std::atomic<DWORD> g_rankedReturnAt{0};
// MpUiOpenRanked, for the next tick of the game thread.
std::atomic<bool> g_openRankedAsked{false}, g_openClanAsked{false};

bool RankedReturnPending()
{
	const DWORD at = g_rankedReturnAt.load();
	if (!at) return false;
	if (GetTickCount() - at < 3000) return true;
	g_rankedReturnAt = 0;
	return false;
}

namespace {

const int kOptMapType = 0x1000, kOptMapSize = 0x01000008;

// The staging server's practice bots of a match, by their side in a 2v2 (0 in a 1v1): their seats are the game's AI in the host's room.
std::vector<int> BotSides(const LeagueRankedView &v)
{
	std::vector<int> sides;
	if (!v.ticketLoaded) return sides;
	for (const LeaguePlayerCard &pl : v.ticket.players) {
		if (TourneyIsTestBot(_strtoui64(pl.steamId.c_str(), nullptr, 10))) sides.push_back(pl.team);
	}
	if (sides.empty() && TourneyIsTestBot(_strtoui64(v.opponent.steamId.c_str(), nullptr, 10))) sides.push_back(0);
	return sides;
}

bool BotTicket(const LeagueRankedView &v) { return !BotSides(v).empty(); }

// What the game thread does for a ranked match: the room it made or tried to join, and when.
struct RoomAuto {
	bool init = false;
	DWORD lastRead = 0;
	unsigned foundSerial = 0;
	int64_t match = 0;
	DWORD createdAt = 0, joinAt = 0, kickAt = 0, settingsAt = 0, teamAt = 0;
	int createTries = 0, joinTries = 0;
	uint64_t joinLobby = 0;
	bool warned = false, settingsLogged = false, mapWarned = false, textWarned = false;
	// The room's retries gave up and the match was called off; the called-off match whose room this computer left.
	bool abandoned = false;
	int64_t leftCalledOff = 0;
	// The match whose room the player left by hand: no room is made or joined for it again until they ask (Go to the room).
	int64_t userLeft = 0;
	std::map<int, DWORD> setAt;
	// The room under the panel (RankedRoomHidden): which one and since when, the slot kept as the panel chose, the player made ready (once;
	// again, a few times, after their team's change made them not ready), the host's room holding the league's options and map, and the
	// panel's last Ready.
	uint64_t panelRoom = 0;
	DWORD shownAt = 0, readyAt = 0;
	LeagueSlotKeep slot;
	bool readySent = false, roomHeld = false;
	int rearms = 0;
	// Ready is only ever the player's: whether they pressed the panel's button in this room, the last state logged, and the readies
	// that came without it, taken back (a few times at most).
	bool pressed = false;
	int lastReady = -1, undone = 0;
	DWORD undoneAt = 0;
	// The players whose Steam invitation is not told (SteamQuietInvitesFrom).
	std::vector<uint64_t> quiet;
};
RoomAuto g_auto;

bool InGame()
{
	return *reinterpret_cast<void **>(addr::kGame) != nullptr;
}

// Lower-case letters and digits only, the accents of Spanish and Italian taken off and everything else a single space.
std::string Plain(const std::string &s)
{
	static const std::pair<const char *, char> kAccents[] = {{"\xC3\xA1", 'a'}, {"\xC3\xA9", 'e'}, {"\xC3\xAD", 'i'}, {"\xC3\xB3", 'o'}, {"\xC3\xBA", 'u'},
		{"\xC3\xB1", 'n'}, {"\xC3\xA0", 'a'}, {"\xC3\xA8", 'e'}, {"\xC3\xAC", 'i'}, {"\xC3\xB2", 'o'}, {"\xC3\xB9", 'u'}};
	std::string out;
	for (size_t i = 0; i < s.size();) {
		bool done = false;
		for (const auto &a : kAccents) {
			if (s.compare(i, 2, a.first) == 0) {
				out += a.second;
				i += 2;
				done = true;
				break;
			}
		}
		if (done) continue;
		const unsigned char c = static_cast<unsigned char>(s[i++]);
		if (isalnum(c)) out += static_cast<char>(tolower(c));
		else if (!out.empty() && out.back() != ' ') out += ' ';
	}
	while (!out.empty() && out.back() == ' ') out.pop_back();
	return out;
}

// Under g_lock, on the game thread: one change of the room at most every 3 s per option, so the host never fights the game.
bool Due(int id)
{
	const DWORD now = GetTickCount();
	auto it = g_auto.setAt.find(id);
	if (it != g_auto.setAt.end() && now - it->second < 3000) return false;
	g_auto.setAt[id] = now;
	return true;
}

// The ticket's map type or size, by the game's id behind each item (core/leaguemaps.h); by the item's text only when the ids can't
// be read, which is logged. A size the chosen type does not offer waits until the type is right.
bool SetMapItem(const GameRoomSnapshot &g, int id, const std::string &want)
{
	for (const GameRoomOption &o : g.options) {
		if (o.id != id || o.checkbox) continue;
		bool byText = false;
		const int k = LeagueMapItemFor(o.keys, o.items, o.itemDisabled, want, byText);
		if (k < 0) {
			if (id == kOptMapType && !g_auto.mapWarned) {
				g_auto.mapWarned = true;
				std::string items;
				for (size_t i = 0; i < o.items.size(); i++) items += (i ? ", " : "") + o.items[i] + (i < o.keys.size() && !o.keys[i].empty() ? "=" + o.keys[i] : "");
				LogW("league", "ranked: the season's map \"%s\" is not among the room's map types (%s)", want.c_str(), items.c_str());
			}
			return true;
		}
		if (byText && !g_auto.textWarned) {
			g_auto.textWarned = true;
			LogW("league", "ranked: no map id behind the room's items; \"%s\" picked by its name (\"%s\")", want.c_str(), o.items[k].c_str());
		}
		if (o.sel != k && Due(id)) {
			GameRoomSetOption(id, k);
			Predict(kPredOptSel, id, k);
		}
		return o.sel == k;
	}
	return true;
}

// The host keeps the room as the server's ticket says: map and size, and every other option from the season's settings and the
// league's defaults (core/leagueroomoptions.h), whatever the host's last room had. Put back every second, until the game starts. True
// once the room has all of it.
bool ApplySettings(const LeagueRankedView &v)
{
	const LeagueMatchTicket &t = v.ticket;
	GameRoomSnapshot g = GameRoomGet();
	if (!g.active || !g.host || !g.online || g.busy) return false;
	// The game type is the season's (gameType in its settings): elimination when it names none, or one the room's content lacks.
	LeagueRoomRequest want = LeagueRoomRequestOf(t.settings);
	// A battle for a province is fought in its time of year.
	if (v.clan.on && v.clan.province >= 0) want.climate = WarProvinces()[static_cast<size_t>(v.clan.province)].season;
	bool held = LeagueRoomApply(LeagueRoomOptionsFor(want), g, g_s.room.id, v.clan.on ? "clan battle" : "ranked");
	// The type first: the sizes the game offers depend on it.
	if (!t.map.name.empty()) held = SetMapItem(g, kOptMapType, t.map.name) && held;
	if (!t.map.size.empty()) held = SetMapItem(g, kOptMapSize, t.map.size) && held;
	if (!g_auto.settingsLogged) {
		g_auto.settingsLogged = true;
		LogI("league", "ranked: the room takes the league's options (map %s %s, preset %s)", t.map.name.c_str(), t.map.size.c_str(),
			t.settings.preset.empty() ? "competitive" : t.settings.preset.c_str());
	}
	return held;
}

// The ticket is of a 2v2: its queue, or its two sides.
bool TeamTicket(const LeagueMatchTicket &t)
{
	return LeagueQueueIsTeam(t.queue) || !t.teams.empty();
}

// This player's side in the ticket of a 2v2 (1 or 2); 0 when it does not say.
int MySide(const LeagueRankedView &v)
{
	if (v.ticket.mySide) return v.ticket.mySide;
	return LeagueSideOf(LeagueTicketTeams(v.ticket), std::to_string(SteamOwnId()));
}

// The host's Steam room for a ranked match: unlisted (entered by its id, which the server gives the match's players, and listed nowhere;
// whoever is not of the match is put out), so a player who drops comes back to it with the rejoin; two players (four in a 2v2, whose "mode" tells
// every computer what the game is), the league's tag, and spectators with the season's delay in a room anyone can find.
void CreateRoom(const LeagueRankedView &v)
{
	OnlineCreateSettings s;
	const std::string me = !v.me.name.empty() ? v.me.name : SteamOnlinePlayerName();
	const bool team = TeamTicket(v.ticket);
	if (v.clan.on) s.name = TrFmt("%s vs %s", v.clan.attacking ? std::vector<std::string>{v.clan.own.name, v.clan.rival.name} : std::vector<std::string>{v.clan.rival.name, v.clan.own.name});
	else if (team) {
		const std::vector<LeagueMatchTeam> teams = LeagueTicketTeams(v.ticket);
		const LeaguePlayerCard *partner = LeagueTeamPartner(teams, std::to_string(SteamOwnId()));
		s.name = TrFmt("Ranked 2 vs 2: %s and %s", {me, partner && !partner->name.empty() ? partner->name : Tr("your partner")});
	}
	else {
		const std::string other = !v.opponent.name.empty() ? v.opponent.name : Tr("your opponent");
		s.name = TrFmt("Ranked: %s vs %s", {me, other});
	}
	s.map = !v.ticket.map.name.empty() ? v.ticket.map.name : std::string("Chosen in the room");
	s.mode = v.clan.on ? kClanWarRoomMode : team ? kLeagueTeamRoomMode : "Ranked 1v1";
	s.maxPlayers = v.clan.on ? 2 * v.clan.size : team ? 4 : 2;
	s.visibility = 2;
	const int delay = v.ticket.settings.specDelay;
	s.spectators = delay != 0;
	s.specDelay = delay > 0 ? delay : 120;
	s.specVisibility = 0;
	s.leagueTag = LeagueRankedRoomTag(v.matchId);
	g_s.hostSave = SaveEntry();
	g_s.hostSavePublished = false;
	g_s.savePlayersRead = false;
	g_s.savePlayers.clear();
	g_s.savePlaced.clear();
	g_s.createSave = -1;
	g_s.createSpec = !s.spectators ? 0 : s.specDelay <= 30 ? 1 : s.specDelay <= 60 ? 2 : 3;
	SteamCreateLobby(s);
	g_s.roomLimit = s.maxPlayers;
	g_s.autoHost = true;
	g_s.connecting = true;
	g_s.connectStart = GetTickCount();
	LogI("league", "ranked: creating the room of match %lld", static_cast<long long>(v.matchId));
}

void SetOwnTeam(const LeagueRankedView &v)
{
	const int side = MySide(v);
	const GameRoomSnapshot g = GameRoomGet();
	if (!g.active || !g.online || g.busy || side <= 0 || side >= g.teamChoices || g.localSlot < 0 || g.localSlot > 7) return;
	const GameRoomSlot &slot = g.slots[g.localSlot];
	if (slot.team == side) return;
	if (LocalReady(g)) {
		if (Due(-3)) {
			GameRoomToggleReady("ranked team change");
			// The panel makes the player ready again once they are in their team; a few times at most, or a team the game won't keep loops.
			if (g_auto.rearms < 6) {
				g_auto.rearms++;
				g_auto.readySent = false;
			}
		}
		return;
	}
	if (!Due(-4)) return;
	GameRoomSetTeam(g.localSlot, side);
	Predict(kPredTeam, g.localSlot, side);
	LogI("league", "ranked 2v2: this player's slot goes to team %d", side);
}

bool InTicket(const LeagueMatchTicket &t, uint64_t id)
{
	const std::string text = std::to_string(id);
	for (const LeaguePlayerCard &p : t.players) {
		if (p.steamId == text) return true;
	}
	return false;
}

void ResetRoom()
{
	const unsigned serial = g_auto.foundSerial;
	const bool init = g_auto.init;
	const int64_t left = g_auto.leftCalledOff;
	std::vector<uint64_t> quiet = std::move(g_auto.quiet);
	g_auto = RoomAuto();
	g_auto.foundSerial = serial;
	g_auto.init = init;
	g_auto.leftCalledOff = left;
	g_auto.quiet = std::move(quiet);
}

bool OwnsRoom()
{
	for (const OnlineMember &m : g_s.room.members) {
		if (m.me && m.owner) return true;
	}
	return false;
}

void OpenRankedTab()
{
	if (!g_s.open) OpenMpMenu(false);
	g_s.view = kViewRanked;
	g_s.ranked.sub = kRankedHub;
}

const int kCreateTries = 3, kJoinTries = 6;
const DWORD kCreateWaitMs = 30000, kJoinWaitMs = 15000;

// The room's own retries gave up: the match is called off, once (the server decides who, if anyone, is at fault).
bool GiveUpRoom(const LeagueRankedView &v)
{
	if (g_auto.abandoned || v.abandoning || !LeagueTicketAbandonable(v.ticket)) return false;
	g_auto.abandoned = true;
	LeagueMatchAbandon(true);
	return true;
}

// The others of the match invite this player to the host's room, which this computer enters by itself: their invitation is not told.
void QuietInvites(const LeagueRankedView &v, bool live)
{
	std::vector<uint64_t> quiet;
	if (live) {
		const std::string own = std::to_string(SteamOwnId());
		for (const LeaguePlayerCard &pl : v.ticket.players) {
			if (pl.steamId != own) quiet.push_back(_strtoui64(pl.steamId.c_str(), nullptr, 10));
		}
	}
	if (quiet == g_auto.quiet) return;
	g_auto.quiet = quiet;
	SteamQuietInvitesFrom(quiet);
}

// The room under the panel (as a cup's room under its match page): what the panel chose goes into the player's slot; the player presses
// Ready themselves.
void PanelStep(const LeagueRankedView &v, DWORD now)
{
	if (!RankedRoomHidden(g_s)) return;
	if (g_auto.panelRoom != g_s.room.id) {
		g_auto.panelRoom = g_s.room.id;
		g_auto.shownAt = now;
		g_auto.slot = LeagueSlotKeep();
		g_auto.readySent = false;
		g_auto.rearms = 0;
		g_auto.pressed = false;
		g_auto.lastReady = -1;
		g_auto.undone = 0;
		LogI("league", "ranked: the room of match %lld waits under its panel", static_cast<long long>(v.matchId));
	}
	const int slot = g_s.game.localSlot;
	if (g_s.game.busy || g_s.inOnlineGame || slot < 0 || slot > 7 || !g_s.game.slots[static_cast<size_t>(slot)].used || now - g_auto.shownAt < 800) return;
	const bool ready = LocalReady(g_s.game);
	if (g_auto.lastReady != (ready ? 1 : 0)) {
		g_auto.lastReady = ready ? 1 : 0;
		LogI("league", "ranked match %lld: this player is %s", static_cast<long long>(v.matchId), ready ? "ready" : "not ready");
	}
	if (ready && !g_auto.pressed && g_auto.undone < 3 && GameRoomCountdownLeftMs() != 0 && now - g_auto.undoneAt > 1500) {
		g_auto.undone++;
		g_auto.undoneAt = now;
		LogW("league", "ranked match %lld: this player became ready without pressing Ready; taken back", static_cast<long long>(v.matchId));
		Predict(kPredReady, slot, 0);
		GameRoomToggleReady("ranked: a ready the player did not press");
		return;
	}
	int race = -1, color = -1;
	uint32_t rgb = 0;
	LeagueSideChoice(race, color, rgb);
	// Ready is the player's own: the panel only keeps the slot as they chose it.
	LeagueSlotKeepStep(g_auto.slot, race, color, rgb, now, "ranked", v.matchId);
}

// A started match this player is not in the game of (it closed on them, or they dropped): they ask the others of the match to let them
// back in, its host first; whoever holds the room now opens it to them (SteamRejoinAllow) and the game is reloaded here.
void RankedRejoin(const LeagueRankedView &v)
{
	if (InGame() || RejoinBusy()) return;
	const std::string own = std::to_string(SteamOwnId());
	std::vector<std::pair<uint64_t, std::string>> others;
	for (const LeaguePlayerCard &pl : v.ticket.players) {
		const uint64_t id = _strtoui64(pl.steamId.c_str(), nullptr, 10);
		if (pl.steamId == own || !id || TourneyIsTestBot(id)) continue;
		const std::string name = pl.name.empty() ? Tr("your opponent") : pl.name;
		if (pl.steamId == v.ticket.host) others.insert(others.begin(), {id, name});
		else others.push_back({id, name});
	}
	if (others.empty()) return;
	LogI("league", "ranked: going back to the game of match %lld", static_cast<long long>(v.matchId));
	RejoinRequest(others.front().first, others.front().second, others);
}

// Both accepted: the host makes the room, the other one joins it as soon as the server knows it. When that fails every time,
// the match is called off.
void RoomStep(const LeagueRankedView &v, DWORD now)
{
	const bool live = (v.phase == LeagueRankedPhase::Ready || v.phase == LeagueRankedPhase::Playing) && v.ticketLoaded && v.matchId;
	QuietInvites(v, live && !v.host);
	if (!live) {
		if (g_auto.match) ResetRoom();
		// A match called off while this computer waited in its room: the room is of no use any more.
		if (v.calledOff && v.calledOff != g_auto.leftCalledOff && g_s.open && !InGame() && g_s.room.id && g_s.room.info.leagueTag == LeagueRankedRoomTag(v.calledOff)) {
			g_auto.leftCalledOff = v.calledOff;
			LogI("league", "ranked: match %lld was called off; leaving its room", static_cast<long long>(v.calledOff));
			if (v.calledOff > 0) ModUiToast("The ranked match was called off, so you left its room.");
			DoAction(kLeave, 0);
		}
		return;
	}
	if (g_auto.match != v.matchId) {
		ResetRoom();
		g_auto.match = v.matchId;
		// The panel of the match found stays up over the Ranked tab while the room is made and waits under it.
		if (g_s.open && !g_s.game.active && !g_s.room.id) g_s.view = kViewRanked;
	}
	if (InGame()) return;
	// A match whose game started is played in that game only: no room is made or joined for it again, or a second game of the same
	// match would start. A player whose game closed goes back to it with the rejoin (Back to the game, RankedRejoin), which the room's
	// owner opens to them; one who already reported it is not here (the queue no longer follows it, RankedGameReported).
	if ((v.ticketLoaded && v.ticket.startedAt) || v.startedHere) return;
	const std::string tag = LeagueRankedRoomTag(v.matchId);
	// The guest may be in the room before its data says what it is for.
	if (g_s.room.id && (g_s.room.info.leagueTag == tag || g_s.room.id == LeagueTicketLobby(v.ticket))) {
		LeagueRankedInRoom();
		// Ready or not, from the panel or the room's own screen: the server gives the room a minute to start.
		if (GameRoomActive() && !g_s.game.busy) LeagueRankedReady(LocalReady(g_s.game));
		if (TeamTicket(v.ticket) && now - g_auto.teamAt > 1000) {
			g_auto.teamAt = now;
			SetOwnTeam(v);
		}
		if (GameRoomActive()) GameRoomKeepPlayerPrefs();
		PanelStep(v, now);
		if (!v.host || !OwnsRoom()) return;
		LeagueRankedRoomOpened(g_s.room.id);
		// Nobody is invited through Steam: the room is unlisted, not private, and each player of the match enters it by the id the league
		// gives them (a Steam invitation showed every one of them Steam's own invitation too). Whoever else comes in is put out.
		if (now - g_auto.kickAt > 1000) {
			g_auto.kickAt = now;
			for (const OnlineMember &m : g_s.room.members) {
				if (m.me || InTicket(v.ticket, m.id)) continue;
				LogW("league", "ranked: %s is not a player of the match; out of the room", m.name.c_str());
				SteamKick(m.id);
			}
		}
		if (now - g_auto.settingsAt > 1000) {
			g_auto.settingsAt = now;
			g_auto.roomHeld = ApplySettings(v);
			// Against the staging server's practice bots the game's AI takes their seats, once the room has the league's options; in a 2v2
			// each one in its bot's team.
			const std::vector<int> bots = BotSides(v);
			if (g_auto.roomHeld && !bots.empty() && g_s.game.active && !g_s.game.busy) {
				std::vector<int> ai;
				int open = -1;
				for (int i = 0; i < 8; i++) {
					const GameRoomSlot &o = g_s.game.slots[static_cast<size_t>(i)];
					if (o.used && o.type == 1) ai.push_back(i);
					else if (open < 0 && i != g_s.game.localSlot && o.type == 0) open = i;
				}
				if (ai.size() < bots.size() && open >= 0) {
					GameRoomSetSlotType(open, 1);
					LogI("league", "ranked match %lld: the game's AI takes a practice bot's seat (%d)", static_cast<long long>(v.matchId), open + 1);
				}
				for (size_t k = 0; k < ai.size() && k < bots.size(); k++) {
					const GameRoomSlot &o = g_s.game.slots[static_cast<size_t>(ai[k])];
					if (bots[k] > 0 && bots[k] < g_s.game.teamChoices && o.team != bots[k]) GameRoomSetTeam(ai[k], bots[k]);
				}
			}
		}
		return;
	}
	if (g_auto.userLeft == v.matchId) return;
	if (g_s.room.id || GameRoomActive()) {
		if (!g_auto.warned) {
			g_auto.warned = true;
			ModUiToast(v.clan.on ? "Your clan's battle is ready: leave this room to play it." : "Your ranked match is ready: leave this room to play it.");
		}
		return;
	}
	if (g_s.connecting || !SteamOnlineReady()) return;
	if (!g_s.open) {
		if (!MainMenuOnTop()) return;
		OpenRankedTab();
	}
	if (v.host) {
		if (g_auto.createdAt && now - g_auto.createdAt < kCreateWaitMs) return;
		if (g_auto.createTries >= kCreateTries) {
			if (GiveUpRoom(v)) {
				LogW("league", "ranked: Steam could not create the room after %d tries; calling the match off", g_auto.createTries);
				ModUiToast(v.clan.on ? "The battle's room could not be made. Press Try again." : "The room of your ranked match could not be made: the match is called off.", true);
			}
			return;
		}
		g_auto.createdAt = now;
		g_auto.createTries++;
		CreateRoom(v);
		return;
	}
	const uint64_t lobby = LeagueTicketLobby(v.ticket);
	if (lobby && g_auto.joinTries >= kJoinTries && now - g_auto.joinAt >= kJoinWaitMs) {
		if (GiveUpRoom(v)) {
			LogW("league", "ranked: could not enter the host's room after %d tries; calling the match off", g_auto.joinTries);
			ModUiToast(v.clan.on ? "Could not enter the battle's room. Press Try again." : "Could not enter the host's room: the ranked match is called off.", true);
		}
		return;
	}
	if (!lobby || g_auto.joinTries >= kJoinTries || (g_auto.joinLobby == lobby && now - g_auto.joinAt < kJoinWaitMs)) return;
	g_auto.joinLobby = lobby;
	g_auto.joinAt = now;
	g_auto.joinTries++;
	// As a join from Discord: the screen enters the host's game by itself once the room is joined.
	LogI("room", "ranked: joining the host's room %llu", lobby);
	SteamJoinLobby(lobby, "");
}

// A match was found: the taskbar flashes and a sound plays even when the game is in the background, and the menu shows the answer.
void CallPlayer()
{
	AlertPlayer(PlayerAlert::MatchFound);
	// Elsewhere in the menus the match is answered in the window of leaguesearchui.
	if (!g_s.open && !InGame() && MainMenuOnTop()) OpenRankedTab();
}

// The record the server sent of the same player elsewhere (the ticket's opponent, the found match), when this card has none.
void TakeStanding(LeaguePlayerCard &into, const LeaguePlayerCard &from)
{
	if (into.standing || !from.standing || (!into.steamId.empty() && !from.steamId.empty() && into.steamId != from.steamId)) return;
	into.standing = true;
	into.wins = from.wins;
	into.losses = from.losses;
	into.glory = from.glory;
	into.place = from.place;
	if (!into.streakKnown && from.streakKnown) {
		into.streakKnown = true;
		into.streak = from.streak;
	}
}

// One side of the match found: avatar, name, record, emblem, rank, Glory and place, and whether they accepted.
// A player's side of the panel: their picture in their season's frame, the patron's laurel, the name (their Steam profile on a click)
// with the vexillum or phalera they wear after it, the record, and the rank.
void PaintSide(Painter &p, const State &st, int x, int y, int w, int h, uint64_t id, const std::string &name, const LeaguePlayerCard &card, bool you, const char *chip,
	bool ok)
{
	const int mx = st.mouseX, my = st.mouseY;
	const LeagueTier tier = card.tier;
	p.Fill(x, y, w, h, pal::raised);
	p.Frame(x, y, w, h, pal::hairline);
	// The state chip in the top corner, so the player and their rank take the rest of the card.
	p.Font(4);
	const int cw = std::min(w / 2, std::max(96, p.CapsWidth(chip, 1) + 28));
	Chip(p, x + w - 20 - cw, y + 20, cw, 26, chip, ok ? pal::ok : pal::textDim, ok ? RGB(0x2a, 0x36, 0x24) : pal::hairline);
	if (card.hidden) {
		// Not said who until everyone accepted: their rank, in the middle of the card.
		DrawLeagueEmblem(p, x + (w - 136) / 2, y + 50, 136, tier);
		Display(p, 46);
		p.raw = true;
		p.TextCaps(x + 20, y + 200, w - 40, 48, RankOrPlacement(tier, card.division), Ink(tier), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
		p.raw = false;
		return;
	}
	const int av = 88, tx = x + 24 + av + 18;
	const LeagueFrame frame = id ? PlayerFrameOf(id) : LeagueFrame();
	if (frame.Shown()) PaintFramedAvatar(p, x + 24, y + 24, av, id, name, frame);
	else {
		Avatar(p, x + 24, y + 24, av, id, name);
		p.Frame(x + 24, y + 24, av, av, you ? pal::red : pal::edge);
	}
	const PatronInfo patron = id ? PatronOf(id) : PatronInfo();
	const LeagueBadge badge = id ? PlayerBadgeOf(id) : LeagueBadge();
	const int ny = y + 54, nh = 32;
	const int laurel = patron.tier != PatronTier::None ? NameLaurelSize(nh) : 0, laurelRoom = laurel ? laurel + kNameLaurelGap : 0;
	int nx = tx;
	const UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
	SelectObject(p.dc, BrandFont(BrandFace::Body, 24, p.s));
	p.raw = true;
	const int voice = VoiceMarkRoom(st, id, p.Hover(x, y, w, h, mx, my));
	if (id) nx += DrawClanTag(p, nx, ny, x + w - 20 - nx, nh, PlayerClanOf(id), p.TextWidth(name) + 4 + laurelRoom + LeagueBadgeRoom(badge) + voice, mx, my);
	const int laurelX = nx;
	nx += laurelRoom;
	const int nameW = std::max(40, std::min(x + w - 20 - nx - LeagueBadgeRoom(badge) - voice, p.TextWidth(name) + 4));
	if (laurel) {
		const int ly = ny + (nh - laurel) / 2;
		DrawPatron(p, laurelX, ly, laurel, nx, ny, nameW, nh, name, patron.tier, fmt);
		PatronHotspot(p, laurelX, ly, laurel, patron, mx, my, kPatronLink);
	}
	else p.Text(nx, ny, nameW, nh, name, pal::text, fmt);
	DrawBadgeAfterName(p, nx, ny, nameW, nh, name, badge, mx, my, id);
	SteamProfileHotspot(p, nx, ny, nameW, nh, name, id, mx, my);
	if (voice) PaintVoiceMark(p, st, nx + nameW + LeagueBadgeRoom(badge) + 6, ny + nh / 2 + 1, id);
	p.raw = false;
	p.Font(3);
	if (card.standing) {
		p.raw = true;
		p.Text(tx, y + 88, x + w - 20 - tx, 22, RecordText(card), pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.raw = false;
	}
	else p.Text(tx, y + 88, x + w - 20 - tx, 22, tier == LeagueTier::None ? "Placement games" : "Ranked 1 vs 1", pal::caption);
	const int em = std::min(120, h - 150), ey = y + h - 20 - em;
	DrawLeagueEmblem(p, x + 24 + (av - em) / 2, ey, em, tier);
	const int rx = x + 24 + std::max(av, em) + 18;
	SelectObject(p.dc, BrandFont(BrandFace::Display, 46, p.s));
	p.raw = true;
	const bool standing = card.standing && tier != LeagueTier::None;
	p.TextCaps(rx, ey + em / 2 - (standing ? 40 : 24), x + w - 20 - rx, 48, RankOrPlacement(tier, card.division), Ink(tier), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
	p.raw = false;
	// Glory and place, once the player has a rank: a player in placement has neither yet.
	if (standing) {
		p.Font(0);
		RawText(p, rx, ey + em / 2 + 12, x + w - 20 - rx, 26, StandingText(card), pal::body);
	}
}

// A player's chip on the panel while the match's room is made and played from it.
const char *RoomChip(int state)
{
	return state == 2 ? "Ready" : state == 1 ? "In the room" : "Not in the room yet";
}

// A label over a value, as the room's summary shows its options.
void Fact(Painter &p, int x, int y, int w, const std::string &label, const std::string &value)
{
	p.Font(4);
	p.TextCaps(x, y, w, 16, label, pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 2);
	p.Font(0);
	p.Text(x, y + 20, w, 26, value, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

}

bool RankedPanelOpen(const State &st)
{
	const LeagueRankedView &v = st.ranked.view;
	if ((v.phase != LeagueRankedPhase::Ready && v.phase != LeagueRankedPhase::Playing) || !v.matchId) return false;
	if (st.view != kViewRanked || st.ranked.panelOff == v.matchId || st.inOnlineGame || st.ranked.resultOpen) return false;
	if (v.ticketLoaded && v.ticket.startedAt && !st.room.id) return false;
	if (!st.room.id) return !st.game.active;
	if (st.room.info.spectate) return false;
	return st.room.info.leagueTag == LeagueRankedRoomTag(v.matchId) || (v.ticketLoaded && st.room.id == LeagueTicketLobby(v.ticket));
}

void RankedReadyPressed()
{
	g_auto.pressed = true;
}

bool RankedRoomHidden(const State &st)
{
	return st.game.active && RankedPanelOpen(st);
}

bool RankedRoomLeaving(const State &st)
{
	if (st.room.info.spectate || !RankedRoomLocked(st)) return false;
	const LeagueRankedView &v = st.ranked.view;
	const bool live = (v.phase == LeagueRankedPhase::Ready || v.phase == LeagueRankedPhase::Playing) && v.matchId &&
		st.room.info.leagueTag == LeagueRankedRoomTag(v.matchId);
	return !live;
}

int RankedRoomStateOf(const State &st, uint64_t id)
{
	if (TourneyIsTestBot(id)) return st.room.id && st.game.active ? 2 : 0;
	if (!st.room.id || !id) return 0;
	for (const OnlineMember &m : st.room.members) {
		if (m.id != id) continue;
		if (!st.game.active) return 1;
		for (const GameRoomSlot &s : st.game.slots) {
			if (s.used && s.ready && (m.me ? s.local : PlayerNameMatches(s.name, m.name))) return 2;
		}
		return 1;
	}
	return 0;
}

void PaintRankedPanelFoot(Painter &p, const State &st, int dx, int dw, int by)
{
	const int mx = st.mouseX, my = st.mouseY;
	const LeagueRankedView &v = st.ranked.view;
	const int mid = dx + dw / 2;
	// The civilization and colour the player takes into the room: one choice with the cups', kept for the next matches.
	const bool inRoom = st.room.id && st.game.active;
	const bool starting = st.startingCover || st.inOnlineGame || GameRoomCountdownLeftMs() == 0;
	// Ready locks the choice: "Not ready" opens it again.
	UseScreenFonts(p);
	PaintLeagueSidePicker(p, st, dx + 32, by, 320, !(inRoom && LocalReady(st.game)) && !starting);
	UseSharedFonts(p);
	if (inRoom && LocalReady(st.game)) Ghost(p, mid - 170, by, 340, 56, "Not ready", kRkReady, !starting && !v.abandoning, mx, my);
	else {
		p.fonts[5] = BrandFont(BrandFace::Display, 32, p.s);
		p.Button(mid - 170, by, 340, 56, "Ready", kRankedAct, kRkReady, mx, my, inRoom && !starting && !v.abandoning, true, 5);
		UseSharedFonts(p);
	}
	// Calling the match off, with the server's rules; and the room's own screen, for a player who wants it.
	const int rw = 260, rx = dx + dw - 32 - rw;
	const bool canCallOff = v.ticketLoaded && LeagueTicketAbandonable(v.ticket) && !v.abandoning;
	// A clan's battle is not called off: who is not in it loses it.
	if (!v.clan.on) Ghost(p, rx, by, rw, 44, v.abandoning ? "Cancelling..." : "Cancel match", kRkAbandon, canCallOff && !starting, mx, my);
	if (!v.clan.on && canCallOff && !starting) HoverTip(p, rx, by, rw, 44, mx, my, Tr("Cancel match"), Tr("In the first minute you lose 30 Glory, and you can't search for a few minutes."));
	// Before the room is in, the room made or looked for again.
	if (!inRoom) Ghost(p, rx, v.clan.on ? by + 8 : by + 52, rw, v.clan.on ? 40 : 28, "Try again", kRkRoom, !st.connecting && !v.abandoning, mx, my);
}

void RankedRoomLeftByUser()
{
	if (!g_auto.match) return;
	g_auto.userLeft = g_auto.match;
	g_s.ranked.panelOff = g_auto.match;
	LogI("league", "ranked: the player left the room of match %lld; it is not made again until they ask", static_cast<long long>(g_auto.match));
	ModUiToast(g_auto.match < 0 ? "You left the battle's room. Go back to it, or your clan loses the battle." : "You left your ranked match's room. Go back to it, or cancel the match, from Ranked.");
}

bool RankedRoomLocked(const State &st)
{
	LeagueMatchKind kind = LeagueMatchKind::Normal;
	int64_t id = 0;
	return st.room.id && LeagueParseRoomTag(st.room.info.leagueTag, kind, id) && (kind == LeagueMatchKind::Ranked || kind == LeagueMatchKind::Clan);
}

bool RankedLobby(const OnlineLobby &g)
{
	LeagueMatchKind kind = LeagueMatchKind::Normal;
	int64_t id = 0;
	return LeagueParseRoomTag(g.listTag, kind, id) && kind == LeagueMatchKind::Ranked;
}

bool ClanWarLobby(const OnlineLobby &g)
{
	LeagueMatchKind kind = LeagueMatchKind::Normal;
	int64_t id = 0;
	return g.mode == kClanWarRoomMode || (LeagueParseRoomTag(g.listTag, kind, id) && kind == LeagueMatchKind::Clan);
}

bool RankedRoomAction(int action, int arg)
{
	if (!RankedRoomLocked(g_s)) return false;
	switch (action) {
	case kGOptToggle:
	case kGSiteToggle:
	case kGRuleToggle:
	case kGTeam:
	case kGKick:
	case kGKickJoining:
	case kGSeat:
	case kGMove:
	case kGMoveTo:
	case kGSwapAsk:
	case kGSlotType:
	case kInvite:
	case kGSpeedSlider:
	case kSetupOpenLoad:
	case kSetupLoad:
	case kFieldRoomName: return true;
	case kGDropOpen: {
		const int kind = arg & kDropKindMask;
		return kind == kDropOption || kind == kDropPreset || kind == kDropSites || kind == kDropModOption || kind == kDropSpectators ||
			kind == kDropSlot || kind == kDropTeam || kind == kDropAi;
	}
	default: return false;
	}
}

namespace {

void OpenDispute(int64_t matchId)
{
	RankedScreen &r = g_s.ranked;
	if (matchId <= 0 || r.view.disputeBusy) return;
	r.disputeMatch = matchId;
	r.disputeText.clear();
	FocusField(kRankedField);
}

}

std::string &RankedFieldText()
{
	// The field is the report's or the friend's to invite while their dialog is open, and the leaderboard's search otherwise.
	if (g_s.ranked.inviteOpen) return g_s.ranked.inviteSearch;
	return g_s.ranked.disputeMatch ? g_s.ranked.disputeText : g_s.ranked.boardSearch;
}

void RankedFieldEnter()
{
	RankedScreen &r = g_s.ranked;
	if (r.inviteOpen) {
		g_s.pages[kPagesFriends] = 0;
		g_s.focus = kNoField;
		return;
	}
	if (!r.disputeMatch) {
		RankedBoardAsk(0, false);
		g_s.focus = kNoField;
		return;
	}
	std::string text = r.disputeText;
	while (!text.empty() && text.back() == ' ') text.pop_back();
	while (!text.empty() && text.front() == ' ') text.erase(text.begin());
	if (text.size() < 4) {
		ModUiToast("Say in a few words what went wrong.");
		FocusField(kRankedField);
		return;
	}
	LeagueMatchDispute(r.disputeMatch, text);
	r.disputeMatch = 0;
	r.disputeText.clear();
	g_s.focus = kNoField;
}

void PaintRankedDispute(Painter &p, const State &st)
{
	const int mx = st.mouseX, my = st.mouseY;
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 620, 290, "Report a problem", pal::redText);
	DialogText(p, d, 64, "Tell the league in a few words what went wrong with this game. The result stays as it is; the team reviews the game.",
		pal::textDim, 3);
	PaintEditField(p, d.BodyX(), d.y + 136, d.BodyW(), 40, st.ranked.disputeText, Tr("What happened?"), st.focus == kRankedField, false, st.edit,
		kFieldRanked);
	DialogButtons(p, d, {{"Send", kRankedAct, kRkDisputeSend, true, !st.ranked.view.disputeBusy}, {"Cancel", kRankedAct, kRkDisputeCancel}}, mx, my);
}

void PaintRankedContent(Painter &p, const State &st)
{
	const RankedScreen &r = st.ranked;
	const std::string label = r.contentProfile.empty() ? std::string() : ModsProfileLabel(r.contentProfile);
	const std::string name = !r.contentName.empty() ? r.contentName : label;
	std::string text = Tr("This season uses other content: change your content profile.");
	if (!name.empty() && r.contentSwitchable) {
		text = TrFmt("This season is played with \"%s\". Your content profile \"%s\" has it: switch to it and the search starts.", {name, label});
	}
	else if (!name.empty() && !label.empty()) {
		text = TrFmt("This season is played with \"%s\". Activate the content profile \"%s\" in Content and restart the game to search.", {name, label});
	}
	else if (!name.empty()) text = TrFmt("This season is played with \"%s\". Install it, activate it in Content and restart the game to search.", {name});
	p.Font(0);
	p.raw = true;
	const int textH = p.Measure(620 - 48, text);
	p.raw = false;
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 620, std::max(220, 60 + 16 + textH + 24 + kDialogBtnH + 16), "The season's content", pal::redText);
	p.raw = true;
	DialogText(p, d, 76, text, pal::text, 0);
	p.raw = false;
	if (r.contentSwitchable) {
		DialogButtons(p, d, {{"Switch to the season's content", kRankedAct, kRkContentSwitch, true}, {"Close", kRankedAct, kRkContentClose}}, st.mouseX, st.mouseY);
	}
	else DialogButtons(p, d, {{"Close", kRankedAct, kRkContentClose, true}}, st.mouseX, st.mouseY);
}

namespace {

// The public profile of a player of the leaderboard, with the name the leaderboard has while the league answers.
void OpenProfile(const RankedScreen &r, const std::string &steamId)
{
	const uint64_t id = _strtoui64(steamId.c_str(), nullptr, 10);
	if (!id) return;
	const LeagueBoardRow *row = LeagueBoardFind(r.view.page, steamId);
	if (!row) row = LeagueBoardFind(r.view.around, steamId);
	if (!row) row = LeagueBoardFind(r.view.top, steamId);
	ProfileUiOpenPublic(id, row ? row->name : std::string());
}

void RankedProfileAction(int arg)
{
	const RankedScreen &r = g_s.ranked;
	const std::string own = std::to_string(SteamOwnId());
	if (arg == kRkProfile) OpenProfile(r, r.boardPick.empty() ? own : r.boardPick);
	else if (arg == kRkProfileMe) OpenProfile(r, own);
	else if (arg >= kRkBadgeProfile) ProfileUiOpenPublic(LeagueBadgeClickedId(arg), std::string());
	else if (arg >= kRkProfileTop) {
		const size_t i = static_cast<size_t>(arg - kRkProfileTop);
		if (i < r.view.top.rows.size()) OpenProfile(r, r.view.top.rows[i].steamId);
	}
}

}

void RankedHistoryTurn(int page)
{
	RankedScreen &r = g_s.ranked;
	const int at = static_cast<int>(r.historyBack.size());
	if (r.view.historyLoading || page < 0 || page == at) return;
	if (page > at) {
		if (!r.view.historyLoaded || !r.view.history.more) return;
		r.historyBack.push_back(r.view.historyBefore);
		LeagueHistoryRequest(LeagueHistoryNextBefore(r.view.history));
		return;
	}
	const int64_t before = r.historyBack[static_cast<size_t>(page)];
	r.historyBack.resize(static_cast<size_t>(page));
	LeagueHistoryRequest(before);
}

void RankedAction(int arg)
{
	RankedScreen &r = g_s.ranked;
	if (arg >= kRkProfile && arg < kRkProfileArgEnd) {
		RankedProfileAction(arg);
		return;
	}
	if (arg >= kRkGameHistory && arg < kRkGameArgEnd) {
		const auto open = [](const std::vector<LeagueHistoryGame> &games, int i) {
			if (i < static_cast<int>(games.size()) && games[static_cast<size_t>(i)].id) GamePageOpenMatch(games[static_cast<size_t>(i)].id);
		};
		if (arg >= kRkGameCard) {
			const std::string pick = r.boardPick.empty() ? std::to_string(SteamOwnId()) : r.boardPick;
			open(LeaguePlayerState(pick, r.boardSeason, r.view.queue).card.recent, arg - kRkGameCard);
		}
		else if (arg >= kRkGameRecent) open(r.view.recent, arg - kRkGameRecent);
		else open(r.view.history.games, arg - kRkGameHistory);
		return;
	}
	if (arg >= kRkBadgeEnd && arg < kRkTeamArgEnd) {
		RankedTeamAction(arg);
		return;
	}
	if (arg >= kRkArgEnd) {
		RankedSeasonAction(arg);
		return;
	}
	if (arg >= kRkDisputeHistory && arg < kRkArgEnd) {
		const size_t i = static_cast<size_t>(arg - kRkDisputeHistory);
		if (i < r.view.history.games.size()) OpenDispute(r.view.history.games[i].id);
		return;
	}
	if (arg >= kRkMastery && arg < kRkRow) {
		const std::vector<LeagueCivMastery> shown = LeagueMasteryShown(LeagueMeShared()->me);
		const size_t i = static_cast<size_t>(arg - kRkMastery);
		if (i < shown.size()) r.masteryCiv = shown[i].civ;
		return;
	}
	if (arg >= kRkRow && arg < kRkDisputeHistory) {
		const size_t row = static_cast<size_t>(arg - kRkRow);
		if (row < r.view.page.rows.size()) r.boardPick = r.view.page.rows[row].steamId;
		return;
	}
	switch (arg) {
	case kRkHistory:
		r.sub = kRankedHistory;
		r.historyBack.clear();
		LeagueHistoryRequest(0);
		break;
	case kRkDisputeResult: OpenDispute(r.view.result.game.matchId); break;
	case kRkDisputeSend: RankedFieldEnter(); break;
	case kRkDisputeCancel:
		r.disputeMatch = 0;
		r.disputeText.clear();
		g_s.focus = kNoField;
		break;
	case kRkSearch:
		LeagueQueueJoin();
		break;
	case kRkCancel: LeagueQueueLeave(); break;
	case kRkPracticeBot: LeagueRankedPracticeBot(); break;
	case kRkSurrender: LeagueRankedSurrender(); break;
	case kRkReconnect:
		LogI("league", "ranked: the player asks to reach the league server again");
		LeagueSeasonRefresh(true);
		LeagueMeRefresh(true);
		LeagueBoardRefresh(true);
		LeagueRecentRefresh(true);
		break;
	case kRkAccept: LeagueMatchAnswer(true); break;
	case kRkDecline: LeagueMatchAnswer(false); break;
	case kRkBoard:
		r.sub = kRankedBoard;
		r.boardPick.clear();
		r.boardSeek.clear();
		r.boardSeason = -1;
		r.boardFriends = false;
		r.boardSearch.clear();
		RankedBoardAsk(0, false);
		break;
	case kRkHub: r.sub = kRankedHub; break;
	case kRkGuide: r.sub = kRankedGuide; break;
	case kRkGuideRanks: r.guideTab = 0; break;
	case kRkGuideRules: r.guideTab = 1; break;
	case kRkHubRecent: r.hubMastery = false; break;
	case kRkHubMastery: r.hubMastery = true; break;
	case kRkBoardMe: {
		const int me = r.view.around.me;
		if (me > 0) {
			r.boardSeason = -1;
			r.boardFriends = false;
			r.boardSearch.clear();
			r.boardPick = std::to_string(SteamOwnId());
			RankedBoardAsk(LeagueBoardPageOf(me, RankedBoardRows()), false);
		}
		break;
	}
	case kRkRoom:
		// Back to the game: a started match is never given a room again.
		if (r.view.ticketLoaded && r.view.ticket.startedAt) {
			RankedRejoin(r.view);
			break;
		}
		ResetRoom();
		LeagueRankedRetryRoom();
		r.panelOff = 0;
		g_s.view = kViewRanked;
		break;
	case kRkReady: {
		if (!RankedRoomHidden(g_s)) break;
		const DWORD now = GetTickCount();
		if (g_auto.readyAt && now - g_auto.readyAt < 1500) break;
		g_auto.readyAt = now;
		// From now on ready or not is the player's own choice: the panel does not make them ready again.
		g_auto.readySent = true;
		g_auto.pressed = true;
		Predict(kPredReady, g_s.game.localSlot, LocalReady(g_s.game) ? 0 : 1);
		GameRoomToggleReady("ranked panel button");
		break;
	}
	case kRkHidePanel:
		r.panelOff = r.view.matchId;
		LeagueSideMenuClose();
		// Its clan's page is where a battle comes from.
		if (r.view.clan.on) {
			g_s.view = kViewClans;
			ClansOpen(0);
		}
		LogI("league", "ranked: the player goes back to the hub from the panel of match %lld", static_cast<long long>(r.view.matchId));
		break;
	case kRkShowRoom:
		r.panelOff = r.view.matchId;
		LeagueSideMenuClose();
		LogI("league", "ranked: the player shows the room of match %lld instead of its panel", static_cast<long long>(r.view.matchId));
		break;
	case kRkAbandon: LeagueMatchAbandon(false); break;
	case kRkResultClose:
		r.resultOpen = false;
		r.sub = kRankedHub;
		LeagueRankedResultSeen();
		break;
	case kRkAgain:
		r.resultOpen = false;
		r.sub = kRankedHub;
		LeagueRankedResultSeen();
		LeagueQueueJoin();
		break;
	case kRkResultBoard:
		r.resultOpen = false;
		LeagueRankedResultSeen();
		RankedAction(kRkBoard);
		RankedAction(kRkBoardMe);
		break;
	case kRkSkip:
		r.resultAt = GetTickCount() - 100000;
		r.resultCues = kLeagueCueOutcome | kLeagueCueRank;
		break;
	case kRkSteam:
		// In the Steam overlay's browser, as the account's link opens; in the browser when the overlay is off.
		if (_strtoui64(r.boardPick.c_str(), nullptr, 10)) SteamOpenWebPage("https://steamcommunity.com/profiles/" + r.boardPick);
		break;
	case kRkMasteryClose: r.masteryCiv.clear(); break;
	case kRkContentClose: r.contentOpen = false; break;
	case kRkPrepareMods: {
		const LeagueModsRule &rule = r.view.season.mods;
		if (r.view.phase != LeagueRankedPhase::Idle || !rule.set) break;
		LeagueRankedClearNotice();
		LeagueModsPrepStart(rule, "ranked");
		break;
	}
	case kRkContentSwitch: {
		r.contentOpen = false;
		if (!r.contentSwitchable || r.contentProfile.empty()) break;
		const std::string profile = r.contentProfile;
		ModsSetActiveProfileName(profile);
		ModsApplyWithoutRestart();
		if (ModsRestartNeeded()) {
			LogW("league", "ranked: the content profile \"%s\" needs a restart after all", profile.c_str());
			ModUiToast("The content could not be switched without restarting the game.", true);
			break;
		}
		LogI("league", "ranked: switched to the content profile \"%s\" of the season; searching", profile.c_str());
		LeagueRankedClearNotice();
		ModUiToast(TrFmt("Content profile \"%s\" active: searching.", {ModsProfileLabel(profile)}));
		LeagueQueueJoin();
		break;
	}
	default: break;
	}
}

void RankedFrame()
{
	RankedScreen &r = g_s.ranked;
	const LeagueResultState before = r.view.result.state;
	r.view = LeagueRankedState();
	const LeagueRankedView &v = r.view;
	if (v.disputeSerial != r.disputeSeen) {
		r.disputeSeen = v.disputeSerial;
		if (!v.disputeNotice.empty()) ModUiToast(v.disputeNotice, v.disputeBad);
	}
	// The queue answered that the season needs other content: the dialog offers the profile that has it.
	if (v.wrongContentSerial != r.contentSeen) {
		r.contentSeen = v.wrongContentSerial;
		if (!v.seasonContentKey.empty()) {
			r.contentName = v.seasonContentName;
			r.contentProfile = ModsProfileWithGameplayKey(v.seasonContentKey);
			r.contentSwitchable = !r.contentProfile.empty() && ModsSwitchesWithoutRestart(r.contentProfile);
			r.contentOpen = true;
			LogI("league", "ranked: the season needs other content (%s); profile with it: %s, %s", v.seasonContentName.empty() ? "unnamed" : v.seasonContentName.c_str(),
				r.contentProfile.empty() ? "none" : r.contentProfile.c_str(), r.contentSwitchable ? "switches without a restart" : "needs a restart");
		}
	}
	if (r.contentOpen && g_s.view != kViewRanked) r.contentOpen = false;
	if (g_s.view != kViewRanked || r.sub != kRankedHub || r.resultOpen) r.masteryCiv.clear();
	if (r.inviteOpen && (g_s.view != kViewRanked || LeagueDuoOwnRole() != LeagueDuoRole::Solo)) {
		r.inviteOpen = false;
		if (g_s.focus == kRankedField) g_s.focus = kNoField;
	}
	if (r.disputeMatch && g_s.view != kViewRanked) {
		r.disputeMatch = 0;
		if (g_s.focus == kRankedField) g_s.focus = kNoField;
	}
	// Once its game started, a match's panel never comes back: the menu may open again before the league says the match is over.
	if (g_s.inOnlineGame && v.matchId) r.panelOff = v.matchId;
	// After Accept the panel stays, over the Ranked tab, while the match's room is made and waits under it.
	static int64_t panelMatch = 0;
	if ((v.phase == LeagueRankedPhase::Ready || v.phase == LeagueRankedPhase::Playing) && v.matchId && v.matchId != panelMatch) {
		panelMatch = v.matchId;
		if (!g_s.game.active && !g_s.room.id && !InGame()) g_s.view = kViewRanked;
	}
	// The match found is answered in a dialog over any tab; the room's own screen hides it.
	g_s.searching =(!g_s.game.active && (v.phase == LeagueRankedPhase::Found || v.phase == LeagueRankedPhase::Accepted)) || RankedPanelOpen(g_s);
	g_s.found = g_s.searching;
	if (r.resultOpen && v.result.state == LeagueResultState::None) r.resultOpen = false;
	// The animation starts when the server's verdict arrives, not when the screen opened on "sending".
	if (r.resultOpen && v.result.state == LeagueResultState::Ready && before != LeagueResultState::Ready) {
		r.resultAt = GetTickCount();
		r.resultCues = 0;
	}
	// The sounds of a rated result, each at its moment of the animation.
	const LeagueRankedResult &rated = v.result.answer.ranked;
	const bool disputed = v.result.answer.status == "disputed" || v.result.answer.outcome == "disputed";
	if (r.resultOpen && v.result.state == LeagueResultState::Ready && rated.present && !disputed) {
		const int due = LeagueResultCues(rated, GetTickCount() - r.resultAt) & ~r.resultCues;
		if (due & kLeagueCueOutcome) UiSoundPlay(rated.delta > 0 ? 4 : 5);
		if (due & kLeagueCueRank) UiSoundPlay(LeagueResultKindOf(rated) == LeagueResultKind::Demotion ? 7 : 6);
		r.resultCues |= due;
	}
	if (r.resultOpen) g_s.view = kViewRanked;
	RankedSeasonsFrame();
}

// The season's notices in whatever menu the player is, never in a game: it started, a week is left, the last day. What was told is
// kept with the game's settings, so a restart does not tell it again.
void SeasonNotices(const LeagueRankedView &v)
{
	if (!v.linked) return;
	LeagueSeasonRefresh();
	if (!v.seasonLoaded || InGame()) return;
	static bool loaded = false;
	static LeagueSeasonTold told;
	if (!loaded) {
		loaded = true;
		told.started = GameRoomLoadSetting("LeagueSeasonStartedTold", -1);
		told.weekLeft = GameRoomLoadSetting("LeagueSeasonWeekLeftTold", -1);
		told.lastDay = GameRoomLoadSetting("LeagueSeasonLastDayTold", -1);
	}
	const int64_t now = LeagueServerNowMs();
	const LeagueSeasonNotice n = LeagueSeasonNoticeFor(v.season, now, told);
	if (n == LeagueSeasonNotice::None) return;
	GameRoomSaveSetting("LeagueSeasonStartedTold", told.started);
	GameRoomSaveSetting("LeagueSeasonWeekLeftTold", told.weekLeft);
	GameRoomSaveSetting("LeagueSeasonLastDayTold", told.lastDay);
	const std::string name = LeagueSeasonName(v.season, v.lang);
	if (n == LeagueSeasonNotice::Started) {
		std::string fresh;
		for (const std::string &m : v.season.newMaps) fresh += (fresh.empty() ? "" : ", ") + m;
		if (fresh.empty()) ModUiToast(TrFmt("The ranked season %s has started. Good luck in the queue!", {name}));
		else ModUiToast(TrFmt("The ranked season %s has started with new maps: %s. Good luck in the queue!", {name, fresh}));
	}
	else if (n == LeagueSeasonNotice::WeekLeft) {
		ModUiToast(TrFmt("The ranked season %s ends in %s days: play your last games to earn its rewards.", {name, std::to_string(LeagueDaysLeft(v.season.endsAt, now))}));
	}
	else ModUiToast(TrFmt("Last day of the ranked season %s: it ends in less than 24 hours.", {name}));
}

// The recap of the last season for a player it gave no reward (the ceremony tells the others), once a season: the record, and what the
// vexillum still asked for.
void RecapNotice(const LeagueRankedView &v)
{
	if (!v.linked || InGame()) return;
	LeagueMeRefresh();
	const auto me = LeagueMeShared();
	if (!me || !me->loaded || !me->me.recap.present || me->me.recap.rewarded) return;
	const LeagueRecap &r = me->me.recap;
	static int seen = -2;
	if (seen == -2) seen = GameRoomLoadSetting("LeagueRecapSeen", -1);
	if (seen == r.season) return;
	seen = r.season;
	GameRoomSaveSetting("LeagueRecapSeen", r.season);
	const std::string name = r.name.empty() ? TrFmt("Season %s", {LeagueRoman(r.season)}) : r.name;
	std::string missing;
	if (r.vexGames > 0 && r.vexWins > 0) missing = TrFmt("%s more games and %s more wins", {std::to_string(r.vexGames), std::to_string(r.vexWins)});
	else if (r.vexGames > 0) missing = TrFmt("%s more games", {std::to_string(r.vexGames)});
	else if (r.vexWins > 0) missing = TrFmt("%s more wins", {std::to_string(r.vexWins)});
	const std::string record = TrFmt("The ranked season %s is over: you played %s games and won %s.", {name, std::to_string(r.games), std::to_string(r.wins)});
	ModUiToast(missing.empty() ? record : record + " " + TrFmt("The vexillum needed %s.", {missing}));
}

void RankedGameThreadTick()
{
	const DWORD now = GetTickCount();
	if (now - g_auto.lastRead < 200) return;
	g_auto.lastRead = now;
	const LeagueRankedView v = LeagueRankedState();
	// The screen keeps the room up to date only while it is open.
	const bool matchLive = v.phase == LeagueRankedPhase::Ready || v.phase == LeagueRankedPhase::Playing;
	// The league asked for from another screen (its search pill), and the match ready shown as soon as the player is back in the main menu.
	static int64_t panelShownFor = 0;
	const bool home = !g_s.open && !InGame() && MainMenuOnTop();
	const bool clanAsked = g_openClanAsked.exchange(false);
	if (g_openRankedAsked.exchange(false) || clanAsked) {
		if (home) {
			OpenRankedTab();
			if (clanAsked) ClansOpen(0);
		}
		else if (!g_s.open) ModUiToast("Go back to the main menu to open Multiplayer.");
	}
	if (v.phase == LeagueRankedPhase::Ready && v.matchId && v.matchId != panelShownFor && home && !(v.ticketLoaded && v.ticket.startedAt)) {
		panelShownFor = v.matchId;
		OpenRankedTab();
		LogI("league", "ranked: the match ready opens in the multiplayer screen, back in the main menu");
	}
	if (!g_s.open && (matchLive || v.result.state != LeagueResultState::None)) g_s.room = SteamCurrentRoom();
	if (!g_auto.init) {
		g_auto.init = true;
		g_auto.foundSerial = v.foundSerial;
	}
	if (v.foundSerial != g_auto.foundSerial) {
		g_auto.foundSerial = v.foundSerial;
		if (v.phase == LeagueRankedPhase::Found) CallPlayer();
	}
	RankedTeamGameThreadTick();
	SeasonNotices(v);
	RecapNotice(v);
	// A game or a room ends the search: nobody can answer a match from inside one. The partner of a duo cannot end the leader's.
	if ((InGame() || GameRoomActive()) && !v.partnerSearch && (v.phase == LeagueRankedPhase::Searching || v.phase == LeagueRankedPhase::Joining)) {
		LogI("league", "ranked: a game or a room started; the search stops");
		LeagueQueueLeave();
		ModUiToast("The ranked search stopped because you entered a game or a room.");
	}
	// A duo is for the league's 2v2 only: another room or game (a normal room, a skirmish, a cup) ends it. Its own match, found or played,
	// does not, nor does the result of the last one.
	const bool duoMatch = matchLive || v.phase == LeagueRankedPhase::Found || v.phase == LeagueRankedPhase::Accepted;
	if ((InGame() || GameRoomActive()) && !duoMatch && v.result.state == LeagueResultState::None && LeagueDuoOwnRole() != LeagueDuoRole::Solo) {
		LogI("league", "duo: another room or game started; the duo ends");
		LeagueDuoLeave();
	}
	RoomStep(v, now);
	// A league's room (a ranked match's, a cup's) has its buttons pressed by the mod: none of those presses clicks. Not in the game.
	GameRoomSetQuietClicks(!InGame() && (matchLive || (g_s.room.id && !g_s.room.info.spectate && !g_s.room.info.leagueTag.empty())));
	// Back in the menu after a ranked game, the result opens by itself.
	RankedScreen &r = g_s.ranked;
	if (v.result.state != LeagueResultState::None && v.result.game.matchId != r.resultMatch && !r.resultOpen && !InGame() &&
		!g_s.game.active && !g_s.room.id) {
		// Until the result opens, the main menu the game goes back to is not shown (render.cpp, as for a cup game).
		if (!g_rankedReturnAt.load()) g_rankedReturnAt = now | 1;
		if (g_s.open || MainMenuOnTop()) {
			g_rankedReturnAt = 0;
			OpenRankedTab();
			r.resultOpen = true;
			r.resultMatch = v.result.game.matchId;
			r.resultAt = now;
			r.resultCues = 0;
			r.view = v;
			LogI("league", "ranked: showing the result of match %lld", static_cast<long long>(v.result.game.matchId));
		}
	}
}

void PaintRankedPill(Painter &p, const State &st, int right, int left)
{
	const int mx = st.mouseX, my = st.mouseY;
	const LeagueRankedView &v = st.ranked.view;
	const bool searching = v.phase == LeagueRankedPhase::Joining || v.phase == LeagueRankedPhase::Searching;
	const bool ready = (v.phase == LeagueRankedPhase::Ready || v.phase == LeagueRankedPhase::Playing) && !st.room.id && !st.connecting;
	// The player is ready for a challenge of their clan, which gathers its players.
	const ClanNow gathering = v.phase == LeagueRankedPhase::Idle ? ClanNowState() : ClanNow();
	const bool waits = gathering.meReady && !gathering.fight;
	if ((!searching && !ready && !waits) || (ready && RecoverOffered(st))) return;
	const ScreenLayout l = ScreenLayoutFor(st.viewW, st.viewH);
	const int h = kHeaderButtonH, y = l.margin, room = right - 12 - left;
	p.Font(4);
	if (searching || waits) {
		const std::string clock = waits ? std::to_string(std::min(gathering.size, gathering.Count(true)) + std::min(gathering.size, gathering.Count(false))) + "/" + std::to_string(2 * gathering.size)
										: LeagueClockText(LeagueServerNowMs() - v.since);
		const int bodyAct = waits ? kClanAct : kRanked, bodyArg = waits ? static_cast<int>(kClMine) : 0;
		SelectObject(p.dc, BrandFont(BrandFace::Display, 26, p.s));
		p.raw = true;
		int clockW = std::max(p.TextWidth("00:00"), p.TextWidth(clock)) + 8;
		p.raw = false;
		// The spinner, the label, the time and the cross: the label shortens and goes, then the time, then the cross, before the pill
		// would cover the tabs beside it.
		p.Font(4);
		const bool team = LeagueQueueIsTeam(v.searchQueue);
		bool cross = true;
		if (46 + clockW + (cross ? 44 : 16) > room) clockW = 0;
		if (46 + clockW + (cross ? 44 : 16) > room) cross = false;
		const int fixed = 46 + clockW + (cross ? 44 : clockW ? 16 : 0);
		const char *label = waits ? "Clan battle" : team ? "Searching 2 vs 2" : "Searching 1 vs 1";
		int labelW = p.CapsWidth(label, 2) + 14;
		if (fixed + labelW > room) {
			label = waits ? "Clan" : team ? "2 vs 2" : "1 vs 1";
			labelW = p.CapsWidth(label, 2) + 14;
		}
		if (fixed + labelW > room) labelW = 0;
		const int w = fixed + labelW, x = right - 12 - w;
		p.Fill(x, y, w, h, pal::selected);
		p.Fill(x, y, 3, h, pal::red);
		p.Spinner(x + 26, y + h / 2, 9, 4, GetTickCount());
		if (labelW) p.TextCaps(x + 46, y, labelW, h, label, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 2);
		if (clockW) {
			SelectObject(p.dc, BrandFont(BrandFace::Display, 26, p.s));
			p.raw = true;
			p.Text(x + 46 + labelW, y, clockW, h, clock, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
			p.raw = false;
		}
		if (!cross) {
			p.AddHit(x, y, w, h, bodyAct, bodyArg);
			return;
		}
		const bool hot = p.Hover(x + w - 44, y, 44, h, mx, my);
		p.Line(x + w - 28, y + 15, x + w - 16, y + 27, hot ? pal::text : pal::textDim, 2);
		p.Line(x + w - 28, y + 27, x + w - 16, y + 15, hot ? pal::text : pal::textDim, 2);
		if (waits) p.AddHit(x + w - 44, y, 44, h, kClanAct, kClUnready);
		else p.AddHit(x + w - 44, y, 44, h, kRankedAct, kRkCancel);
		p.AddHit(x, y, w - 44, h, bodyAct, bodyArg);
		return;
	}
	const bool started = v.ticketLoaded && v.ticket.startedAt;
	const char *label = started ? "Back to the game" : v.clan.on ? "Clan battle ready  \xC2\xB7  go to the room" : "Ranked match ready  \xC2\xB7  go to the room";
	if (!started && p.CapsWidth(label, 2) + 40 > room) label = "Go to the room";
	// Without room for even the short label, the pill keeps only its arrow rather than cover the tabs.
	const bool arrowOnly = p.CapsWidth(label, 2) + 40 > room;
	const int w = arrowOnly ? std::max(44, room) : p.CapsWidth(label, 2) + 40, x = right - 12 - w;
	p.Fill(x, y, w, h, pal::selected);
	p.Fill(x, y, 3, h, pal::red);
	if (arrowOnly) p.ArrowRight(x + (w - 8) / 2 + 1, y + h / 2 - 6, 8, 12, pal::text);
	else p.TextCaps(x + 20, y, w - 30, h, label, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 2);
	p.AddHit(x, y, w, h, kRankedAct, kRkRoom);
}

void PaintSearch(Painter &p, const State &st)
{
	const int mx = st.mouseX, my = st.mouseY;
	const LeagueRankedView &v = st.ranked.view;
	if (LeagueQueueIsTeam(v.searchQueue) || !v.found.teams.empty() || (v.ticketLoaded && TeamTicket(v.ticket))) {
		PaintSearchTeam(p, st);
		return;
	}
	const bool accepted = v.phase == LeagueRankedPhase::Accepted;
	// Both accepted: the panel stays, with the room made and played under it.
	const bool live = v.phase == LeagueRankedPhase::Ready || v.phase == LeagueRankedPhase::Playing;
	const FoundBox box = PaintFoundBox(p, st, 1240, 720);
	const int dx = box.x, dy = box.y, dw = box.w;
	SelectObject(p.dc, BrandFont(BrandFace::Display, 58, p.s));
	p.TextCaps(dx, dy + 24, dw, 60, "Match found", pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
	// Back to the hub, whose card takes the player to the match again.
	if (live) Ghost(p, dx + 24, dy + 24, 120, 36, "Back", kRkHidePanel, true, mx, my);

	const auto meView = LeagueMeShared();
	const LeagueMeView &me = *meView;
	const int cardW = (dw - 64 - 296) / 2, cardH = 284, cy = dy + 132;
	const bool otherAccepted = v.ticketLoaded && v.opponent.accepted;
	// This player's record is their own standing; the opponent's comes with the match found and the ticket.
	LeaguePlayerCard mine = v.ticketLoaded ? v.me : LeaguePlayerCard();
	if (!v.ticketLoaded) {
		mine.tier = me.me.ranked.tier;
		mine.division = me.me.ranked.division;
	}
	if (me.loaded && me.me.ranked.present) {
		LeaguePlayerCard own;
		own.standing = true;
		own.wins = me.me.ranked.wins;
		own.losses = me.me.ranked.losses;
		own.glory = me.me.ranked.glory;
		own.place = me.me.ranked.position;
		TakeStanding(mine, own);
		if (!mine.streakKnown) {
			mine.streakKnown = true;
			mine.streak = me.me.ranked.streak;
		}
	}
	LeaguePlayerCard o = v.ticketLoaded ? v.opponent : v.found.opponent;
	if (v.ticketLoaded) TakeStanding(o, v.ticket.opponent);
	TakeStanding(o, v.found.opponent);
	const std::string otherName = !o.name.empty() ? o.name : Tr("Opponent");
	const uint64_t otherId = _strtoui64(o.steamId.c_str(), nullptr, 10);
	if (live) {
		const int meIn = RankedRoomStateOf(st, SteamOwnId()), otherIn = RankedRoomStateOf(st, otherId);
		PaintSide(p, st, dx + 32, cy, cardW, cardH, SteamOwnId(), st.player, mine, true, RoomChip(meIn), meIn > 0);
		PaintSide(p, st, dx + dw - 32 - cardW, cy, cardW, cardH, otherId, otherName, o, false, RoomChip(otherIn), otherIn > 0);
	}
	else {
		PaintSide(p, st, dx + 32, cy, cardW, cardH, SteamOwnId(), st.player, mine, true, accepted ? "Accepted" : "Pending", accepted);
		PaintSide(p, st, dx + dw - 32 - cardW, cy, cardW, cardH, otherId, otherName, o, false, otherAccepted ? "Accepted" : "Pending", otherAccepted);
	}

	const int mid = dx + dw / 2;
	PaintMatchClock(p, st, mid, cy, cardH);

	// The map and the options of the season.
	const int my2 = cy + cardH + 20, mw = dw - 64, mh = 128;
	p.Fill(dx + 32, my2, mw, mh, pal::raised);
	p.Frame(dx + 32, my2, mw, mh, pal::hairline);
	const LeagueMapFacts &map = v.ticketLoaded && !v.ticket.map.name.empty() ? v.ticket.map : v.found.map;
	PaintLeagueMapThumb(p, dx + 48, my2 + 16, 96, map.name);
	p.Font(4);
	p.TextCaps(dx + 164, my2 + 18, 300, 16, "Map", pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 2);
	SelectObject(p.dc, BrandFont(BrandFace::Display, 44, p.s));
	p.raw = true;
	p.TextCaps(dx + 164, my2 + 36, 330, 46, map.name.empty() ? Tr("Chosen by the league") : LeagueMapText(map.name), pal::text,
		DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
	p.raw = false;
	p.Font(0);
	std::string mapLine = Tr("2 players");
	if (!map.size.empty()) mapLine += "  \xC2\xB7  " + LeagueMapText(map.size);
	if (!map.type.empty()) mapLine += "  \xC2\xB7  " + Tr(Plain(map.type) == "random" ? "Random map" : "Scenario");
	p.Text(dx + 164, my2 + 84, 330, 22, mapLine, pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	p.Fill(dx + 532, my2 + 16, 1, 96, pal::hairline);
	const LeagueRoomSettings &s = v.ticketLoaded ? v.ticket.settings : v.season.settings;
	const int fx = dx + 562, fw = (dx + 32 + mw - 24 - fx) / 3;
	const std::array<MatchFact, 6> facts = MatchFacts(s);
	for (int i = 0; i < 6; i++) Fact(p, fx + i % 3 * fw, my2 + 16 + i / 3 * 52, fw - 16, facts[i].label, facts[i].value);

	const int by = my2 + mh + 28;
	if (live) {
		PaintRankedPanelFoot(p, st, dx, dw, by);
		return;
	}
	UseSharedFonts(p);
	if (accepted) {
		// Accepted: the cards say who is still to; only the spinner where the buttons were.
		p.Spinner(mid, by + 32, 11, 4, GetTickCount());
	}
	else {
		SelectObject(p.dc, BrandFont(BrandFace::Display, 36, p.s));
		p.fonts[5] = BrandFont(BrandFace::Display, 36, p.s);
		p.Button(mid - 328, by, 400, 64, "Accept", kRankedAct, kRkAccept, mx, my, !v.answering, true, 5);
		Ghost(p, mid + 88, by, 240, 64, "Decline", kRkDecline, !v.answering, mx, my);
		UseSharedFonts(p);
	}
}

int PaintRankedMark(Painter &p, const State &st, int x, int y, int h)
{
	const char *label = st.room.info.mode == kClanWarRoomMode ? "Clan battle" : st.room.info.mode == kLeagueTeamRoomMode ? "Ranked 2 vs 2" : "Ranked 1 vs 1";
	p.Font(4);
	const int w = p.CapsWidth(label, 2) + 24;
	p.Fill(x, y, w, h, RGB(0x3a, 0x12, 0x14));
	p.Fill(x, y, 3, h, pal::red);
	p.TextCaps(x + 3, y, w - 3, h, label, pal::redText, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 2);
	return w;
}

StartBlock RankedStartBlocker(const State &st, const GameRoomSnapshot &g)
{
	if (!RankedRoomLocked(st)) return {};
	if (!LeagueRoomHeld(g, st.room.id)) return {Tr("Preparing the room..."), Tr("The league's options are being set in the room.")};
	const bool clan = st.room.info.mode == kClanWarRoomMode, team = clan || st.room.info.mode == kLeagueTeamRoomMode;
	const LeagueRankedView &v = st.ranked.view;
	int humans = 0;
	for (const GameRoomSlot &s : g.slots) humans += s.used && (s.type == 3 || (s.type == 1 && BotTicket(v))) ? 1 : 0;
	// Its players get ready by themselves under the panel: the host alone must not start the game.
	if (!team && humans < 2) return {Tr("Waiting for your opponent..."), Tr("The game starts when your opponent is in the room.")};
	if (!team) return {};
	if (clan && humans < (v.clan.on ? 2 * v.clan.size : st.room.info.maxPlayers)) return {"Waiting for the players...", Tr("The game starts when everybody of the battle is in the room.")};
	if (!clan && humans < 4) return {"Waiting for the four players...", Tr("The game starts when the four players of the match are in the room.")};
	if (!v.ticketLoaded) return {};
	// Each player's slot in the side the league gave them.
	const std::vector<LeagueMatchTeam> teams = LeagueTicketTeams(v.ticket);
	for (int i = 0; i < 8; i++) {
		const GameRoomSlot &s = g.slots[i];
		if (!s.used || s.type != 3) continue;
		const uint64_t id = s.local ? SteamOwnId() : MemberIdByName(st, s.name);
		const int side = id ? LeagueSideOf(teams, std::to_string(id)) : 0;
		if (side && s.team != side) return {"Setting the teams...", Tr("Wait a moment: each player is being put in their team.")};
	}
	// The practice bots' seats too: as many of the game's AI in each team as the league has bots on that side.
	int botsBySide[3] = {}, aiByTeam[3] = {};
	for (const int side : BotSides(v)) botsBySide[side > 0 && side < 3 ? side : 0]++;
	for (const GameRoomSlot &s : g.slots) {
		if (s.used && s.type == 1) aiByTeam[s.team > 0 && s.team < 3 ? s.team : 0]++;
	}
	if (aiByTeam[1] != botsBySide[1] || aiByTeam[2] != botsBySide[2]) return {"Setting the teams...", Tr("Wait a moment: each player is being put in their team.")};
	return {};
}

}

void MpUiOpenRanked()
{
	mpui_impl::g_openRankedAsked = true;
}

void MpUiOpenClan()
{
	mpui_impl::g_openClanAsked = true;
}
