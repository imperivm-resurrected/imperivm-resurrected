// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/steamnet_internal.h"
#include "core/log.h"
#include "net/hosthandoff.h"
#include <cstdio>
#include <cstdlib>

using namespace steamnet_impl;

namespace steamnet_impl {
namespace {
bool Set(const char *name, const std::string &value)
{
	return S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, name, value.c_str());
}

bool Closed(uint64 member, const std::string &key)
{
	const char *ack = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberData(g_steam.mm, g_lobby, member, "hostclosed");
	return ack && key == ack;
}

void EndTransfer()
{
	Set("hostsetup", "");
	Set("hostretry", "");
	Set("hostmove", "");
	S.SteamAPI_ISteamMatchmaking_SetLobbyJoinable(g_steam.mm, g_lobby, true);
}
}

OnlineHostTransfer ReadHostTransfer()
{
	OnlineHostTransfer t;
	t.key = Data(g_lobby, "hostmove");
	if (t.key.empty()) {
		t.key = Data(g_lobby, "hostretry");
		t.retry = !t.key.empty();
	}
	if (t.key.empty()) return t;
	unsigned long long from = 0, to = 0, serial = 0;
	if (sscanf_s(t.key.c_str(), "%llu/%llu/%llu", &from, &to, &serial) != 3 || !from || !to || from == to) return {};
	t.from = from;
	t.to = to;
	t.setup = Data(g_lobby, "hostsetup");
	t.oldHostClosed = !InLobby(g_lobby, from) || Closed(from, t.key);
	return t;
}

void StepHostTransfer()
{
	if (!OwnLobby()) return;
	const OnlineHostTransfer t = ReadHostTransfer();
	if (t.key.empty()) return;
	static std::string seen;
	static DWORD since = 0;
	if (t.retry) {
		seen.clear();
		return;
	}
	if (seen != t.key) {
		seen = t.key;
		since = GetTickCount();
	}
	const bool newOwner = t.to == g_steam.me;
	if (!newOwner && t.from != g_steam.me) return;
	bool guestsClosed = true;
	if (!newOwner) {
		const int n = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, g_lobby);
		for (int i = 0; i < n; i++) {
			const uint64 member = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, g_lobby, i);
			if (member != t.from && !Closed(member, t.key)) guestsClosed = false;
		}
	}
	switch (LobbyHostHandoff(newOwner, InLobby(g_lobby, t.to), guestsClosed, GetTickCount() - since)) {
	case LobbyHandoffAction::Wait: return;
	case LobbyHandoffAction::Recover:
		// Even a stalled game thread must not keep the Steam lobby locked forever.
		Set("hosting", "");
		Set("sl", "");
		Set("sd", "");
		if (Set("hostretry", t.key)) Set("hostmove", "");
		S.SteamAPI_ISteamMatchmaking_SetLobbyJoinable(g_steam.mm, g_lobby, true);
		seen.clear();
		Notice("The new host could not reopen the game. Retry from this room.");
		return;
	case LobbyHandoffAction::Commit:
		if (S.SteamAPI_ISteamMatchmaking_SetLobbyOwner(g_steam.mm, g_lobby, t.to)) {
			// The new host publishes its own spectator lobby after the native room has reopened.
			if (g_spectate.wanted || g_spectate.lobby) CloseSpectators();
			LogI("steam", "room %llu handed to %llu", g_lobby, t.to);
			return;
		}
		break;
	case LobbyHandoffAction::Cancel: break;
	}
	EndTransfer();
	Notice("The host transfer was cancelled. The original host keeps the room.");
}
}

void SteamOfferHost(uint64_t room, uint64_t player, const std::string &setup)
{
	Post([room, player, setup] {
		if (room != g_lobby || !OwnLobby() || player == g_steam.me || !InLobby(room, player) || IsBanned(room, player) ||
			Data(room, "playing") == "1" || !Data(room, "irm").empty() || !Data(room, "save").empty() || !ReadHostTransfer().key.empty()) return;
		const std::string key = std::to_string(g_steam.me) + "/" + std::to_string(player) + "/" + std::to_string(GetTickCount64());
		const int delay = g_spectate.wanted ? g_spectate.delay : -1;
		if (!S.SteamAPI_ISteamMatchmaking_SetLobbyJoinable(g_steam.mm, room, false) || !Set("hostspec", std::to_string(delay)) ||
			!Set("hostspecvis", std::to_string(g_spectate.visibility)) ||
			!Set("hostsetup", setup) || !Set("hostmove", key)) {
			EndTransfer();
			Notice("Could not transfer the room to this player.");
		}
	});
}

void SteamRetryHostTransfer(uint64_t room, const std::string &key)
{
	Post([room, key] {
		if (room != g_lobby || !OwnLobby()) return;
		const OnlineHostTransfer t = ReadHostTransfer();
		if (!t.retry || t.key != key || t.to != g_steam.me || !t.oldHostClosed) return;
		if (!S.SteamAPI_ISteamMatchmaking_SetLobbyJoinable(g_steam.mm, room, false)) return;
		if (!Set("hostmove", key)) {
			S.SteamAPI_ISteamMatchmaking_SetLobbyJoinable(g_steam.mm, room, true);
			return;
		}
		Set("hostretry", "");
	});
}

void SteamHostRoomClosed(uint64_t room, const std::string &key)
{
	Post([room, key] {
		if (room == g_lobby && ReadHostTransfer().key == key)
			S.SteamAPI_ISteamMatchmaking_SetLobbyMemberData(g_steam.mm, room, "hostclosed", key.c_str());
	});
}

void SteamFinishHostTransfer(uint64_t room, const std::string &key)
{
	Post([room, key] {
		if (room != g_lobby || !OwnLobby()) return;
		const OnlineHostTransfer t = ReadHostTransfer();
		if (t.to != g_steam.me || t.key != key || t.retry) return;
		const int delay = atoi(Data(room, "hostspec").c_str());
		Set("sl", "");
		Set("sd", "");
		if (delay >= 0) OpenSpectators(delay, atoi(Data(room, "hostspecvis").c_str()));
		Set("hosting", "1");
		EndTransfer();
	});
}
