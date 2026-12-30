// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <set>
#include "MinHook.h"
#include "game/autosave.h"
#include "game/gamelayout.h"
#include "core/log.h"
#include "net/leagueclient.h"
#include "net/mpsave.h"
#include "net/netdrop.h"
#include "net/steamnet.h"
#include "i18n/tr.h"
#include "addr/engine.h"
#include "addr/state.h"
#include "addr/net.h"
#include "addr/world.h"

#include "net/rejoin_internal.h"
#include "core/uiport.h"

using namespace rejoin_impl;

namespace rejoin_impl {
namespace {
void HostDeny(uint64_t peer, const std::string &why)
{
	LogI("rejoin", "rejecting %llu (%s)", static_cast<unsigned long long>(peer), why.c_str());
	SteamRejoinSend(peer, kRjDeny, why);
}
}
}

namespace rejoin_impl {
void HostCancel(const std::string &why)
{
	LogW("rejoin", "cancelled (%s)", why.c_str());
	if (g_session.phase == kHWaitFreeze && !g_session.frozen) g_session.ignoreFreezeUntil = GetTickCount() + 120000;
	for (uint64_t m : OtherMembers()) SteamRejoinSend(m, kRjCancel, why);
	if (g_session.peer) SteamRejoinSend(g_session.peer, kRjCancel, why);
	if (!TurnRepairing()) UiToast(Tr("Couldn't bring the player back into the game: ") + why, true);
	Unfreeze();
	ResetRole();
}

void HostOnRequest(uint64_t peer, int number)
{
	if (g_session.role == kHost && peer == g_session.peer) {
		if (g_session.phase == kHWaitJoin) return;
		LogI("rejoin", "%llu asks to join again (their game closed halfway); starting over",
			static_cast<unsigned long long>(peer));
		Unfreeze();
		ResetRole();
	}
	if (g_session.role == kBack) return HostDeny(peer, std::string(kDenyOut) + "is not in the game either");
	if (TurnRepairing()) return HostDeny(peer, std::string(kDenyBusy) + "the game is about to be loaded again for everybody");
	if (g_session.role != kNoRole || g_reload.phase != kRNone) return HostDeny(peer, std::string(kDenyBusy) + "another player is already rejoining");
	if (!InOnlineGame()) return HostDeny(peer, std::string(kDenyOut) + "the host is no longer in that game");
	const OnlineRoom room = SteamCurrentRoom();
	if (!room.owner) {
		for (const OnlineMember &m : room.members) {
			if (!m.owner || m.me || m.id == peer) continue;
			LogI("rejoin", "%llu asks to return, but the room is held by %s: sending them there", static_cast<unsigned long long>(peer),
				m.name.c_str());
			SteamRejoinSend(peer, kRjDeny, std::string(kOwnerRedirect) + std::to_string(m.id) + "|" + m.name);
			return;
		}
		return HostDeny(peer, std::string(kDenyOut) + "the host is no longer in that game");
	}
	void *game = Game();
	if (!TurnWaiting() && reinterpret_cast<IntThis_t>(Vt(game)[kSlotIsPaused])(game)) {
		return HostDeny(peer, "the game is paused; ask them to resume it and try again");
	}
	char *t = Transport();
	const int slot = SlotOfNumber(number);
	const int hostIndex = *reinterpret_cast<int *>(t + 0x4c);
	char *gate = *reinterpret_cast<char **>(t + 0x50);
	if (slot < 0 || slot == hostIndex || !gate) return HostDeny(peer, "your spot in the game could not be found");
	// A player defeated, or who surrendered, has no army to come back to: the return would stop and reload everyone's game for nothing.
	if (slot < 16 && *reinterpret_cast<const int *>(layout::PlayerAt(static_cast<const char *>(game), slot) + layout::kPlayerState) != layout::kStatePlaying) {
		return HostDeny(peer, std::string(kDenyOut) + "you are out of that game: you were defeated or surrendered");
	}
	// Whoever dropped comes back to the army the AI plays for them, in a league game within their five minutes; the stop order takes the AI
	// away on every computer (NetDropAiRelease).
	if (slot < 16 && *reinterpret_cast<void **>(static_cast<char *>(game) + 0x12cc + slot * 800 + 0x88)) {
		if (!NetDropAiReturnable(slot)) return HostDeny(peer, "you left that game and your army is controlled by the AI");
		if (!LeagueTeamDropOpen(slot)) return HostDeny(peer, "you were away for more than 5 minutes: the AI keeps your army");
	}
	if (ConnectedSeats(t) & (1u << slot)) {
		SteamRejoinSend(peer, kRjWait, "");
		static DWORD lastLog = 0;
		if (GetTickCount() - lastLog > 10000) {
			lastLog = GetTickCount();
			LogI("rejoin", "%llu asks to return, but the game still has them as connected: they should wait", static_cast<unsigned long long>(peer));
		}
		return;
	}
	{
		std::set<int> present;
		for (const OnlineMember &m : room.members) {
			if (m.number) present.insert(m.number);
		}
		char *gs = *reinterpret_cast<char **>(addr::kGameSettings);
		for (int i = 0; gs && i < 8; i++) {
			if (i == slot || i == hostIndex || !(ConnectedSeats(t) & (1u << i))) continue;
			const uint32_t ip = *reinterpret_cast<uint32_t *>(gs + 0xdc8 + i * 4);
			int k = 0;
			if ((ip & 0xffffff00u) == 0x7f4d0000u) k = static_cast<int>(ip & 0xff);
			else if ((ip & 0x00ffffffu) == 0x00004d7fu) k = static_cast<int>(ip >> 24);
			if (!k || present.count(k)) continue;
			SteamRejoinSend(peer, kRjWait, "");
			static DWORD lastOtherLog = 0;
			if (GetTickCount() - lastOtherLog > 10000) {
				lastOtherLog = GetTickCount();
				LogI("rejoin", "%llu asks to return, but the game is still waiting for slot %d (it left the room): they should wait",
					static_cast<unsigned long long>(peer), i);
			}
			return;
		}
	}
	char *player = static_cast<char *>(game) + 0x12cc + slot * 800;
	LogD("rejoin", "slot %d, AI of player %p", slot, *reinterpret_cast<void **>(player + 0x88));
	g_session.role = kHost;
	g_session.phase = kHWaitJoin;
	g_session.peer = peer;
	g_session.slot = slot;
	g_session.deadline = GetTickCount() + 60000;
	SteamRejoinAllow(peer);
	SteamRejoinSend(peer, kRjAccept, std::to_string(SteamRejoinLobby()));
	LogI("rejoin", "%llu returns to slot %d (127.77.0.%d)", static_cast<unsigned long long>(peer), slot, number);
}
}

