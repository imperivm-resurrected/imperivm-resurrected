// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>
#include "core/log.h"
#include "core/syncdiag.h"
#include "core/uiport.h"
#include "game/autosave.h"
#include "i18n/tr.h"
#include "net/desyncvote.h"
#include "net/leagueclient.h"
#include "net/netdrop.h"
#include "net/rejoin_internal.h"
#include "net/steamnet.h"
#include "net/turnsession.h"

// The players' games are no longer the same: once the turns have stopped and said whose copy everybody loads (net/turndesync.cpp), that computer
// saves its game and all of them load it, as when a player comes back (rejoin_reload.cpp).
namespace rejoin_impl {
namespace {
// For all of it, until everybody has the game.
constexpr uint64_t kRepairMs = 180000;
constexpr uint64_t kSaveMs = 60000;

struct Repair {
	// When the difference was known here; 0 without one.
	uint64_t since = 0;
	unsigned round = 0, donor = turns::kSeats;
	bool stopped = false, loaded = false;
	// This computer's save of its game, for the others.
	uint64_t askedAt = 0;
	std::string save;
};
Repair g_repair;

// What the match being played had of it already, and who left while it was stopped.
struct Kept {
	unsigned repairs = 0, absent = 0;
	uint32_t at = 0;
};
Kept g_kept;

unsigned Ms()
{
	return static_cast<unsigned>(GetTickCount64() - g_repair.since);
}

std::string Votes(const turns::Session &session)
{
	std::array<SyncSnapshot, turns::kSeats> states;
	const unsigned voted = session.SplitStates(states);
	std::string out;
	unsigned done = 0;
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (!(voted & (1u << i)) || (done & (1u << i))) continue;
		char state[48];
		sprintf_s(state, " have %08x at %u ms", states[i].Hash(), states[i].clock);
		out += out.empty() ? "seats" : "; seats";
		for (unsigned j = i; j < turns::kSeats; ++j) {
			if (!(voted & (1u << j)) || (done & (1u << j)) || !SyncSnapshotDiff(states[i], states[j]).empty()) continue;
			done |= 1u << j;
			out += " " + std::to_string(j);
		}
		out += state;
	}
	return out.empty() ? "no states" : out;
}

void Begin(const turns::Session &session)
{
	g_repair = {};
	g_repair.since = GetTickCount64();
	LogE("rejoin", "repair: the players' games differ since tick %u (%s); stopping, %u repairs before", session.SplitTick(), session.SplitReason().c_str(), g_kept.repairs);
	UiToast(Tr("The game was not the same for everyone: it stops for a few seconds and goes on."));
}

// The return of a player in the middle of this one's: the computer that brings them in cancels it, and the others wait for it to say so.
bool ReturnUnderWay()
{
	const std::string why = std::string(kDenyBusy) + "the game is about to be loaded again for everybody";
	if (g_session.role == kHost) HostCancel(why);
	else if (g_reload.phase == kRWaitAcks && !g_reload.round) ReloadCancel(why, false);
	else if (g_session.role == kOther && g_session.host) {
		const std::vector<uint64_t> others = OtherMembers();
		if (std::find(others.begin(), others.end(), g_session.host) == others.end()) RepairTakesOver();
	}
	return g_reload.phase != kRNone && !g_reload.round;
}

void Give(turns::Session &session)
{
	auto &r = g_repair;
	if (g_reload.phase != kRNone || !TurnStopped()) return;
	const auto failed = [&](const char *why) {
		LogW("rejoin", "repair: this computer cannot give its game (%s), %u ms", why, Ms());
		r.askedAt = 0;
		session.Unable();
	};
	const uint64_t now = GetTickCount64();
	if (!r.askedAt) {
		if (AutosavePending()) return;
		r.save = AutosaveRequestNamed(kSaveName);
		if (r.save.empty()) return failed("could not save the game");
		r.askedAt = now;
		return;
	}
	if (AutosavePending() || now - r.askedAt < 300) {
		if (now - r.askedAt > kSaveMs) failed("saving takes too long");
		return;
	}
	std::string save, cams;
	if (!ReadFileAll(DiskPath(r.save), save) || save.size() < 1024) return failed("the save was not found");
	ReadFileAll(DiskPath(r.save) + ".cameras", cams);
	LogI("rejoin", "repair: this computer's game is saved, %u bytes in %u ms; sending it, %u ms", static_cast<unsigned>(save.size()),
		static_cast<unsigned>(now - r.askedAt), Ms());
	RepairTakesOver();
	RaiseQuitTimeouts();
	r.askedAt = 0;
	ReloadBroadcastRepair(save, cams, r.round);
}
}

void RepairTick()
{
	auto *session = TurnSession();
	if (!session || !session->SplitTick() || ReloadCommitted()) return;
	auto &r = g_repair;
	if (!r.since) Begin(*session);
	if (ReturnUnderWay()) return;
	RaiseQuitTimeouts();
	if (TurnStopped()) {
		if (!r.stopped) LogI("rejoin", "repair: stopped after tick %u, %u ms", session->SplitTick(), Ms());
		r.stopped = true;
		TurnReportDesync();
	}
	const auto &copy = session->Chosen();
	// Two may decide at once, each naming somebody: the same round can change hands.
	if (copy.round != r.round || copy.donor != r.donor) {
		r.round = copy.round;
		r.donor = copy.donor;
		r.askedAt = 0;
		LogI("rejoin", "repair: vote %u, decided by seat %u: %s; seats %02x are right and seat %u gives the game%s, %u ms", copy.round, copy.decider,
			Votes(*session).c_str(), copy.group, copy.donor, copy.donor == session->Local() ? " (this computer)" : "", Ms());
		if (g_reload.round) {
			const bool same = g_reload.round == copy.round && copy.donor < turns::kSeats && g_reload.from == session->Roster()[copy.donor];
			if (!same) ReloadDrop();
		}
	}
	if (GetTickCount64() - r.since > kRepairMs) return TurnGiveUp("loading the game again takes too long");
	if (copy.round && copy.donor == session->Local()) Give(*session);
}

