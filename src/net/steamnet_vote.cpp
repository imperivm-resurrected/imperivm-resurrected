// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/steamnet_internal.h"
#include "net/steamnet_vote.h"
#include "core/lagvote.h"

#include <algorithm>
#include <array>

#include "addr/state.h"
#include "addr/net.h"
#include "addr/world.h"
#include "core/buildid.h"
#include "core/leagueseats.h"
#include "core/log.h"
#include "core/uiport.h"
#include "game/gamelayout.h"
#include "game/gameroom.h"
#include "hooks/gamestate.h"
#include "hooks/tweaks.h"
#include "net/matchvote.h"
#include "net/matchexclusions.h"
#include "net/rejoin.h"
#include "net/spectator.h"

using namespace steamnet_impl;

namespace {
struct RoomMember {
	uint64_t id = 0;
	int number = 0;
};
struct NativeMatch {
	uint64_t lobby = 0, match = 0, owner = 0;
	void *game = nullptr;
	uint32_t membership = 0, generation = 0;
	DWORD observed = 0;
	int local = -1;
	unsigned active = 0;
	int number[8] = {};
	std::array<RoomMember, 8> setupPeers = {};
};
std::mutex g_nativeMx;
NativeMatch g_native, g_exit;
std::atomic<bool> g_exitReady{false};
std::atomic<uint32_t> g_generation{0};
uint64_t g_setupLobby = 0, g_setupOwner = 0;
std::array<RoomMember, 8> g_setupPeers = {};
std::atomic<uint64_t> g_hostedLobby{0};

// Steam-thread state. A positive owner announcement is only actionable on a machine that saw the individual votes.
MatchExclusions g_exclusions;
const SteamVoteRoom *g_votingRoom = nullptr;

// Only the game thread reads these native objects. The gate's connected mask omits the local player.
bool ReadSeats(NativeMatch &n)
{
	__try {
		if (!GameIsMultiplayer() || reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)()) return false;
		char *game = *reinterpret_cast<char **>(addr::kGame);
		if (!game || TweaksGamePaused(game)) return false;
		const char *transport = *reinterpret_cast<const char *const *>(addr::kTransport);
		const char *settings = *reinterpret_cast<const char *const *>(addr::kGameSettings);
		const char *gate = transport ? Field<const char *>(transport, 0x50) : nullptr;
		if (!settings || !gate) return false;
		n.local = Field<int>(transport, 0x4c);
		if (n.local < 0 || n.local >= 8 || layout::LocalPlayer(game) != layout::PlayerAt(game, n.local)) return false;
		const unsigned connected = Field<uint8_t>(gate, 0x108) | (1u << n.local);
		for (int i = 0; i < 8; ++i) {
			const char *p = layout::PlayerAt(game, i);
			if (!(connected & (1u << i)) || Field<int>(p, layout::kPlayerState) != layout::kStatePlaying ||
				Field<int>(layout::SettingsEntry(settings, i), layout::kEntryType) != 0 || Field<void *>(p, layout::kPlayerAi)) continue;
			n.active |= 1u << i;
			n.number[i] = RoomNumberOfAddress(Field<uint32_t>(settings, 0xdc8 + 4 * i));
			if (i != n.local && !n.number[i]) return false;
		}
		n.game = game;
		return (n.active & (1u << n.local)) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool Scope(uint64_t lobby, uint64_t match, uint64_t &owner)
{
	if (!lobby || !match || lobby != g_lobby || Data(lobby, "playing") != "1" || Data(lobby, "spec") == "1" ||
		!Data(lobby, "irm").empty() || Data(lobby, "t0ms") != std::to_string(match)) return false;
	owner = S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, lobby);
	return owner && Data(lobby, "laghost") == std::to_string(match) + "/" + std::to_string(owner);
}

std::string MemberValue(uint64_t lobby, uint64_t member, const char *key)
{
	const char *value = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberData(g_steam.mm, lobby, member, key);
	return value ? value : "";
}

SteamVoteRoom ReadRoom()
{
	NativeMatch n;
	{
		std::lock_guard<std::mutex> lock(g_nativeMx);
		n = g_native;
	}
	SteamVoteRoom room;
	if (!n.game || n.generation != g_generation || n.membership != SteamMembership() || GetTickCount() - n.observed > 3000 ||
		!Scope(n.lobby, n.match, room.owner) || room.owner != n.owner) return {};
	room.self = g_steam.me;
	room.lobby = n.lobby;
	room.match = n.match;
	unsigned found = 0;
	bool sawOwner = false;
	const int count = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, n.lobby);
	for (int j = 0; j < count; ++j) {
		const uint64_t id = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, n.lobby, j);
		const int number = SteamLobbyNumberOf(id);
		if (!id || number <= 0) continue;
		int slot = -1;
		for (int i = 0; i < 8; ++i) {
			if (!(n.active & (1u << i))) continue;
			if (i == n.local ? (id != room.self) : (n.number[i] != number)) continue;
			if (slot >= 0 || (i == n.local && n.number[i] && n.number[i] != number)) return {};
			slot = i;
		}
		if (slot < 0) continue;
		if ((found & (1u << slot)) || VoteRemoved(n.lobby, id) || std::none_of(n.setupPeers.begin(), n.setupPeers.end(),
			[id, number](const RoomMember &m) { return m.id == id && m.number == number; })) return {};
		found |= 1u << slot;
		sawOwner |= id == room.owner;
		room.peers.push_back({id, number, Name(id), MemberValue(n.lobby, id, "lagobs"), MemberValue(n.lobby, id, "lagballot"),
			id == room.self ? -1 : NetStatOf(id).ping});
	}
	if (found != n.active || !sawOwner) return {};
	room.election = Data(n.lobby, "lagvote");
	return room;
}

