// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/rejoin_internal.h"
#include "net/leagueclient.h"
#include "net/netdrop.h"
#include "net/turnlag.h"
#include "net/turnplay.h"
#include "net/turnrender.h"
#include "net/steamnet.h"
#include "net/turnsession.h"
#include "net/turnwire.h"
#include "addr/net.h"
#include "addr/state.h"
#include "core/log.h"
#include "core/syncdiag.h"
#include "core/uiport.h"
#include "game/gamelayout.h"
#include "hooks/tweaks.h"
#include "i18n/tr.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace rejoin_impl {
namespace {
// The game's own turns only bring everybody to the start of the match: the last of them is the one before.
constexpr unsigned kFirstTurn = 20;
// A match loaded again has everybody in touch already, so only its turn 0, which waits for nobody, is the game's: its own packets would have to
// find their way once more, and whoever's did not come was dropped after 90 s, before there was a way to wait for them or to repair anything.
constexpr unsigned kFirstTurnAgain = 1;
constexpr unsigned kFixedTurns = 10;
constexpr unsigned kMaxHeldBatches = 256;
constexpr const char *kLanBlocked = "Could not connect to the other players. Each computer's firewall has to let the game through (TCP port 40451).";
// For as long as the others wait for this computer.
constexpr unsigned kBindMs = turns::kWindow * turns::kStepMs;
// Size the inbox for a full window of frames, their direct copies and
// the extra outstanding inputs. Leave room for state and exclusion packets.
constexpr unsigned kInboxWindow = turns::kWindow + turns::kInputCredit;
constexpr unsigned kMaxInbox = turns::kSeats * kInboxWindow * 3;
constexpr unsigned kInboxBytes = (turns::kWindow + kInboxWindow) * turns::kMaxWire + 1024 * 1024;
struct Message {
	uint64_t peer;
	std::string data;
};
struct Inbox {
	std::deque<Message> entries;
	unsigned bytes = 0;
	bool overflow = false;
};
std::mutex g_inboxLock;
Inbox g_inbox;
bool g_installed = false;

// Only TurnReceive runs on the Steam thread. All other state, including
// ownership of native command objects, belongs to the game thread.
struct GameTurns {
	void *game = nullptr;
	char *transport = nullptr;
	char *gate = nullptr;
	turns::Room room;
	turns::Session session;
	std::deque<turns::Input> held;
	SyncSnapshot state;
	uint64_t started = 0, lastCheck = 0, migratingSince = 0;
	unsigned tick = 0, sent = 0, applied = 0;
	unsigned advancedEarly = 0, lastRecoveryLog = 0, announcedExcluded = 0;
	// Who left by an order of the match, which told it already. Released: on which turn the game tells about the others.
	unsigned quit = 0, leftTick = 0, waitTick = 0;
	// Until which second each player who does not answer was told of.
	std::array<unsigned, turns::kSeats> awaited{};
	// Not 0 in a match everybody loaded again (turns::Room::run).
	uint64_t run = 0;
	// The pause asked for here and not sent yet, who asked for it on the turn that runs, and one of the last native turn's packets.
	bool pause = false, pauseTold = false;
	unsigned pausers = 0, pauseCarried = 0;
	// Who else was in the match when the game's own mask was emptied: from then on the turns are these ones. Released: nobody else is left,
	// and the game goes on by itself.
	unsigned others = 0;
	bool taken = false, released = false, roomLost = false;
	// This turn was not here yet when the game asked for it.
	bool waited = false;
	bool recoveryLogged = false;
	bool recovering = false;
	bool advancing = false, captured = false, failed = false, exiting = false, skipped = false;
	// The players' games differ and this computer ran the last turn it will (Session::Halted). For which one its data was written.
	bool stopped = false;
	unsigned reported = 0;
};
GameTurns g_turns;

unsigned FirstTurn()
{
	return g_turns.run ? kFirstTurnAgain : kFirstTurn;
}

// Apart from the turns: what the match loaded again needs of the one before.
turns::DropWait g_wait;
// Alone, what this computer ordered and the next turn finds.
turns::DropWait::Order g_queued = turns::DropWait::Order::None;

// Written by the game's thread, read by the performance panel.
struct Lags {
	std::mutex lock;
	turns::LagBoard board;
	std::array<uint64_t, turns::kSeats> roster{};
	unsigned mask = 0, local = 0;
};
Lags g_lags;

void NoteLags()
{
	const auto &g = g_turns;
	std::lock_guard<std::mutex> lock(g_lags.lock);
	g_lags.mask = g.session.Destinations();
	g_lags.local = g.room.local;
	g_lags.roster = g.session.Roster();
	g_lags.board.Note(g.session.NextStates(), g_lags.mask, GetTickCount64());
}

void ForgetLags()
{
	std::lock_guard<std::mutex> lock(g_lags.lock);
	g_lags.mask = 0;
}

void NoteExclusions()
{
	auto &g = g_turns;
	const unsigned delta = g.session.Excluded() & ~g.announcedExcluded;
	if (!delta) return;
	g.announcedExcluded |= delta;
	LogI("net", "coordinated turns: exclusion at tick %u, removed mask %u, mask %u, seat %u",
		g.tick, delta, g.session.Mask(), g.room.local);
}

// "Waiting for player X (n)", as the game says with its own turns and at its same moments: this computer's match stands still, or theirs.
void TellWhoIsAwaited()
{
	auto &g = g_turns;
	const auto silent = g.session.Silent();
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		unsigned at = 0;
		for (const unsigned second : {3u, 6u, 11u}) {
			if (silent[i] >= second * 1000) at = second;
		}
		if (at > g.awaited[i]) {
			NetDropAwaited(static_cast<int>(i), at);
			LogI("net", "coordinated turns: nothing from seat %u for %u s at tick %u, coordinator %u, queued %u", i, at, g.tick, g.session.Coordinator(),
				g.session.QueuedFrames());
		}
		g.awaited[i] = at;
	}
}