bool RepairUnderWay()
{
	return g_repair.since != 0;
}

void RepairStop(bool ended)
{
	if (!g_repair.since || (g_repair.loaded && !ended) || ReloadCommitted()) return;
	g_repair = {};
	if (g_reload.round) ReloadDrop();
	Unfreeze();
}

bool RepairAccepts(uint64_t peer, unsigned round)
{
	const auto *session = TurnSession();
	if (!session || !session->SplitTick()) return false;
	const auto &copy = session->Chosen();
	return copy.round == round && copy.donor < turns::kSeats && session->Roster()[copy.donor] == peer;
}

void RepairTakesOver()
{
	if (g_session.role != kOther) return;
	Unfreeze();
	ResetRole();
}

void RepairFailed(int phase, const std::string &why)
{
	auto *session = TurnSession();
	if (phase == kRWaitAcks) {
		if (session) session->Unable();
		return;
	}
	// Somebody else will give the game, or it takes too long and closes.
	if (phase < kRQuit) return;
	if (TurnRepairing()) {
		TurnGiveUp(why.c_str());
		return;
	}
	LogE("rejoin", "repair: the match could not be loaded again (%s), %u ms", why.c_str(), Ms());
	g_repair = {};
	// The new match may be there without its turns yet.
	RejoinExitToMenu(Game());
	LeagueMatchDesync();
	UiToast(Tr("The game was no longer the same for every player and cannot go on."), true);
	SteamLeaveLobby();
}

std::vector<uint64_t> RepairPeers()
{
	std::vector<uint64_t> out;
	const auto *session = TurnSession();
	if (!session) return out;
	const std::vector<uint64_t> others = OtherMembers();
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		const uint64_t id = session->Roster()[i];
		if (i != session->Local() && (session->Staying() & (1u << i)) && std::find(others.begin(), others.end(), id) != others.end()) out.push_back(id);
	}
	return out;
}

void RepairSeats(const std::vector<uint64_t> &peers, uint32_t &mask, uint32_t &absent)
{
	mask = absent = 0;
	const auto *session = TurnSession();
	if (!session) return;
	mask = 1u << session->Local();
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		if (std::find(peers.begin(), peers.end(), session->Roster()[i]) != peers.end()) mask |= 1u << i;
	}
	unsigned playing = 0, people = 0;
	NetDropPlaying(playing, people);
	absent = people & ~mask & ~TurnQuitSeats();
}

void RepairFillState(WireState &state, unsigned round)
{
	state.round = round;
	state.repairs = g_kept.repairs;
	state.repairedAt = g_kept.at;
	const auto *session = TurnSession();
	if (!round || !session) return;
	std::array<SyncSnapshot, turns::kSeats> states;
	const unsigned voted = session->SplitStates(states);
	++state.repairs;
	if (voted & (1u << session->Local())) state.repairedAt = states[session->Local()].clock;
	RepairSeats(RepairPeers(), state.mask, state.absent);
	// The addresses as every computer finds its own: this one's settings may have others.
	for (const OnlineMember &m : SteamCurrentRoom().members) {
		for (unsigned i = 0; m.number && i < turns::kSeats; ++i) {
			if ((state.mask & (1u << i)) && session->Roster()[i] == m.id) state.multi[4 + i] = 0x7f4d0000u | static_cast<uint32_t>(m.number);
		}
	}
}

void RepairFillRoom(turns::Room &room)
{
	room.repair = true;
	room.repairs = g_kept.repairs;
	room.repairedAt = g_kept.at;
	room.out = g_kept.absent;
}

void RepairNetworkStarted(const WireState &state)
{
	g_kept.repairs = state.repairs;
	g_kept.at = state.repairedAt;
	g_kept.absent = state.round ? state.absent & 0xff : 0;
	// A stop order that never came was of the match before.
	if (state.round) g_session.ignoreFreezeUntil = 0;
	// A player's return, on its way already, did it for everybody.
	else g_repair = {};
}

void RepairForget()
{
	g_repair = {};
	g_kept = {};
}

unsigned RepairAbsent()
{
	return g_kept.absent;
}

void RepairRefused(const turns::Session &session)
{
	const char *why = session.Refusal();
	LogW("rejoin", "repair: not done (%s), after %u in this match; tick %u: %s", *why ? why : session.Error().c_str(), g_kept.repairs, session.SplitTick(),
		Votes(session).c_str());
}

void RepairLoaded()
{
	g_repair.loaded = true;
	LeagueMatchRepaired();
	LogI("rejoin", "repair: loaded, %u ms", Ms());
}

void RepairRunning()
{
	if (!g_repair.since) return;
	LogI("rejoin", "repair: the match goes on, %u ms after it stopped (repair %u of this match, at %u s of its clock)", Ms(), g_kept.repairs, g_kept.at / 1000);
	g_repair = {};
	LeagueMatchRepaired();
}
}