void SetMember(uint64_t lobby, uint64_t match, const char *key, const std::string &wire)
{
	uint64_t owner = 0;
	if (wire.size() <= 4096 && Scope(lobby, match, owner))
		S.SteamAPI_ISteamMatchmaking_SetLobbyMemberData(g_steam.mm, lobby, key, wire.c_str());
}

void ApplyDecisions(const SteamVoteRoom &room, uint64_t now)
{
	if (room.lobby) g_exclusions.Enter(room.lobby, room.match, room.owner);
	uint64_t owner = 0;
	if (!Scope(g_exclusions.Lobby(), g_exclusions.Match(), owner) || owner != g_exclusions.Owner()) {
		g_exclusions.CancelPending();
		return;
	}
	if (room.lobby) {
		const std::string list = Data(room.lobby, "lagout");
		for (const SteamVotePeer &p : room.peers)
			g_exclusions.Observe(p.id, list, MatchVoteApproved(room.lobby, room.match, p.id), now);
	}
	for (const uint64_t id : g_exclusions.TakeDue(now)) {
		g_rejoinAllowed.erase(id);
		DropTransfers(id);
		if (id == g_steam.me) {
			{
				std::lock_guard<std::mutex> lock(g_nativeMx);
				if (g_native.lobby == g_exclusions.Lobby() && g_native.match == g_exclusions.Match()) {
					g_exit = g_native;
					g_exitReady = true;
				}
			}
			Notice("You have been kicked from the room.");
			g_signal.kicked = true;
			UiWakeGameThread();
		}
		LogI("steam", "lag vote removed %llu from match %llu", static_cast<unsigned long long>(id), static_cast<unsigned long long>(g_exclusions.Match()));
	}
}
}

bool steamnet_impl::VoteRemoved(uint64 lobby, uint64 id)
{
	if (!g_exclusions.Blocks(lobby, id)) return false;
	return lobby == g_lobby || Data(lobby, "t0ms") == std::to_string(g_exclusions.Match());
}

void steamnet_impl::RefreshVoteMatch()
{
	if (g_lobby && g_lobby == g_exclusions.Lobby() && Data(g_lobby, "t0ms") != std::to_string(g_exclusions.Match())) g_exclusions.Enter(0, 0, 0);
}

void steamnet_impl::VoteMatchStart(uint64 lobby, uint64 match)
{
	const std::string host = match && g_hostedLobby.load() == lobby ? std::to_string(match) + "/" + std::to_string(g_steam.me) : "";
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, lobby, "laghost", host.c_str());
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, lobby, "lagvote", "");
}

void SteamVoteNetworkStarted()
{
	++g_generation;
}