// Alone, the turns do not say who left any more: the one after those that run the last orders does, a farewell among them perhaps.
unsigned TellWhoLeft(unsigned tick)
{
	auto &g = g_turns;
	if (!g.leftTick || tick < g.leftTick) return 0;
	g.leftTick = 0;
	return NetDropQueue((g.session.Untold() | g.session.Mask()) & ~(g.quit | (1u << g.room.local)));
}

// Before a turn runs: the game's own request to pause, or to go on, says what the wait decides together with the players.
void StepWait(char *t, unsigned tick, unsigned dropped, turns::DropWait::Order order)
{
	auto &g = g_turns;
	if (g.waitTick == tick) return;
	g.waitTick = tick;
	turns::DropWait::Turn turn;
	turn.tick = tick;
	turn.paused = TweaksGamePaused(g.game);
	turn.toggled = Field<int>(t, 0x90) != 0;
	turn.dropped = dropped;
	NetDropPlaying(turn.playing, turn.people);
	turn.several = (g.others & (g.others - 1)) != 0;
	turn.alone = g.released;
	turn.order = order;
	const unsigned before = g_wait.Seats();
	const bool toggle = g_wait.Step(turn) != turn.paused;
	const unsigned after = g_wait.Seats();
	if (before != after) {
		LogI("net", "coordinated turns: the match waits for players %02x at tick %u (before, %02x), %u ms left%s", after, tick, before,
			g_wait.Left(tick) * turns::kStepMs, order == turns::DropWait::Order::Back ? "; one comes back" : "");
	}
	TweaksLetTurnPause(before || after);
	if (!before && !after) return;
	At<int>(t, 0x90) = toggle;
	At<int>(t, 0x94) = 0;
	// Nobody paused the match, nor can make it go on.
	g.pausers = 0;
	g.pauseTold = false;
}