namespace rejoin_impl {
namespace {
bool QueueSlotCommand(const char *prefix, int slot)
{
	char *game = static_cast<char *>(Game());
	void *player = game ? *reinterpret_cast<void **>(game + 0x12c8) : nullptr;
	if (!player) return false;
	void *cmd = reinterpret_cast<Create_t>(addr::kCmdMessageCreate)();
	if (!cmd) return false;
	const std::string text = std::string(prefix) + std::to_string(slot);
	reinterpret_cast<Assign_t>(addr::kStringAssign)(static_cast<char *>(cmd) + 0xc, nullptr, text.c_str(), static_cast<unsigned>(text.size()));
	reinterpret_cast<ThisPtr_t>(Vt(cmd)[3])(cmd, nullptr, player);
	reinterpret_cast<ThisPtr_t>(addr::kQueueCommand)(game, nullptr, cmd);
	return true;
}
}

// Whoever was coming back and did not make it left an army nobody plays: the lowest of the players still in asks for the AI again.
void UnattendedTick()
{
	static DWORD since = 0;
	char *t = Transport();
	const unsigned local = t ? Field<unsigned>(t, 0x4c) : 8;
	const unsigned others = ConnectedSeats(t);
	const int slot = g_session.role == kNoRole && g_reload.phase == kRNone && !TurnRepairing() && local < 8 && !(others & ((1u << local) - 1)) &&
		!reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)() ? NetDropUnattended(others | (1u << local)) : -1;
	if (slot < 0) {
		since = 0;
		return;
	}
	if (!since) since = GetTickCount() | 1;
	// The others may still be stopped: what is left of the return gets there first.
	if (static_cast<int>(GetTickCount() - since) < 3000) return;
	since = 0;
	if (QueueSlotCommand(kAgainPrefix, slot)) LogI("rejoin", "slot %d is nobody's: asking for the AI", slot);
}

