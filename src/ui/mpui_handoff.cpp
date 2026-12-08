// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/mpui_internal.h"
#include "addr/state.h"
#include "core/log.h"
#include "core/names.h"
#include "net/hosthandoff.h"
#include "net/vnet.h"

namespace {
struct NativeTransfer {
	uint64_t room = 0;
	uint32_t membership = 0;
	std::string key;
	RoomSetup setup;
	bool closed = false, launched = false, applying = false, finished = false;
	DWORD lastClose = 0, seatsSince = 0, seatTick = 0;
	int originalSeat = -1;
	uint32_t custom[8] = {};
	HostGuestReconnect reconnect;
	DWORD requestAt = 0;
	GameRoomSlot slots[8];
} move;

bool Present(const State &st, const OnlineMember &m)
{
	if (!m.number || m.receiving >= 0) return false;
	for (const GameRoomSlot &s : st.game.slots) {
		if (s.used && s.type == 3 && PlayerNameMatches(m.name, s.name)) return true;
	}
	return false;
}

void RestoreChoices(int i, const GameRoomSlot &player, const GameRoomSnapshot &g)
{
	const GameRoomSlot &s = g.slots[i];
	if (player.race >= 0 && player.race < static_cast<int>(s.raceNames.size()) && player.race != s.race && s.fixedRace < 0)
		GameRoomSetRace(i, player.race);
	if (player.team >= 0 && player.team < g.teamChoices && player.team != s.team) GameRoomSetTeam(i, player.team);
	if (player.color >= 0 && player.color < 12 && player.color != s.color) GameRoomSetColor(i, player.color);
	if (player.bonus >= 0 && player.bonus != s.bonus) GameRoomSetBonus(i, player.bonus);
}

bool RestoreSeats(State &st, const GameRoomSnapshot &g)
{
	const DWORD now = GetTickCount();
	if (!move.seatsSince) move.seatsSince = now;
	if (now - move.seatsSince > 6000) return true;
	if (move.seatTick && now - move.seatTick < 400) return false;
	move.seatTick = now;
	// Put the new host back before rebuilding AI and closed rows. A scenario may constrain the available seat.
	if (move.originalSeat >= 0 && move.originalSeat < 8 && g.localSlot != move.originalSeat &&
		g.slots[move.originalSeat].exists && !g.slots[move.originalSeat].used && now - move.seatsSince < 1500) {
		GameRoomSwapSlots(g.localSlot, move.originalSeat);
		return false;
	}
	bool ready = true;
	for (int i = 0; i < 8; i++) {
		const GameRoomSlot &old = move.slots[i], &s = g.slots[i];
		if (!old.exists || !s.exists || s.scenario || (s.used && s.type == 3 && !s.local)) continue;
		if (!s.local) {
			const int type = old.type == 3 ? 0 : old.type;
			if (type < 0 || type > 2 || (type == 1 && !s.aiAllowed)) continue;
			if (s.type != type) {
				GameRoomSetSlotType(i, type);
				ready = false;
				continue;
			}
			if (type != 1 || !s.used) continue;
			if (old.nameSel >= 0 && old.nameSel < static_cast<int>(s.nameItems.size()) && old.nameSel != s.nameSel)
				GameRoomSetSlotItem(i, old.nameSel);
		}
		const GameRoomSlot &player = s.local && move.originalSeat >= 0 && move.originalSeat < 8 ? move.slots[move.originalSeat] : old;
		RestoreChoices(i, player, g);
		st.customColors[i] = s.local && move.originalSeat >= 0 && move.originalSeat < 8 ? move.custom[move.originalSeat] : move.custom[i];
	}
	return ready;
}

void RestoreGuest(State &st, bool active)
{
	if (!move.reconnect.room) return;
	if (!move.reconnect.Matches(st.room.id, SteamMembership()) || st.inOnlineGame || st.room.info.playing || st.room.owner ||
		*reinterpret_cast<void **>(addr::kGame) != nullptr) {
		move = {};
		return;
	}
	if (!active) {
		// The native room can briefly open and close on a failed attempt. Its closure must not leave our Steam lobby.
		const bool stalled = st.autoEntered && !g_flow.inJoin &&
			(!st.connecting || GetTickCount() - st.connectStart >= 65000);
		if (st.gameWasActive || stalled) {
			RetryHostRoomConnection(st);
			LogW("lobby", "transferred room did not stay open; retrying in the same lobby");
		}
		st.gameWasActive = false;
		st.gameClosedAt = st.closedRoomGen = 0;
		st.startingCover = false;
		return;
	}
	const GameRoomSnapshot g = GameRoomGet();
	if (g.host || !g.online || g.busy || g.localSlot < 0 || g.localSlot >= 8 || !g.slots[g.localSlot].used) return;
	if (!LocalReady(g) && move.originalSeat >= 0 && move.originalSeat < 8) {
		const GameRoomSlot &seat = g.slots[move.originalSeat];
		if (g.localSlot != move.originalSeat && seat.exists && !seat.used && seat.type == 0) {
			if (!move.requestAt) {
				move.requestAt = GetTickCount();
				SteamRequestSeat(move.originalSeat);
				return;
			}
			if (GetTickCount() - move.requestAt < 1800) return;
		}
		RestoreChoices(g.localSlot, move.slots[move.originalSeat], g);
		if (move.custom[move.originalSeat] && !st.room.info.teamColors) SteamRequestColor(g.localSlot, move.custom[move.originalSeat]);
	}
	LogI("lobby", "reconnected to the game room after host transfer (slot %d)", g.localSlot + 1);
	move = {};
}
}