void RecoverLocalTurn()
{
	auto &g = g_turns;
	// AdvanceTick just consumed one frame. A second published turn can be
	// approached sooner without advancing the simulation outside its update.
	const unsigned queued = g.session.QueuedFrames();
	const turns::LocalWindow window{Field<unsigned>(g.game, 0x124c), Field<unsigned>(g.game, 0x1250),
		Field<unsigned>(g.game, 0x1254), Field<unsigned>(g.transport, 0x74)};
	const bool waited = std::exchange(g.waited, false);
	const unsigned late = waited ? window.Late(Field<unsigned>(g.game, 0x1248), queued, Field<int>(g.game, 0x1240) != 0) : 0;
	if (late) {
		At<unsigned>(g.game, 0x124c) += late;
		At<unsigned>(g.game, 0x1250) += late;
		At<unsigned>(g.game, 0x1254) += late;
	}
	const bool hold = g.tick <= FirstTurn() || g.session.Migrating() || g.room.local == g.session.Coordinator() || Field<int>(g.game, 0x1240);
	const unsigned advance = window.RecoveryAdvance(queued, hold);
	// CVXTimer uses separate wall and simulation windows. Bring forward only
	// the local deadline, leaving the full game interval (+0x125c/+0x1260),
	// turn number, commands and sync hash to the engine on every update.
	if (advance) {
		At<unsigned>(g.game, 0x1254) = window.until - advance;
		++g.advancedEarly;
	}
	if ((advance != 0) == g.recovering) return;
	g.recovering = advance != 0;
	// A slightly slow machine can catch up every few turns. Rate-limit
	// start/finish pairs, keeping the cumulative count for diagnosis.
	if (g.recovering) {
		g.recoveryLogged = !g.lastRecoveryLog || g.tick - g.lastRecoveryLog >= 100 || queued >= 8;
		if (g.recoveryLogged) g.lastRecoveryLog = g.tick;
	}
	if (g.recoveryLogged)
		LogI("net", "coordinated turns: local recovery %s at tick %u, seat %u, queued %u, checked %u, advanced early %u, mask %u",
			g.recovering ? "started" : "complete", g.tick, g.room.local, queued, g.session.Checked(), g.advancedEarly, g.session.Mask());
}

void SendAll()
{
	auto &g = g_turns;
	if (g.exiting || g.session.Removed()) return;
	// Whoever is left out is still told so, and is not in the session's list any more.
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (turns::Session::Known(g.session.Roster()[i])) g.room.roster[i] = g.session.Roster()[i];
	}
	for (const auto &wire : g.session.TakeOutput()) {
		// An exclusion must also reach the player leaving the old roster.
		const unsigned recipients = g.session.Recipients(wire);
		bool unknown = false;
		for (unsigned i = 0; i < turns::kSeats; ++i) {
			if (i == g.room.local || !(recipients & (1u << i))) continue;
			if (turns::Session::Known(g.room.roster[i])) TurnSend(g.room.roster[i], wire);
			else unknown = true;
		}
		if (!unknown) continue;
		for (const uint64_t peer : TurnStrangers(g.room)) TurnSend(peer, wire);
	}
	NoteExclusions();
}

// Nobody else is left: the game goes on by itself.
void Release(const char *why)
{
	auto &g = g_turns;
	g.released = true;
	g.recovering = false;
	ForgetLags();
	LogI("net", "coordinated turns: this player goes on alone from tick %u (%s)", g.tick, why);
	// The others left before the first turn of the match loaded again: the repair ends here all the same.
	if (g.tick <= FirstTurn()) RepairRunning();
	// Nobody will order them any more: what was given and not run, the leaver's own farewell among it, runs on the next turn.
	std::vector<turns::Input> pending = g.session.TakePending();
	for (auto &in : g.held) pending.push_back(std::move(in));
	for (auto &in : pending) {
		// Two of them, on turns that will not run apart any more, leave the game as it was.
		if (in.Pauses()) At<int>(g.transport, 0x90) ^= 1;
		if (!ApplyTurnOrders(g.transport, {g.tick, {in}}, g_queued)) LogW("net", "coordinated turns: an order of seat %u could not be run", in.seat);
	}
	if (g.pause) At<int>(g.transport, 0x3f8) = 1;
	g.leftTick = Field<unsigned>(g.transport, 0x54) + 1;
	g.held.clear();
}

// Always false: a turn cannot run now. Only this computer stops, and the others go on without it.
bool Fail(const char *why)
{
	auto &g = g_turns;
	if (g.exiting || g.failed || g.released || g.session.Removed()) return false;
	g.session.Abort(why);
	const std::string reason = g.session.Error().empty() ? why : g.session.Error();
	g.failed = true;
	LogE("net", "coordinated turns stopped at tick %u after %u checked states: %s", g.tick, g.session.Checked(), reason.c_str());
	SendAll();
	return false;
}

// Stopped for everybody on the same turn, while a player comes back.
bool Held()
{
	return g_session.freezeTick >= 0 && g_session.freezeTick == static_cast<int>(g_turns.tick);
}

