// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include "MinHook.h"
#include "hooks/gamestate.h"
#include "core/log.h"
#include "game/loadneeded.h"
#include "net/steamnet.h"
#include "net/vnet.h"
#include "i18n/tr.h"
#include "addr/engine.h"
#include "addr/net.h"
#include "addr/world.h"

#include "net/rejoin_internal.h"
#include "net/netdrop.h"
#include "core/uiport.h"

using namespace rejoin_impl;

namespace {
void NoteRefusal(uint64_t host, const std::string &why);
}

namespace {
bool g_hooksReady = false;
}

void InstallRejoin(bool knownExe)
{
	if (!knownExe) return;
	// The game of a player coming back is made from the host's copy of the match: its seats are what they are, and every pack it needs is read.
	LoadNeededAddVeto([] { return RejoinBusy() || RejoinClientActive() || RejoinReloading() ? "a game being rejoined" : nullptr; });
	bool ok = HookAt(addr::kAdvanceTick, reinterpret_cast<void *>(&HookAdvanceTick), reinterpret_cast<void **>(&g_orig.advance));
	ok = HookAt(addr::kStartThread, reinterpret_cast<void *>(&HookStartThread), reinterpret_cast<void **>(&g_orig.startThread)) && ok;
	ok = HookAt(addr::kRescheduleThread, reinterpret_cast<void *>(&HookRescheduleThread), reinterpret_cast<void **>(&g_orig.reschedule)) && ok;
	ok = HookAt(addr::kStopThread, reinterpret_cast<void *>(&HookStopThread), reinterpret_cast<void **>(&g_orig.stopThread)) && ok;
	ok = HookAt(addr::kDeleteThread, reinterpret_cast<void *>(&HookDeleteThread), reinterpret_cast<void **>(&g_orig.deleteThread)) && ok;
	ok = HookAt(addr::kSetThreadTime, reinterpret_cast<void *>(&HookSetThreadTime), reinterpret_cast<void **>(&g_orig.setThreadTime)) && ok;
	ok = HookAt(addr::kRandomRange, reinterpret_cast<void *>(&HookRandomRange), reinterpret_cast<void **>(&g_orig.randomRange)) && ok;
	ok = HookAt(addr::kAiUpdate, reinterpret_cast<void *>(&HookAiUpdate), reinterpret_cast<void **>(&g_orig.aiUpdate)) && ok;
	ok = HookAt(addr::kNetReportDesync, reinterpret_cast<void *>(&HookDesync), reinterpret_cast<void **>(&g_orig.desync)) && ok;
	ok = HookAt(addr::kSetPosition, reinterpret_cast<void *>(&HookSetPosition), reinterpret_cast<void **>(&g_orig.setPosition)) && ok;
	ok = HookAt(addr::kRemoveFromMap, reinterpret_cast<void *>(&HookRemoveFromMap), reinterpret_cast<void **>(&g_orig.removeFromMap)) && ok;
	ok = HookAt(addr::kTraceTileLine, reinterpret_cast<void *>(&HookTraceTileLine), reinterpret_cast<void **>(&g_orig.traceTileLine)) && ok;
	ok = HookAt(addr::kSmoothPath, reinterpret_cast<void *>(&HookSmoothPath), reinterpret_cast<void **>(&g_orig.smoothPath)) && ok;
	ok = HookAt(addr::kTileLineVisit, reinterpret_cast<void *>(&HookTileLineVisit), reinterpret_cast<void **>(&g_orig.tileLineVisit)) && ok;
	void **slot = reinterpret_cast<void **>(addr::kCmdMessageExecSlot);
	DWORD old = 0;
	if (VirtualProtect(slot, sizeof(void *), PAGE_EXECUTE_READWRITE, &old)) {
		g_orig.msgExec = reinterpret_cast<Exec_t>(*slot);
		*slot = reinterpret_cast<void *>(&HookMsgExecute);
		VirtualProtect(slot, sizeof(void *), old, &old);
	}
	else {
		ok = false;
	}
	g_hooksReady = ok;
	LogAt(ok ? kLogInfo : kLogError, "rejoin", "hooks: %s", ok ? "ready" : "NOT available");
	const bool snapshots = InstallDesyncSnapshots();
	if (!snapshots) LogE("match", "desync: could not hook the game's sync hash; a desync will not say which counter split");
	TurnInstall(ok && snapshots);
}

bool RejoinHooksReady()
{
	return g_hooksReady;
}