std::string BuildState(const std::string &saveData, unsigned round)
{
	char *t = Transport();
	WireState ws = {};
	ws.magic = kWireMagic;
	ws.tick = *reinterpret_cast<int *>(t + 0x54);
	ws.hash58 = *reinterpret_cast<uint32_t *>(t + 0x58);
	ws.rules = CurrentRules();
	NetDropRecord(ws.drops);
	const int back = round ? -1 : g_session.slot;
	const turns::DropWait::Record waits = TurnWaitSave(back);
	ws.waited = waits.used;
	ws.several = waits.several;
	std::copy(waits.left.begin(), waits.left.end(), ws.waitLeft);
	const int hostIndex = *reinterpret_cast<int *>(t + 0x4c);
	ws.mask = ConnectedSeats(t) | (1u << hostIndex);
	if (back >= 0) ws.mask &= ~(1u << back);
	ws.slot = back;
	if (char *gs = *reinterpret_cast<char **>(addr::kGameSettings)) memcpy(ws.multi, gs + 0xdb8, sizeof(ws.multi));
	for (const OnlineMember &m : SteamCurrentRoom().members) {
		if (m.me && m.number && hostIndex >= 0 && hostIndex < 8) ws.multi[4 + hostIndex] = 0x7f4d0000u | static_cast<uint32_t>(m.number);
	}
	RepairFillState(ws, round);
	std::string settings;
	ReadFileAll(DiskPath("profiles/lastsettings.usr"), settings);
	ws.settingsSize = static_cast<uint32_t>(settings.size());
	ws.saveSize = static_cast<uint32_t>(saveData.size());
	LogD("rejoin", "state at tick %d (fingerprint %08x, mask %02x, settings %u, save %u)", ws.tick, ws.hash58, ws.mask, ws.settingsSize, ws.saveSize);
	return std::string(reinterpret_cast<const char *>(&ws), sizeof(ws)) + settings;
}
}

namespace rejoin_impl {
void HostTick()
{
	if (g_session.role != kHost) return;
	if (g_session.deadline && static_cast<int>(GetTickCount() - g_session.deadline) > 0) return HostCancel("took too long");
	if (!InOnlineGame()) {
		ResetRole();
		Unfreeze();
		return;
	}
	if (g_session.phase != kHWaitJoin) {
		static DWORD goneSince = 0;
		bool inRoom = false;
		for (const OnlineMember &m : SteamCurrentRoom().members) inRoom = inRoom || m.id == g_session.peer;
		if (inRoom) goneSince = 0;
		else if (!goneSince) goneSince = GetTickCount();
		else if (GetTickCount() - goneSince > 3000) {
			goneSince = 0;
			return HostCancel("left the room (their game closed)");
		}
	}
	if (g_session.phase == kHWaitJoin) {
		for (const OnlineMember &m : SteamCurrentRoom().members) {
			if (m.id != g_session.peer || !m.number) continue;
			g_session.ignoreFreezeUntil = 0;
			g_session.peerName = m.name;
			// The freeze is a command of the game: it only runs while the game does.
			if (!QueueSlotCommand(kMagicPrefix, g_session.slot)) return HostCancel("could not pause the game");
			g_session.phase = kHWaitFreeze;
			g_session.deadline = GetTickCount() + 30000;
			LogI("rejoin", "%s is in the room; pausing the game", m.name.c_str());
			UiToast(m.name + Tr(" is rejoining the game: it pauses for a few seconds while they join."));
			return;
		}
	}
	else if (g_session.phase == kHWaitFreeze && g_session.frozen) {
		if (AutosavePending()) return;
		g_session.savePath = AutosaveRequestNamed(kSaveName);
		if (g_session.savePath.empty()) return HostCancel("could not save the game");
		g_session.saveAskedAt = GetTickCount();
		g_session.phase = kHWaitSave;
		g_session.deadline = GetTickCount() + 60000;
	}
	else if (g_session.phase == kHWaitSave) {
		if (AutosavePending() || GetTickCount() - g_session.saveAskedAt < 300) return;
		std::string save;
		if (!ReadFileAll(DiskPath(g_session.savePath), save) || save.size() < 1024) return HostCancel("the save was not found");
		// The turns have no way in for one player alone: the match starts again for everyone from the same save.
		std::string cams;
		ReadFileAll(DiskPath(g_session.savePath) + ".cameras", cams);
		ReloadBroadcast(save, cams, g_session.peerName, g_session.peer);
		ResetRole();
	}
}

bool SaysBusy(const std::string &why)
{
	return why.compare(0, strlen(kDenyBusy), kDenyBusy) == 0;
}

void BackWait()
{
	// Out of the room meanwhile: whoever is in it and not in the match would be counted with the players.
	if (g_session.phase == kBWaitData) {
		SteamRejoinJoinEnd();
		SteamLeaveLobby();
	}
	Unfreeze();
	g_session.phase = kBWaitAccept;
	g_session.joinTries = 0;
	g_session.joinRetryAt = 0;
	g_session.deadline = GetTickCount() + 180000;
	g_session.lastRequest = GetTickCount();
	LogI("rejoin", "%s is busy with the match; asking again until it is over", g_session.peerName.c_str());
	SetStatus(g_session.peerName + Tr(" is bringing another player into the game; as soon as they finish, you will join."));
}

void BackFail(const std::string &why)
{
	LogW("rejoin", "failed (%s)", why.c_str());
	SteamRejoinJoinEnd();
	if (g_session.peer && g_session.phase >= kBWaitData && g_session.phase != kBFailed) SteamRejoinSend(g_session.peer, kRjCancel, why);
	Unfreeze();
	if (g_session.phase >= kBWaitData && g_session.phase != kBFailed) SteamLeaveLobby();
	g_session.phase = kBFailed;
	SetStatus(Tr("Couldn't rejoin the game: ") + Tr(why), true);
}
}