void TakePauseRequest()
{
	auto &g = g_turns;
	if (!Field<int>(g.transport, 0x3f8)) return;
	g.pause = true;
	g.pauseTold = Field<int>(g.transport, 0x3fc) != 0;
	At<int>(g.transport, 0x3f8) = 0;
}

bool Collect()
{
	auto &g = g_turns;
	if (g.failed || g.exiting || g.session.Removed()) return false;
	turns::Input input;
	TakePauseRequest();
	if (!CaptureTurnOrders(g.transport, g.room.local, g.pause, input)) return Fail("cannot capture native orders");
	g.pause = false;
	// Stopped until everybody loads the same copy, which has none of the orders given meanwhile.
	if (g.session.SplitTick()) {
		SendAll();
		return true;
	}
	if (input.Valid()) {
		if (g.held.empty() || !JoinTurnOrders(g.held.back(), input)) {
			if (g.held.size() >= kMaxHeldBatches) return Fail("local input backlog");
			g.held.push_back(std::move(input));
		}
	}
	// The first coordinated frame is empty. Keep orders issued while
	// agreeing on the roster until the local engine confirms that frame.
	if (!g.session.Begun() || g.session.Migrating()) return true;
	while (!g.held.empty() && g.session.HasInputCredit()) {
		g.sent += g.held.front().commands;
		if (!g.session.Submit(std::move(g.held.front()), GetTickCount64())) return Fail("cannot submit input");
		g.held.pop_front();
	}
	SendAll();
	return true;
}

bool Pump()
{
	auto &g = g_turns;
	const uint64_t now = GetTickCount64();
	if (Held() && !g.session.SplitTick()) g.session.Hold(now);
	else if (now - g.lastCheck >= 250) {
		g.lastCheck = now;
		unsigned mask, owner;
		// Without news of the room (its owner is changing, or Steam does not answer) only what the players themselves say counts.
		const bool known = TurnReadMembership(g.room, mask, owner);
		if (!known) {
			mask = g.session.Mask();
			owner = g.session.Owner();
		}
		if (known == g.roomLost) {
			g.roomLost = !known;
			LogI("net", "coordinated turns: the Steam room %s at tick %u", known ? "answers again" : "gives no list of players", g.tick);
		}
		g.session.Offline(!TurnLan() && SteamDisconnected());
		if (!g.session.Observe(mask, owner, now)) return Fail("cannot confirm membership");
		if (g.session.Removed()) return false;
		if (g.session.Alone()) {
			// The two never met: it is not that the other one left.
			if (TurnLan() && !TurnLanMet()) return Fail("no connection on the local network");
			SendAll();
			Release("everybody else left");
			return false;
		}
		if (g.session.Migrating() && !g.migratingSince) {
			g.migratingSince = now;
			LogI("net", "coordinated turns: migration started at tick %u, mask %u to %u", g.tick, g.session.Mask(), g.session.Destinations());
		}
		TellWhoIsAwaited();
		SendAll();
	}
	TurnLanPoll();
	Inbox pending;
	{
		std::lock_guard<std::mutex> lock(g_inboxLock);
		std::swap(g_inbox, pending);
	}
	if (pending.overflow) return Fail("receive backlog");
	for (const auto &m : pending.entries) {
		if (!g.session.Receive(m.peer, m.data, now)) return Fail("invalid peer message");
		if (g.session.Removed()) return false;
	}
	NoteLags();
	// Hearing the last player opens the match before any frame exists.
	if (!pending.entries.empty()) SendAll();
	return true;
}
}

namespace {
using CountPlayers_t = int(__fastcall *)(void *);
CountPlayers_t g_origCountPlayers = nullptr;

// How many other players the match still has: with none, the menu leaves at once, without the order that hands the army over.
int __fastcall HookCountPlayers(void *transport)
{
	if (!g_turns.taken || transport != g_turns.transport) return g_origCountPlayers(transport);
	// Stopped, no order to leave would run.
	if (TurnRepairing()) return 0;
	int count = 0;
	for (unsigned seats = ConnectedSeats(transport); seats; seats &= seats - 1) ++count;
	return count;
}

// The players who stay know at once that this one is out, whatever the room says and whenever it says it.
void Farewell()
{
	auto &g = g_turns;
	// Everybody else is loading the same match again.
	if (g_reload.round && ReloadCommitted()) return;
	if (!g.transport || !g.session.Started() || g.exiting || g.failed || g.released || g.session.Removed()) return;
	g.session.Abort("left the match");
	SendAll();
}
}