void RejoinOnSteamMessage(uint64_t peer, uint8_t type, const std::string &data)
{
	if (type == kRjReport) {
		if (VnetHasPeer(peer)) TurnReceive(peer, data);
		return;
	}
	// Here on the Steam thread: the computer that sent it, and maybe this one, has the game thread held by the game's desync box.
	if (type == kRjDesync) return DesyncOnPeerMessage(peer, data);
	if (type == kRjTrace) return DesyncOnPeerTrace(peer, data);
	std::string extra;
	if (type == kRjReq) extra = std::to_string(SteamLobbyNumberOf(peer));
	std::lock_guard<std::mutex> lock(g_mx);
	g_queue.push_back({peer, type, type == kRjReq ? extra : data});
}

void RejoinGameThreadTickInner();

bool RejoinExitToMenu(void *expectedGame)
{
	if (!expectedGame || Game() != expectedGame || !GameIsMultiplayer()) return false;
	reinterpret_cast<void(__fastcall *)(void *, void *)>(Vt(expectedGame)[kSlotExitToMenu])(expectedGame, nullptr);
	return true;
}

void RejoinGameThreadTick()
{
	TurnGameThreadTick();
	RejoinGameThreadTickInner();
}

void RejoinGameThreadTickInner()
{
	std::deque<Msg> msgs;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		msgs.swap(g_queue);
	}
	for (Msg &m : msgs) {
		switch (m.type) {
		case kRjReload:
		case kRjReloadFile:
		case kRjReloadEnd:
		case kRjReloadAck:
		case kRjReloadGo:
			ReloadOnMessage(m);
			break;
		case kRjReq:
			HostOnRequest(m.peer, atoi(m.data.c_str()));
			break;
		case kRjAccept:
			if (g_session.role == kBack && g_session.phase == kBWaitAccept && m.peer == g_session.peer) {
				g_session.lobby = _strtoui64(m.data.c_str(), nullptr, 10);
				g_session.phase = kBWaitData;
				g_session.deadline = GetTickCount() + 120000;
				SetStatus(Tr("Joining the room of ") + g_session.peerName + "...");
				g_session.joinTries = 0;
				g_session.joinRetryAt = 0;
				SteamRejoinJoin(g_session.lobby);
			}
			break;
		case kRjWait:
			if (g_session.role == kBack && g_session.phase == kBWaitAccept && m.peer == g_session.peer) {
				g_session.deadline = GetTickCount() + 60000;
				SetStatus(g_session.peerName + Tr(" still has you as connected. Their game will mark you as disconnected in a few seconds; once that "
					"happens, you will join."));
			}
			break;
		case kRjDeny:
		case kRjCancel:
			if (m.type == kRjCancel && ReloadOnCancel(m)) break;
			if (m.type == kRjDeny && g_session.role == kBack && g_session.phase == kBWaitAccept && m.peer == g_session.peer &&
				m.data.compare(0, strlen(kOwnerRedirect), kOwnerRedirect) == 0) {
				const std::string rest = m.data.substr(strlen(kOwnerRedirect));
				const size_t bar = rest.find('|');
				const uint64_t owner = _strtoui64(rest.substr(0, bar).c_str(), nullptr, 10);
				if (owner) {
					g_session.peer = owner;
					g_session.peerName = bar == std::string::npos ? "the host" : rest.substr(bar + 1);
					g_session.deadline = GetTickCount() + 30000;
					g_session.lastRequest = GetTickCount();
					SetStatus(Tr("Asking ") + g_session.peerName + "...");
					SteamRejoinSend(g_session.peer, kRjReq, "");
					LogI("rejoin", "the room is now held by %s; asking them", g_session.peerName.c_str());
					break;
				}
			}
			if (g_session.role == kBack && m.peer == g_session.peer && SaysBusy(m.data) &&
				(g_session.phase == kBWaitAccept || (m.type == kRjCancel && g_session.phase == kBWaitData))) {
				BackWait();
				break;
			}
			if (m.type == kRjDeny && g_session.role == kBack && g_session.phase == kBWaitAccept && m.peer == g_session.peer &&
				m.data.compare(0, strlen(kDenyOut), kDenyOut) == 0) {
				if (AskNext("is not in the game")) break;
				BackFail("nobody from that game is still in it");
				g_session.over = true;
				break;
			}
			if (g_session.role == kBack && m.peer == g_session.peer) {
				if (g_session.phase != kBFailed) {
					g_session.phase = kBWaitAccept;
					std::string why = m.data;
					if (why.compare(0, strlen(kDenyBusy), kDenyBusy) == 0) why.erase(0, strlen(kDenyBusy));
					if (why.compare(0, strlen(kDenyOut), kDenyOut) == 0) why.erase(0, strlen(kDenyOut));
					// "Left, and the AI has your army" or "away too long": no asking again for that game.
					if (m.type == kRjDeny) NoteRefusal(m.peer, why);
					BackFail(why);
					g_session.over = m.type == kRjDeny && why.find("AI") != std::string::npos;
				}
			}
			else if (g_session.role == kHost && m.peer == g_session.peer) {
				HostCancel(Tr("the player canceled (") + m.data + ")");
			}
			else if ((g_session.role == kOther || g_session.role == kNoRole) && !FromRoomHost(m.peer)) {
				LogI("rejoin", "%llu cancels their own return, not the one of the room's host; ignored", static_cast<unsigned long long>(m.peer));
			}
			else if (g_session.role == kOther) {
				Unfreeze();
				ResetRole();
			}
			else if (g_session.role == kNoRole && m.type == kRjCancel && !TurnRepairing()) {
				g_session.ignoreFreezeUntil = GetTickCount() + 120000;
			}
			break;
		}
	}
	HostTick();
	BackTick();
	ReloadTick();
	UnattendedTick();
	if (g_session.role == kOther && g_session.deadline && static_cast<int>(GetTickCount() - g_session.deadline) > 0) {
		LogI("rejoin", "the host said nothing; continuing");
		Unfreeze();
		ResetRole();
	}
}

