// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/rejoin_internal.h"
#include "net/turnsession.h"
#include "net/turnwire.h"
#include "addr/state.h"
#include "core/log.h"
#include "core/syncdiag.h"
#include "core/uiport.h"
#include "game/gamelayout.h"
#include "i18n/tr.h"

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <utility>

namespace rejoin_impl {
namespace {
constexpr unsigned kFirstTurn = 20;
constexpr unsigned kMaxInbox = turns::kSeats * turns::kWindow * 3;
constexpr unsigned kInboxBytes = 4 * 1024 * 1024;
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
	uint64_t started = 0, lastCheck = 0, invalidSince = 0, migratingSince = 0;
	unsigned tick = 0, sent = 0, applied = 0;
	bool advancing = false, captured = false, failed = false, exiting = false, skipped = false;
};
GameTurns g_turns;

void SendAll()
{
	auto &g = g_turns;
	for (const auto &wire : g.session.TakeOutput()) {
		for (unsigned i = 0; i < turns::kSeats; ++i) {
			if (i != g.room.local && (g.session.Destinations() & (1u << i))) TurnSend(g.room.roster[i], wire);
		}
	}
}

bool Fail(const char *why, bool notify = true)
{
	auto &g = g_turns;
	if (!g.failed) {
		g.failed = true;
		g.session.Abort(why);
		LogE("net", "coordinated turns stopped at tick %u after %u checked states: %s", g.tick, g.session.Checked(), g.session.Error().c_str());
		if (notify) SendAll();
	}
	return false;
}

bool Collect()
{
	auto &g = g_turns;
	if (g.failed) return false;
	turns::Input input;
	if (!CaptureTurnOrders(g.transport, g.room.local, input)) return Fail("cannot capture native orders");
	if (input.commands) {
		if (g.held.size() >= turns::kWindow) return Fail("local input backlog");
		g.held.push_back(std::move(input));
	}
	// The first coordinated frame is empty. Keep orders issued while
	// agreeing on the roster until the local engine confirms that frame.
	if (g.tick <= kFirstTurn || g.session.Migrating()) return true;
	while (!g.held.empty()) {
		g.sent += g.held.front().commands;
		if (!g.session.Submit(std::move(g.held.front()), GetTickCount64())) return Fail("cannot submit input");
		g.held.pop_front();
	}
	SendAll();
	return true;
}

void Announce()
{
	auto &g = g_turns;
	g.room.host = g.session.Owner();
	TurnAnnounce(g.room, g.session.Coordinator());
}

bool PendingNativeTurn()
{
	const auto &g = g_turns;
	const unsigned remote = g.session.Mask() & ~(1u << g.room.local);
	if (Field<uint8_t>(g.gate, 0x108) != remote) return false;
	unsigned commands = 0;
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (!(remote & (1u << i))) continue;
		const char *rec = Record(g.transport, i, g.tick);
		if (!Field<void *>(rec, 0x14)) return false;
		// Native packets have a nine-byte header and a two-byte checksum.
		if (Field<unsigned>(rec, 0x10) > 11) commands |= 1u << i;
	}
	LogI("net", "coordinated turns V1.4: final native tick %u, remote mask %u, remote batches with commands %u", g.tick, remote, commands);
	return true;
}

bool Pump()
{
	auto &g = g_turns;
	const uint64_t now = GetTickCount64();
	if (now - g.lastCheck >= 250) {
		g.lastCheck = now;
		unsigned mask, owner;
		if (!TurnReadMembership(g.room, mask, owner)) {
			// A local exit or an incomplete Steam owner update is not a
			// reason to send an Abort to the players staying in the match.
			if (!g.invalidSince) g.invalidSince = now;
			if (now - g.invalidSince >= 10000) return Fail("Steam room unavailable", false);
		} else {
			g.invalidSince = 0;
			if (!g.session.Observe(mask, owner, now)) return Fail("cannot confirm membership");
			if (g.session.Migrating() && !g.migratingSince) {
				g.migratingSince = now;
				LogI("net", "coordinated turns V1.4: migration started at tick %u, mask %u to %u", g.tick, g.session.Mask(), mask);
				UiToast(Tr("A player left. Synchronizing the remaining players..."));
				SendAll();
			}
		}
	}
	Inbox pending;
	{
		std::lock_guard<std::mutex> lock(g_inboxLock);
		std::swap(g_inbox, pending);
	}
	if (pending.overflow) return Fail("receive backlog");
	for (const auto &m : pending.entries) {
		if (!g.session.Receive(m.peer, m.data, now)) return Fail("invalid peer message");
	}
	// Receiving the last seat map produces a confirmation before any frame exists.
	if (!pending.entries.empty()) SendAll();
	return true;
}
}

void TurnInstall(bool ready)
{
	g_installed = ready && InstallTurnOrders();
	LogAt(g_installed ? kLogInfo : kLogError, "net", "coordinated turns preview: %s", g_installed ? "ready" : "hooks unavailable");
}