unsigned ConnectedSeats(const void *transport)
{
	const auto &g = g_turns;
	if (!transport) return 0;
	if (g.taken && !g.released && transport == g.transport && transport == Transport())
		return g.session.Started() ? g.session.Mask() & ~(1u << g.room.local) : g.others;
	const char *gate = Field<const char *>(transport, 0x50);
	return gate ? Field<uint8_t>(gate, 0x108) : 0u;
}

bool TurnsReady()
{
	return g_installed;
}

bool TurnsTaken()
{
	return g_turns.taken && g_turns.transport == Transport();
}

void TurnPlayerQuit(int player)
{
	auto &g = g_turns;
	if (!TurnsTaken() || !g.session.Started() || player < 0 || player >= static_cast<int>(turns::kSeats)) return;
	g.quit |= 1u << player;
	if (!g.released) g.session.Retire(static_cast<unsigned>(player));
}

void TurnOrderQueued(const void *cmd)
{
	if (TurnsTaken() && g_turns.released) g_queued = (std::max)(g_queued, TurnOrderKind(cmd));
}

bool TurnWaiting()
{
	return TurnsTaken() && g_wait.Waiting();
}

TurnWait TurnWaitState()
{
	TurnWait out;
	if (!TurnWaiting()) return out;
	out.seats = g_wait.Seats();
	for (int i = 0; i < static_cast<int>(turns::kSeats); ++i) {
		if (out.seats & (1u << i)) out.names.push_back(NetDropPlayerName(i));
	}
	out.leftMs = g_wait.Left(g_turns.waitTick) * turns::kStepMs;
	return out;
}

void TurnWaitStart(const turns::DropWait::Record &kept)
{
	g_wait.Restore(kept);
}

turns::DropWait::Record TurnWaitSave(int back)
{
	return g_wait.Save(back < 0 ? turns::kSeats : static_cast<unsigned>(back), g_turns.waitTick);
}

turns::Session *TurnSession()
{
	auto &g = g_turns;
	return g.taken && g.session.Started() && !g.failed && !g.exiting && !g.released && !g.session.Removed() && g.game == Game() && g.transport == Transport() ?
		&g.session : nullptr;
}

bool TurnRepairing()
{
	const auto *session = TurnSession();
	return session && session->SplitTick();
}

bool TurnStopped()
{
	return TurnRepairing() && g_turns.stopped;
}

void TurnCatchUp()
{
	if (TurnSession() && !g_turns.advancing) Pump();
}

void TurnGiveUp(const char *why)
{
	if (!TurnRepairing()) return;
	g_turns.session.GiveUp(why);
	Fail(why);
}

unsigned TurnQuitSeats()
{
	return g_turns.quit;
}

void TurnReportDesync()
{
	auto &g = g_turns;
	const unsigned tick = g.session.SplitTick() ? g.session.SplitTick() : static_cast<unsigned>(g.session.DivergedMine().tick);
	if (!tick || g.reported == tick) return;
	g.reported = tick;
	uint32_t mine = g.session.DivergedMine().Hash(), other = g.session.DivergedOther().Hash();
	std::array<SyncSnapshot, turns::kSeats> states;
	const unsigned told = g.session.SplitStates(states);
	if (told & (1u << g.room.local)) {
		mine = states[g.room.local].Hash();
		for (unsigned i = 0; i < turns::kSeats; ++i) {
			if ((told & (1u << i)) && !SyncSnapshotDiff(states[i], states[g.room.local]).empty()) other = states[i].Hash();
		}
	}
	// Told by the others, this computer may not have run it.
	const unsigned ran = Field<unsigned>(g.transport, 0x54) - 1;
	DesyncReport((std::min)(tick, ran), mine, other, g.room.match ^ g.room.run);
	WriteDesyncFiles(tick);
}

void TurnWaitAgain()
{
	g_wait.Again();
}

