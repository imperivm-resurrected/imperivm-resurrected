// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/steamnet_internal.h"

#include "core/log.h"
#include "game/roomreadyultimatum.h"
#include <cstdio>

using namespace steamnet_impl;

namespace {
struct ReadyNotice {
	uint64_t room = 0, owner = 0, until = 0;
	uint32_t membership = 0;
	unsigned seq = 0;
	std::string wire;
};

// Steam thread only. An owner's clock starts when Steam accepts its deadline.
ReadyNotice g_noticeClock;

bool NormalRoom(const OnlineRoom &room)
{
	return room.id && !room.info.playing && !room.info.spectate && room.info.leagueTag.empty() &&
		room.transfer.key.empty() && !room.contentSync;
}

unsigned ServerTime()
{
	ISteamUtils *utils = S.SteamAPI_SteamUtils_v011();
	return utils && S.SteamAPI_ISteamUtils_GetServerRealTime ? S.SteamAPI_ISteamUtils_GetServerRealTime(utils) : 0;
}
}

namespace steamnet_impl {
void ReadReadyUltimatum(OnlineRoom &room, uint64 owner)
{
	const uint32_t membership = g_membership;
	if (room.id != g_noticeClock.room || owner != g_noticeClock.owner || membership != g_noticeClock.membership)
		g_noticeClock = {};
	if (!NormalRoom(room)) {
		if (room.owner && g_noticeClock.until)
			S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, room.id, "readyuntil", "");
		g_noticeClock = {};
		return;
	}
	if (!room.owner) {
		const std::string wire = Data(room.id, "readyuntil");
		if (wire.empty()) {
			g_noticeClock = {};
			return;
		}
		if (wire != g_noticeClock.wire) {
			unsigned long long sender = 0;
			unsigned seq = 0, end = 0;
			const unsigned now = ServerTime();
			if (!now || sscanf_s(wire.c_str(), "%llu/%u/%u", &sender, &seq, &end) != 3 || sender != owner ||
				end <= now || end - now > kRoomReadyUltimatumMs / 1000) return;
			// Steam's server clock has second precision. Convert once, so receiving the same data never extends the timer.
			g_noticeClock = {room.id, owner, GetTickCount64() + (end - now) * 1000, membership, seq, wire};
		}
	}
	room.readyUltimatumSeq = g_noticeClock.seq;
	room.readyUltimatumUntil = g_noticeClock.until;
}
}

bool SteamSendReadyUltimatum(uint64_t room, unsigned seq, int ms)
{
	if (!room || !SteamOnlineReady() || !S.SteamAPI_ISteamUtils_GetServerRealTime ||
		(ms >= 0 && ms != kRoomReadyUltimatumMs)) return false;
	uint32_t membership;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_leave.active || g_room.id != room || !g_room.owner || (ms >= 0 && !NormalRoom(g_room))) return false;
		membership = g_membership;
	}
	Post([room, membership, seq, ms] {
		if (room != g_lobby || membership != g_membership || !OwnLobby()) return;
		ReadyNotice notice;
		if (ms >= 0) {
			const unsigned now = ServerTime();
			if (!now || g_leave.active || Data(room, "playing") == "1" || !Data(room, "irm").empty() ||
				Data(room, "spec") == "1" || !ReadHostTransfer().key.empty()) return;
			notice = {room, g_steam.me, 0, membership, seq, std::to_string(g_steam.me) + "/" + std::to_string(seq) +
				"/" + std::to_string(now + ms / 1000)};
		}
		if (!S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, room, "readyuntil", notice.wire.c_str())) {
			LogW("room", "could not publish ready deadline %u", seq);
			return;
		}
		if (ms >= 0) notice.until = GetTickCount64() + ms;
		g_noticeClock = notice;
		UpdateRoom();
	});
	return true;
}

bool SteamReadyUltimatumPublished(uint64_t room, unsigned seq)
{
	std::lock_guard<std::mutex> lock(g_lock);
	return !g_leave.active && g_room.id == room && g_room.owner && NormalRoom(g_room) &&
		g_room.readyUltimatumUntil && g_room.readyUltimatumSeq == seq;
}

int SteamReadyUltimatumLeftMs(uint64_t room)
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_leave.active || room != g_room.id || !g_room.readyUltimatumUntil) return -1;
	const uint64_t now = GetTickCount64();
	if (now < g_room.readyUltimatumUntil) return static_cast<int>(g_room.readyUltimatumUntil - now);
	return g_room.owner ? 0 : -1;
}