void TurnReset()
{
	g_turns = GameTurns{};
	// The lobby clears the save name soon after starting. Remember the
	// engine's load flag while the transport is being constructed.
	g_turns.skipped = *reinterpret_cast<const int *>(addr::kLoadingSavedGame) != 0;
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
	if (!g.transport || !g.session.Started() || g.game != Game() || g.transport != Transport() || Field<void *>(g.transport, 0x28) != pump) return;
	handled = !Collect();
}

bool TurnBeforeAdvance(char *t)
{
	auto &g = g_turns;
	if (!t || g.skipped || !Game()) return true;
	const unsigned tick = Field<unsigned>(t, 0x54);
	if (!g.game) {
		if (tick != kFirstTurn) return true;
		if (!TurnRoomEligible()) {
			g.skipped = true;
			return true;
		}
		g.game = Game();
		g.transport = t;
		g.gate = Field<char *>(t, 0x50);
		g.tick = tick;
		g.started = GetTickCount64();
		if (!g_installed || !g.gate) return Fail("missing native hooks or gate");
	}
	if (g.failed) return false;
	if (g.game != Game() || g.transport != t || g.gate != Field<char *>(t, 0x50) || tick != g.tick || g.advancing)
		return Fail("unexpected transport or tick");
	if (!g.session.Started()) {
		if (!TurnReadRoom(t, g.room)) {
			if (GetTickCount64() - g.started >= 10000) return Fail("could not bind Steam players to native seats");
			return false;
		}
		if (!g.session.Start(g.room, tick, GetTickCount64())) return Fail("invalid room");
		LogI("net", "coordinated turns: confirming seats, local %u host %u", g.room.local, g.room.host);
		SendAll();
	}
	if (!Pump() || !Collect()) return false;
	turns::Frame frame;
	const bool advanced = g.session.Next(GetTickCount64(), frame);
	if (!g.session.Error().empty()) return Fail("turn unavailable");
	SendAll();
	if (g.migratingSince && !g.session.Migrating()) {
		LogI("net", "coordinated turns V1.4: migration complete at tick %u, mask %u, owner seat %u, coordinator seat %u, %llu ms",
			g.tick, g.session.Mask(), g.session.Owner(), g.session.Coordinator(), GetTickCount64() - g.migratingSince);
		g.migratingSince = 0;
		Announce();
	}
	if (!advanced) return false;
	if (frame.tick != tick) return Fail("unexpected frame number");
	if (Field<unsigned>(t, 0x4c) != g.room.local) return Fail("local seat changed");
	if (tick == kFirstTurn) {
		// The preceding native step has already queued the local commands
		// for this tick. AdvanceTick must still read their remote counterparts.
		if (!frame.inputs.empty() || !PendingNativeTurn()) return Fail("incomplete final native turn");
		At<unsigned>(t, 0x3f0) = At<unsigned>(t, 0x3f4) = turns::kStepMs;
		LogI("net", "coordinated turns active: tick %u, %u ms", tick, turns::kStepMs);
		LogI("net", "coordinated turns V1.4: owner seat %u, coordinator seat %u", g.room.host, g.session.Coordinator());
		LogI("net", "coordinated turns V1.4: election reason: %s", g.session.ElectionReason());
		Announce();
	} else if (Field<uint8_t>(g.gate, 0x108)) return Fail("transport membership changed");
	if (!ApplyTurnOrders(t, frame)) return Fail("invalid native order");
	for (const auto &input : frame.inputs) g.applied += input.commands;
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
	if (g.tick == kFirstTurn) At<uint8_t>(g.gate, 0x108) = 0;
	g.state = s;
	g.captured = true;
}

void TurnAfterAdvance(char *t)
{
	auto &g = g_turns;
	if (!g.advancing || g.failed) return;
	g.advancing = false;
	if (g.transport != t || g.game != Game() || Field<unsigned>(t, 0x54) != g.tick + 1 || !g.captured ||
		Field<uint8_t>(g.gate, 0x108) || !g.session.Record(g.state)) {
		Fail("incomplete native turn");
		return;
	}
	SendAll();
	if ((g.tick - kFirstTurn) % 250 == 0)
		LogI("net", "coordinated turns: tick %u, checked %u, local orders %u, scheduled %u", g.tick, g.session.Checked(), g.sent, g.applied);
	++g.tick;
}

void TurnGameThreadTick()
{
	auto &g = g_turns;
	if (!g.game) {
		if (g_installed) TurnLobbyTick();
		return;
	}
	if (g.game != Game() || g.transport != Transport()) {
		TurnReset();
		return;
	}
	if (!g.failed && g.session.Started() && !g.advancing) Pump();
	if (g.failed && !g.exiting) {
		g.exiting = true;
		UiToast(Tr("Coordinated turns stopped. Check the match log before trying again."), true);
		RejoinExitToMenu(g.game);
	}
}
}