void TurnInstall(bool ready)
{
	TweaksSetPauseWait(&TurnWaiting, [](bool paused) { return TurnsTaken() && g_wait.Hold(paused); });
	g_installed = ready && InstallTurnOrders() &&
		HookAt(addr::kCountOtherPlayers, reinterpret_cast<void *>(&HookCountPlayers), reinterpret_cast<void **>(&g_origCountPlayers));
	LogAt(g_installed ? kLogInfo : kLogError, "net", "coordinated turns: %s", g_installed ? "ready" : "hooks unavailable");
}

std::vector<TurnLag> TurnLags()
{
	std::vector<TurnLag> out;
	std::lock_guard<std::mutex> lock(g_lags.lock);
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (!(g_lags.mask & (1u << i))) continue;
		out.push_back({i == g_lags.local ? 0 : g_lags.roster[i], g_lags.board.Behind(i, GetTickCount64())});
	}
	return out;
}

bool TurnRecovering(const void *game)
{
	const auto &g = g_turns;
	return g.recovering && !g.failed && !g.exiting && !g.released && !g.session.Removed() && g.game == game && !g.session.Migrating();
}

void TurnReset()
{
	Farewell();
	RepairStop(true);
	TurnLanStop();
	ForgetLags();
	g_turns = GameTurns{};
	g_queued = turns::DropWait::Order::None;
	TweaksLetTurnPause(false);
	g_turns.run = ReloadRun();
	std::lock_guard<std::mutex> lock(g_inboxLock);
	g_inbox = Inbox{};
}

void TurnReceive(uint64_t peer, const std::string &data)
{
	if (!peer || data.size() < 24 || data.size() > turns::kMaxWire || data.compare(0, 4, "IRTC") != 0) return;
	std::lock_guard<std::mutex> lock(g_inboxLock);
	if (g_inbox.entries.size() >= kMaxInbox || g_inbox.bytes + data.size() > kInboxBytes) {
		g_inbox.overflow = true;
		return;
	}
	g_inbox.entries.push_back({peer, data});
	g_inbox.bytes += static_cast<unsigned>(data.size());
}

void GuardTurnFlush(void *pump, bool &handled)
{
	auto &g = g_turns;
	if (!g.transport || g.game != Game() || g.transport != Transport() || Field<void *>(g.transport, 0x28) != pump || g.released) return;
	if (g.exiting || g.session.Removed()) {
		handled = true;
		return;
	}
	if (g.taken) handled = !Collect();
}