bool HostRoomReconnecting(const State &st)
{
	return move.reconnect.Matches(st.room.id, SteamMembership()) && !st.room.owner && !st.inOnlineGame && !st.room.info.playing;
}

bool HostReconnectMayStart(const State &st)
{
	return !HostRoomReconnecting(st) || move.reconnect.CanAttempt(GetTickCount());
}

uint32_t HostRoomReconnectAddress(const State &st)
{
	for (const OnlineMember &m : st.room.members) {
		if (m.owner && !m.me && m.number > 0 && m.number <= 65535) return VnetRoomAddress(m.number);
	}
	return 0;
}

bool RetryHostRoomConnection(State &st)
{
	if (!HostRoomReconnecting(st)) return false;
	move.reconnect.Failed(GetTickCount());
	g_autoJoin = {};
	st.classicPending = st.connecting = st.autoEntered = false;
	return true;
}

void CancelHostRoomReconnect(State &st)
{
	if (!move.reconnect.room) return;
	move = {};
	// LeaveLobby is asynchronous. Do not let the next paint restart a cancelled join.
	st.autoEntered = true;
}

bool CanTransferHost(const State &st)
{
	const GameRoomSnapshot &g = st.game;
	if (!st.room.id || !st.room.owner || !g.active || !g.host || !g.online || g.busy || g.picker || g.optionsLocked ||
		LocalReady(g) || st.inOnlineGame || st.setupApply.on || !st.room.transfer.key.empty() || st.room.members.size() < 2 ||
		!st.room.restarting.empty() || !st.room.info.saveName.empty() || !st.hostSave.name.empty() || !st.room.info.leagueTag.empty()) return false;
	for (const OnlineMember &m : st.room.members) {
		if (!m.me && !Present(st, m)) return false;
	}
	return true;
}

void PaintHostChoices(Painter &p, const State &st)
{
	const int n = static_cast<int>(st.hostCandidates.size());
	const Dialog d = DialogBegin(p, st.viewW, st.viewH, 500, 184 + 40 * n, "Transfer host");
	DialogText(p, d, 61, "Players reconnect automatically and must ready up again. Check seats and player choices before starting.");
	for (int i = 0; i < n; i++) {
		for (const OnlineMember &m : st.room.members) {
			if (m.id != st.hostCandidates[i]) continue;
			const bool raw = p.raw;
			p.raw = true;
			p.Button(d.BodyX(), d.BodyTop() + 64 + 40 * i, d.BodyW(), 36, m.name, kTransferChoose, i, st.mouseX, st.mouseY, CanTransferHost(st));
			p.raw = raw;
		}
	}
	DialogButtons(p, d, {{"Cancel", kSetupCancel}}, st.mouseX, st.mouseY);
}