namespace rejoin_impl {
bool LoadSettings(const std::string &vfsPath, int slot, const WireState &wire)
{
	void *settings = nullptr;
	__try {
		void *stream = reinterpret_cast<OperatorNew_t>(addr::kOperatorNew)(0x40);
		reinterpret_cast<ThisInt_t>(addr::kStreamLoadCtor)(stream, nullptr, 1);
		reinterpret_cast<StreamOpen_t>(Vt(stream)[0x8 / 4])(stream, nullptr, vfsPath.c_str());
		char *obj = static_cast<char *>(reinterpret_cast<LoadObject_t>(Vt(stream)[0x54 / 4])(stream, nullptr, nullptr, 0, 0));
		if (obj) {
			char *base = obj + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(obj + 4) + 4);
			settings = reinterpret_cast<IsKindOf_t>(Vt(base)[1])(base, nullptr, *reinterpret_cast<const char **>(addr::kClassNameBasicSettings));
		}
		reinterpret_cast<ThisOnly_t>(Vt(stream)[0xc / 4])(stream);
		reinterpret_cast<ThisInt_t>(Vt(stream)[0])(stream, nullptr, 1);
		if (!settings) return false;
		char *s = static_cast<char *>(settings);
		char *sbase = s + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(s + 4) + 4);
		if (!reinterpret_cast<IsKindOf_t>(Vt(sbase)[1])(sbase, nullptr, *reinterpret_cast<const char **>(addr::kClassNameMultiSettings))) {
			LogD("rejoin", "the received settings are not from an online game (vtable %08x)", *reinterpret_cast<uint32_t *>(s));
			return false;
		}
		memcpy(s + 0xdb8, wire.multi, sizeof(wire.multi));
		*reinterpret_cast<int *>(s + 0xd74) = slot;
		*reinterpret_cast<uint32_t *>(s + 0xde8) = *reinterpret_cast<uint32_t *>(s + 0xdc8 + slot * 4);
		LogD("rejoin", "IP of each slot %08x %08x %08x %08x %08x %08x %08x %08x; mine %08x",
			wire.multi[4], wire.multi[5], wire.multi[6], wire.multi[7], wire.multi[8], wire.multi[9], wire.multi[10], wire.multi[11],
			*reinterpret_cast<uint32_t *>(s + 0xde8));
		*reinterpret_cast<void **>(addr::kGameSettings) = settings;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}
}

namespace rejoin_impl {
bool AskNext(const std::string &why)
{
	while (!g_session.candidates.empty()) {
		const auto next = g_session.candidates.front();
		g_session.candidates.erase(g_session.candidates.begin());
		if (!next.first || next.first == g_session.peer) continue;
		LogD("rejoin", "%s %s; asking %s", g_session.peerName.c_str(), why.c_str(), next.second.c_str());
		g_session.peer = next.first;
		g_session.peerName = next.second;
		g_session.deadline = GetTickCount() + (g_session.candidates.empty() ? 30000 : 15000);
		g_session.lastRequest = GetTickCount();
		SetStatus(Tr("Asking ") + g_session.peerName + "...");
		SteamRejoinSend(g_session.peer, kRjReq, "");
		return true;
	}
	return false;
}

void BackTick()
{
	if (g_session.role != kBack) return;
	if (g_session.phase == kBWaitAccept && GetTickCount() - g_session.lastRequest > 4000) {
		g_session.lastRequest = GetTickCount();
		SteamRejoinSend(g_session.peer, kRjReq, "");
	}
	if (g_session.phase != kBFailed && g_session.deadline && static_cast<int>(GetTickCount() - g_session.deadline) > 0) {
		if (g_session.phase == kBWaitAccept && AskNext("not responding")) return;
		return BackFail("the host is not responding");
	}
	if (g_session.phase == kBWaitData) {
		if (const int code = SteamRejoinJoinFailed()) {
			if (++g_session.joinTries >= 10) return BackFail(Tr("Steam won't let you into the room (code ") + std::to_string(code) + ")");
			g_session.joinRetryAt = GetTickCount() + 2000;
		}
		if (g_session.joinRetryAt && static_cast<int>(GetTickCount() - g_session.joinRetryAt) >= 0) {
			g_session.joinRetryAt = 0;
			LogI("rejoin", "trying again to enter the room (attempt %d)", g_session.joinTries + 1);
			SetStatus(Tr("Joining the room of ") + g_session.peerName + "... (attempt " + std::to_string(g_session.joinTries + 1) + ")");
			SteamRejoinJoin(g_session.lobby);
		}
	}
}
}