bool TurnBeforeAdvance(char *t)
{
	auto &g = g_turns;
	if (!t || g.skipped || !Game()) return true;
	const unsigned tick = Field<unsigned>(t, 0x54);
	if (g.released) {
		// Stopped there for a player who comes back, the turn does not run yet.
		if (!g.taken || g.transport != t || g_session.freezeTick == static_cast<int>(tick)) return true;
		const unsigned dropped = TellWhoLeft(tick);
		StepWait(t, tick, dropped, std::exchange(g_queued, turns::DropWait::Order::None));
		return true;
	}
	if (!g.game) {
		// Stopped right there for a player who comes back, the game does not run it yet.
		if (tick != FirstTurn() - 1 || g_session.freezeTick == static_cast<int>(tick)) return true;
		g.gate = Field<char *>(t, 0x50);
		if (!TurnsNeeded() || !g.gate) {
			g.skipped = true;
			return true;
		}
		bool started;
		{
			std::lock_guard<std::mutex> lock(g_inboxLock);
			started = !g_inbox.entries.empty();
		}
		const bool alone = !Field<uint8_t>(g.gate, 0x108);
		if (alone && !started) {
			LogI("net", "coordinated turns: nobody else is in the match");
			// No turn will tell it.
			if (const unsigned absent = RepairAbsent()) NetDropQueue(absent);
			RepairRunning();
			g.skipped = true;
			return true;
		}
		g.game = Game();
		g.transport = t;
		g.tick = tick;
		g.room.local = Field<unsigned>(t, 0x4c);
		if (!g_installed || g.room.local >= turns::kSeats) return Fail("missing native hooks or seat");
		if (alone) return Fail("the others start without this computer");
		*reinterpret_cast<unsigned *>(addr::kNetFixedTickCount) = (std::min)(kFixedTurns, FirstTurn());
		// The last of the game's own turns, which every packet has arrived for.
		g.advancing = true;
		g.captured = false;
		return true;
	}
	if (g.failed || g.exiting || g.session.Removed()) return false;
	if (g.game != Game() || g.transport != t || g.gate != Field<char *>(t, 0x50) || tick != g.tick || g.advancing)
		return Fail("unexpected transport or tick");
	if (!g.session.Started()) {
		turns::Room room;
		if (!TurnReadRoom(t, g.others, room)) return GetTickCount64() - g.started >= kBindMs ? Fail("the room does not answer") : false;
		room.run = g.run;
		if (!TurnLan()) RepairFillRoom(room);
		g.room = room;
		if (!g.session.Start(g.room, tick, GetTickCount64())) return Fail("invalid room");
		// Nobody can come back to a match of the local network.
		if (TurnLan()) g_wait.Off();
		DesyncCaseMatch(room.match ^ room.run);
		{
			std::lock_guard<std::mutex> lock(g_lags.lock);
			g_lags.board.Start(tick, g.room.local);
		}
		LogI("net", "coordinated turns: waiting for the others, local %u host %u, other players %u", g.room.local, g.room.host, g.others);
		SendAll();
	}
	if (!Pump()) return g.released;
	// The game stops by itself on this turn, and nobody's turns go on past it.
	if (Held() && !g.session.SplitTick()) return true;
	if (!Collect()) return false;
	turns::Frame frame;
	const bool advanced = g.session.Next(GetTickCount64(), frame);
	if (g.session.Removed()) return false;
	if (!g.session.Error().empty()) return Fail("turn unavailable");
	SendAll();
	if (g.migratingSince && !g.session.Migrating()) {
		LogI("net", "coordinated turns: migration complete at tick %u, mask %u, owner seat %u, coordinator seat %u, %llu ms",
			g.tick, g.session.Mask(), g.session.Owner(), g.session.Coordinator(), GetTickCount64() - g.migratingSince);
		g.migratingSince = 0;
	}
	if (!advanced) {
		g.stopped = g.session.Halted();
		g.waited = true;
		return false;
	}
	if (frame.tick != tick) return Fail("unexpected frame number");
	if (Field<unsigned>(t, 0x4c) != g.room.local) return Fail("local seat changed");
	if (Field<uint8_t>(g.gate, 0x108)) return Fail("transport membership changed");
	if (tick == FirstTurn()) {
		At<unsigned>(t, 0x3f0) = At<unsigned>(t, 0x3f4) = turns::kStepMs;
		LogI("net", "coordinated turns active: tick %u, %u ms, mask %u", tick, turns::kStepMs, g.session.Mask());
		LogI("net", "coordinated turns: owner seat %u, coordinator seat %u", g.session.Owner(), g.session.Coordinator());
		LogI("net", "coordinated turns: election reason: %s", g.session.ElectionReason());
		TurnForgetLobby();
		RepairRunning();
	}
	auto order = turns::DropWait::Order::None;
	if (!ApplyTurnOrders(t, frame, order)) return Fail("invalid native order");
	// Before the orders of the turn. Whoever gave the order to leave did it on an earlier one, the same everywhere.
	const unsigned dropped = frame.dropped & ~g.quit ? NetDropQueue(frame.dropped & ~g.quit) : 0;
	g.pausers = g.pauseCarried;
	g.pauseCarried = 0;
	for (const auto &input : frame.inputs) {
		g.applied += input.commands;
		if (input.Pauses()) g.pausers |= 1u << input.seat;
	}
	// Where the game keeps its own request of the turn before: it pauses, or goes on, on this one. Who asked for it is told after the turn, not
	// by the game, which knows of nobody else (+0x94).
	if (g.pausers) {
		At<int>(t, 0x90) = 1;
		At<int>(t, 0x94) = 0;
	}
	StepWait(t, tick, dropped, order);
	g.advancing = true;
	g.captured = false;
	return true;
}