void ChooseHost(State &st, int row)
{
	if (st.setupDialog != kTransferOpen || row < 0 || row >= static_cast<int>(st.hostCandidates.size())) return;
	st.setupDialog = 0;
	if (!CanTransferHost(st)) return;
	for (const OnlineMember &m : st.room.members) {
		if (!m.me && m.id == st.hostCandidates[row]) SteamOfferHost(st.room.id, m.id, EncodeHostSetup(st));
	}
}

bool StepHostRoom(State &st, bool active)
{
	const OnlineHostTransfer &t = st.room.transfer;
	if (!st.room.id || t.key.empty() || st.inOnlineGame || st.room.info.playing) {
		if (st.changingHost) {
			st.gameWasActive = active;
			st.connecting = false;
			st.changingHost = false;
			st.autoEntered = false;
			if (move.launched && !active) {
				g_flow.hostPending = false;
				st.classicPending = false;
			}
			if (move.closed && !st.room.owner) move.reconnect = {move.room, move.membership};
			else move = {};
		}
		RestoreGuest(st, active);
		return false;
	}
	const uint64_t me = SteamOwnId();
	if (st.room.id != move.room || t.key != move.key) {
		move = {};
		move.room = st.room.id;
		move.membership = SteamMembership();
		move.key = t.key;
		const GameRoomSnapshot snap = GameRoomGet();
		if (snap.active) move.originalSeat = snap.localSlot;
		for (int i = 0; i < 8; i++) {
			move.slots[i] = snap.slots[i];
			move.custom[i] = CustomColorOf(st, snap, i);
		}
		st.setupDialog = 0;
		st.dropOpen = false;
		st.focus = kNoField;
		st.predicted.clear();
	}
	st.changingHost = true;
	st.gameClosedAt = 0;
	st.gameWasActive = false;
	st.closedRoomGen = 0;
	st.startingCover = false;
	st.open = true;
	if (t.to == me && move.setup.name.empty() && !DecodeHostSetup(t.setup, move.setup)) return true;
	if (t.retry && t.to == me && move.closed && st.room.owner) {
		g_flow.hostPending = false;
		st.classicPending = st.connecting = false;
		move.launched = active;
		move.finished = false;
		return true;
	}
	const HostHandoffAction action = NativeHostHandoff(me == t.from, me == t.to, st.room.owner, active, move.closed, t.oldHostClosed, move.launched);
	switch (action) {
	case HostHandoffAction::Close:
		if (!move.lastClose || GetTickCount() - move.lastClose >= 2000) {
			move.lastClose = GetTickCount();
			GameRoomCancel();
		}
		break;
	case HostHandoffAction::Acknowledge:
		SteamHostRoomClosed(st.room.id, t.key);
		move.closed = true;
		break;
	case HostHandoffAction::Host:
		if (t.retry) break;
		move.launched = true;
		move.applying = false;
		move.seatsSince = move.seatTick = 0;
		DoAction(kHostGame, 0);
		break;
	case HostHandoffAction::Restore: {
		const GameRoomSnapshot snap = GameRoomGet();
		if (!snap.host || snap.busy || snap.localSlot < 0 || move.finished) break;
		if (!move.applying) {
			st.game = snap;
			StartRoomSetup(st, move.setup);
			move.applying = true;
		}
		StepRoomSetup(st, snap);
		if (!st.setupApply.on && RestoreSeats(st, snap)) {
			SteamFinishHostTransfer(st.room.id, t.key);
			move.finished = true;
		}
		break;
	}
	case HostHandoffAction::Wait: break;
	}
	return true;
}