bool RejoinWantsWake()
{
	return (g_session.role == kBack || g_reload.phase != kRNone) && !Game();
}

void RejoinMenuTick()
{
	if ((g_session.role == kBack || g_reload.phase != kRNone) && !Game()) RejoinGameThreadTick();
}

void RejoinRequest(uint64_t hostId, const std::string &hostName, const std::vector<std::pair<uint64_t, std::string>> &others)
{
	if (!hostId) return;
	ResetRole();
	g_session.candidates.clear();
	for (const auto &o : others) {
		if (o.first && o.first != hostId) g_session.candidates.push_back(o);
	}
	g_session.role = kBack;
	g_session.phase = kBWaitAccept;
	g_session.peer = hostId;
	g_session.peerName = hostName;
	g_session.deadline = GetTickCount() + (g_session.candidates.empty() ? 30000 : 15000);
	SetStatus(Tr("Asking ") + hostName + "...");
	SteamRejoinSend(hostId, kRjReq, "");
	g_session.lastRequest = GetTickCount();
	LogI("rejoin", "requested from %s", hostName.c_str());
}

void RejoinCancel()
{
	if (g_session.role == kBack && g_session.phase != kBFailed) {
		if (g_session.peer) SteamRejoinSend(g_session.peer, kRjCancel, "canceled it");
	}
	if (g_session.role == kBack && g_session.phase != kBFailed) {
		ReloadDrop();
		ResetRole();
		SetStatus("");
	}
}

bool RejoinClientActive()
{
	return g_session.role == kBack && g_session.phase != kBFailed;
}

std::string RejoinClientStatus()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return g_session.status;
}

bool RejoinClientFailed()
{
	return g_session.role == kBack && g_session.phase == kBFailed;
}

bool RejoinClientOver()
{
	return RejoinClientFailed() && g_session.over;
}

void RejoinClientDismiss()
{
	if (g_session.role == kBack && g_session.phase == kBFailed) {
		ResetRole();
		SetStatus("");
	}
}

namespace {
std::mutex g_refusedMx;
// Per host, when it last turned this player away for good.
std::map<uint64_t, long long> g_refused;

void NoteRefusal(uint64_t host, const std::string &why)
{
	if (!host || why.find("AI") == std::string::npos) return;
	std::lock_guard<std::mutex> lock(g_refusedMx);
	g_refused[host] = static_cast<long long>(time(nullptr));
}
}

bool RejoinRefusedSince(uint64_t host, long long started)
{
	std::lock_guard<std::mutex> lock(g_refusedMx);
	const auto it = g_refused.find(host);
	return it != g_refused.end() && it->second >= started;
}

bool RejoinBusy()
{
	return (g_session.role == kBack && g_session.phase != kBFailed) || g_reload.phase != kRNone;
}

bool RejoinReloading()
{
	return g_reload.phase != kRNone;
}

bool RejoinHosting()
{
	return g_session.role == kHost;
}