void TurnRecordState(const SyncSnapshot &s)
{
	auto &g = g_turns;
	if (!g.advancing || g.failed || s.tick != static_cast<int>(g.tick)) return;
	// GetHash runs after native packet decoding and before BuildLocalTick
	// for the next turn. Cut over here so neither path drops or repeats a batch.
	if (g.tick < FirstTurn()) {
		// The packets of the turn before ask to pause on this one, and this turn's on the next.
		for (unsigned i = 0; g.tick && i < turns::kSeats; ++i) {
			if (!(Field<uint8_t>(g.gate, 0x108) & (1u << i))) continue;
			if (Field<uint8_t>(Record(g.transport, i, g.tick - 1), 0x18) & 1) {
				At<int>(g.transport, 0x90) = 1;
				g.pausers |= 1u << i;
			}
			if (Field<uint8_t>(Record(g.transport, i, g.tick), 0x18) & 1) g.pauseCarried |= 1u << i;
		}
		TakePauseRequest();
		g.others = std::exchange(At<uint8_t>(g.gate, 0x108), uint8_t{0});
		g.taken = true;
	}
	g.state = s;
	g.captured = true;
}

void TurnAfterAdvance(char *t)
{
	auto &g = g_turns;
	if (!g.advancing || g.failed) return;
	g.advancing = false;
	const bool native = g.tick < FirstTurn();
	if (g.transport != t || g.game != Game() || Field<unsigned>(t, 0x54) != g.tick + 1 || !g.captured ||
		Field<uint8_t>(g.gate, 0x108) || (!native && !g.session.Record(g.state))) {
		Fail("incomplete native turn");
		return;
	}
	if (!native) {
		SendAll();
		NoteLags();
	}
	const unsigned others = g.pausers & ~(1u << g.room.local);
	if (others || (g.pausers && g.pauseTold)) reinterpret_cast<void(__cdecl *)(unsigned)>(addr::kPauseNotice)(others);
	if (g.pausers & ~others) g.pauseTold = false;
	if (native) {
		// From here it answers whoever still lacks a packet of the turn that has just run, until the match opens.
		g.started = GetTickCount64();
		LogI("net", "coordinated turns: taken over after tick %u, seat %u, other players %u", g.tick, g.room.local, g.others);
		++g.tick;
		return;
	}
	RecoverLocalTurn();
	if ((g.tick - FirstTurn()) % 250 == 0)
		LogI("net", "coordinated turns: tick %u, checked %u, local orders %u, scheduled %u", g.tick, g.session.Checked(), g.sent, g.applied);
	++g.tick;
}

void TurnGameThreadTick()
{
	auto &g = g_turns;
	if (!g.game) {
		if (!g_installed) return;
		TurnLobbyTick();
		if (g.skipped || !Transport()) TurnLanStop();
		else TurnLanStart(Transport());
		return;
	}
	if (g.game != Game() || g.transport != Transport()) {
		TurnReset();
		return;
	}
	if (g.released) {
		TurnLanStop();
		RepairStop();
	}
	// Leaving to load the same copy as everybody, nothing here counts any more.
	if (g.exiting || g.advancing || g.released || (g_reload.round && ReloadCommitted())) return;
	if (!g.failed && !g.session.Removed() && g.session.Started()) Pump();
	if (TurnRepairing()) RepairTick();
	else RepairStop();
	if (g.session.Removed()) {
		g.exiting = true;
		g.recovering = false;
		g.held.clear();
		NoteExclusions();
		LogI("net", "coordinated turns: local exit at tick %u, seat %u, mask %u", g.tick, g.room.local, g.session.Mask());
		UiToast(TurnLan() ? Tr(!TurnLanMet() ? kLanBlocked : g.session.LostTouch() ? "You lost touch with the other players." : "You fell too far behind the other players.") :
			g.session.LostTouch() ? Tr("You lost touch with the other players. You can rejoin the game from Multiplayer.") :
			Tr("You fell too far behind the other players. You can rejoin the game from Multiplayer."), true);
		RejoinExitToMenu(g.game);
	} else if (g.failed) {
		g.exiting = true;
		// The league does not give a match to anybody when the games differ.
		if (g.session.Diverged()) {
			LeagueMatchDesync();
			TurnReportDesync();
			if (g.session.SplitTick()) RepairRefused(g.session);
		}
		RepairStop();
		UiToast(g.session.Diverged() ? Tr("The game was no longer the same for every player and cannot go on.") :
			TurnLan() ? Tr(TurnLanMet() ? "You lost touch with the other players." : kLanBlocked) :
			Tr("You lost touch with the other players. You can rejoin the game from Multiplayer."), true);
		RejoinExitToMenu(g.game);
	}
}
}