void SteamVoteGameThreadTick()
{
	static DWORD sampled = 0;
	if (g_exitReady.exchange(false)) {
		NativeMatch exit;
		{
			std::lock_guard<std::mutex> lock(g_nativeMx);
			exit = g_exit;
		}
		if (exit.generation == g_generation && exit.membership == SteamMembership() && SteamRejoinLobby() == exit.lobby &&
			SteamGameStartedAtMs() == static_cast<long long>(exit.match) && RejoinExitToMenu(exit.game)) {
			SteamLeaveLobby(exit.membership);
			return;
		}
	}
	const DWORD now = GetTickCount();
	if (now - sampled < 500) return;
	sampled = now;
	NativeMatch n;
	const bool inSetup = GameRoomActive();
	{
		std::lock_guard<std::mutex> lock(g_lock);
		n.lobby = g_room.id;
		n.match = g_room.info.startedMs;
		n.membership = SteamMembership();
		n.generation = g_generation;
		if (inSetup) g_setupPeers = {};
		size_t index = 0;
		for (const auto &m : g_room.members) {
			if (m.owner) n.owner = m.id;
			if (inSetup && m.number && index < g_setupPeers.size()) g_setupPeers[index++] = {m.id, m.number};
		}
	}
	n.setupPeers = g_setupPeers;
	if (n.lobby && inSetup) {
		const GameRoomSnapshot setup = GameRoomGet();
		g_setupLobby = n.lobby;
		g_setupOwner = setup.online && setup.host == (n.owner == SteamOwnId()) ? n.owner : 0;
		g_hostedLobby = setup.host && g_setupOwner ? n.lobby : 0;
	}
	if (!n.lobby || n.lobby != g_setupLobby) {
		g_hostedLobby = 0;
		g_setupLobby = g_setupOwner = 0;
	}
	if (!n.match || !n.owner || n.owner != g_setupOwner || SpectatorWatching() || SpectatorViewing() ||
		RejoinBusy() || RejoinHosting() || !ReadSeats(n)) n = {};
	n.observed = now;
	std::lock_guard<std::mutex> lock(g_nativeMx);
	g_native = n;
}

void SteamVoteTick()
{
	static DWORD polled = 0;
	static uint64_t lastLobby = 0;
	static uint32_t generation = 0;
	const DWORD now = GetTickCount();
	if (generation != g_generation) {
		generation = g_generation;
		g_exclusions.CancelPending();
		MatchVoteTick({});
	}
	else if (g_lobby == lastLobby && now - polled < lagvote::kPingPollMs) return;
	lastLobby = g_lobby;
	polled = now;
	const SteamVoteRoom room = ReadRoom();
	g_votingRoom = &room;
	MatchVoteTick(room);
	g_votingRoom = nullptr;
	ApplyDecisions(room, GetTickCount64());
}

bool SteamVoteSetElection(uint64_t lobby, uint64_t match, const std::string &wire)
{
	uint64_t owner = 0;
	return wire.size() <= 4096 && Scope(lobby, match, owner) && owner == g_steam.me &&
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, lobby, "lagvote", wire.c_str());
}

void SteamVoteSetObservation(uint64_t lobby, uint64_t match, const std::string &wire) { SetMember(lobby, match, "lagobs", wire); }
void SteamVoteSetBallot(uint64_t lobby, uint64_t match, const std::string &wire) { SetMember(lobby, match, "lagballot", wire); }

bool SteamVoteRemove(uint64_t lobby, uint64_t match, uint64_t target)
{
	if (!g_votingRoom || !target || target == g_steam.me || !MatchVoteApproved(lobby, match, target)) return false;
	const SteamVoteRoom room = ReadRoom();
	if (room.lobby != lobby || room.match != match || room.owner != g_steam.me || room.peers.size() != g_votingRoom->peers.size() ||
		!std::equal(room.peers.begin(), room.peers.end(), g_votingRoom->peers.begin(),
			[](const SteamVotePeer &a, const SteamVotePeer &b) { return a.id == b.id && a.number == b.number; }) ||
		std::none_of(room.peers.begin(), room.peers.end(), [target](const SteamVotePeer &p) { return p.id == target; })) return false;
	for (const auto &p : room.peers) {
		if (p.id != room.self && (p.pingMs < 0 || (p.pingMs > lagvote::kHighPingMs) != (p.id == target))) return false;
	}
	const std::string epoch = std::to_string(match);
	const std::string old = Data(lobby, "lagout");
	const std::string ids = old.compare(0, epoch.size() + 1, epoch + ";") == 0 ? old.substr(epoch.size()) : "";
	return S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, lobby, "lagout", (epoch + IdListWith(ids, target)).c_str());
}
