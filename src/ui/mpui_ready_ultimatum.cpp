// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/mpui_internal.h"

#include "game/roomreadyultimatum.h"
#include "i18n/tr.h"
#include "ui/modui.h"
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <vector>

namespace mpui_impl {
namespace {
struct ReadyRequest {
	uint64_t epoch = 0, lobby = 0;
	std::vector<uint64_t> invited;
	RoomReadyUltimatum timer;
};
ReadyRequest g_request;
unsigned g_sequence = 0;

bool PendingGuest(const GameRoomSlot &s)
{
	return s.session && !s.ready;
}

void EndRequest(std::unique_lock<std::mutex> &lock)
{
	const uint64_t epoch = g_request.epoch, lobby = g_request.lobby;
	const unsigned seq = g_sequence;
	const bool announced = g_request.invited.empty();
	g_request = {};
	lock.unlock();
	if (!lobby) GameRoomEndReadyWarningNow(epoch);
	else if (announced) SteamSendReadyUltimatum(lobby, seq, -1);
}

void WarningFailed(std::unique_lock<std::mutex> &lock)
{
	EndRequest(lock);
	ModUiToast(Tr("The ready check was cancelled because the warning could not be sent."), true);
}
}

bool CanRequestRoomReady(const State &st)
{
	if (g_request.epoch || !IsReadyUltimatumRoom(st) || !st.game.host || (st.room.id && !st.room.owner)) return false;
	for (const GameRoomSlot &slot : st.game.slots) {
		if (PendingGuest(slot)) return true;
	}
	return false;
}

void RequestRoomReady(const State &st)
{
	if (!CanRequestRoomReady(st)) return;
	const GameRoomSnapshot snap = GameRoomGet();
	if (!snap.active || !snap.online || !snap.host || !snap.roomEpoch || snap.roomEpoch != st.game.roomEpoch) return;
	for (const GameRoomSlot &slot : snap.slots) {
		if (PendingGuest(slot)) g_request.invited.push_back(slot.session);
	}
	if (g_request.invited.empty()) return;
	g_request.epoch = snap.roomEpoch;
	g_request.lobby = st.room.id;
	++g_sequence;
}

int RoomReadyUltimatumLeftMs(const State &st)
{
	if (!IsReadyUltimatumRoom(st)) return -1;
	if (!st.game.host) return st.room.id ? SteamReadyUltimatumLeftMs(st.room.id) : GameRoomLanReadyLeftMs(st.game.roomEpoch);
	if (!g_request.epoch || g_request.epoch != st.game.roomEpoch || g_request.lobby != st.room.id) return -1;
	if (!g_request.invited.empty()) return kRoomReadyUltimatumMs;
	if (!g_request.lobby) return g_request.timer.LeftMs(GetTickCount());
	if (!SteamReadyUltimatumPublished(st.room.id, g_sequence)) return kRoomReadyUltimatumMs;
	return SteamReadyUltimatumLeftMs(st.room.id);
}

void TickRoomReadyUltimatum()
{
	std::unique_lock<std::mutex> lock(g_lock);
	if (!g_request.epoch) return;
	const State &st = g_s;
	const GameRoomSnapshot snap = GameRoomGet();
	if (!IsReadyUltimatumRoom(st) || !snap.active || !snap.online || !snap.host || snap.roomEpoch != g_request.epoch ||
		st.room.id != g_request.lobby || (st.room.id && !st.room.owner)) {
		EndRequest(lock);
		return;
	}
	std::vector<uint64_t> present, pending;
	for (const GameRoomSlot &slot : snap.slots) {
		if (slot.session) present.push_back(slot.session);
		if (PendingGuest(slot)) pending.push_back(slot.session);
	}
	if (!g_request.invited.empty()) {
		const bool stillPending = std::any_of(pending.begin(), pending.end(), [](uint64_t id) {
			return std::find(g_request.invited.begin(), g_request.invited.end(), id) != g_request.invited.end();
		});
		if (!stillPending) {
			EndRequest(lock);
			return;
		}
		const uint64_t lobby = g_request.lobby;
		lock.unlock();
		const bool sent = lobby ? SteamSendReadyUltimatum(lobby, g_sequence, kRoomReadyUltimatumMs) :
			GameRoomSendReadyWarningNow(snap.roomEpoch, Tr("Ready check: guests who are not ready in 30 seconds will be removed."));
		lock.lock();
		if (!sent) {
			WarningFailed(lock);
			return;
		}
		g_request.timer.Start(snap.roomEpoch, GetTickCount(), g_request.invited);
		g_request.invited.clear();
	}
	const DWORD now = GetTickCount();
	const bool published = !st.room.id || SteamReadyUltimatumPublished(st.room.id, g_sequence);
	if (!published && g_request.timer.LeftMs(now) == 0) {
		WarningFailed(lock);
		return;
	}
	const bool warningElapsed = !st.room.id || (published && SteamReadyUltimatumLeftMs(st.room.id) == 0);
	const auto expired = g_request.timer.Step(snap.roomEpoch, now, present, pending, warningElapsed);
	if (g_request.timer.LeftMs(now) >= 0) return;
	EndRequest(lock);
	for (uint64_t session : expired) GameRoomKickUnreadyNow(snap.roomEpoch, session);
}
}
