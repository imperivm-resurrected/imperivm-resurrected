// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#pragma warning(push)
#pragma warning(disable : 4996 4828)
#pragma warning(pop)
#include "core/buildid.h"
#include "core/log.h"
#include "core/version.h"
#include "hooks/dmshim.h"
#include "game/chatlog.h"
#include "game/gameroom.h"
#include "net/vnet.h"
#include "net/leaguepresence.h"
#include "net/patrons.h"
#include "i18n/tr.h"
#include "addr/state.h"

#include "net/nettune.h"
#include "net/steamnet_internal.h"
#include "core/uiport.h"

using namespace steamnet_impl;

namespace steamnet_impl {
bool InLobby(uint64 lobby, uint64 who)
{
	if (!lobby || !who) return false;
	const int n = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, lobby);
	for (int i = 0; i < n; i++) {
		if (S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, lobby, i) == who) return true;
	}
	return false;
}

namespace {
// What the league says friends should see, as last read on this thread: a ranked search or game; empty for anything else.
std::string g_rankedPresence;

// The host waits this long for a new member to announce its build: it arrives a moment after the member enters, and a build from
// before the check never sends one.
const DWORD kBuildGraceMs = 15000;
uint64 g_buildRoom = 0;
ArrivalClock g_buildSeen;

std::string MemberBuild(uint64 member)
{
	const char *b = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberData(g_steam.mm, g_lobby, member, "irbuild");
	return b ? b : "";
}

std::string MemberRulesLevel(uint64 member)
{
	const char *l = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberData(g_steam.mm, g_lobby, member, "irlvl");
	return l ? l : "";
}

// The host turns away a member of another build, or of none: it loses its number, so the game's network does not take it, and it is
// put on the room's list of other builds ("nobuild"), which makes a build of the check leave with the reason. It is not kicked: once
// it has the room's build it comes in again. One from before the check stays in the room without a number, and the start waits for
// the host to kick it.
void RefuseBuild(uint64 member, const std::string &theirs)
{
	const std::string key = "k:" + std::to_string(member);
	if (!Data(g_lobby, key.c_str()).empty()) S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, key.c_str(), "");
	const std::string list = Data(g_lobby, "nobuild");
	if (IdListHas(list, member)) return;
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "nobuild", IdListWith(list, member).c_str());
	DropTransfers(member);
	LogW("steam", "%s runs %s and this room %s: turned away", Name(member).c_str(),
		theirs.empty() ? "no announced build (a modified one or from before the check)" : ("the build " + BuildShortId(theirs)).c_str(),
		BuildShortId(BuildSha256()).c_str());
}

// Whether the host gives a member a number now: its build is this one, or it is still within the wait and already had one.
bool AdmitBuild(uint64 member, bool numbered)
{
	const std::string theirs = MemberBuild(member);
	switch (JudgeMemberBuild(BuildSha256(), theirs, NetRulesLevel(), MemberRulesLevel(member), g_buildSeen.Waited(member, GetTickCount()), kBuildGraceMs)) {
	case BuildVerdict::kAdmit: {
		const std::string list = Data(g_lobby, "nobuild");
		if (IdListHas(list, member)) S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "nobuild", IdListWithout(list, member).c_str());
		return true;
	}
	case BuildVerdict::kWait: return numbered;
	default:
		RefuseBuild(member, theirs);
		return false;
	}
}
}

void AnnounceOwnBuild()
{
	if (!g_lobby) return;
	S.SteamAPI_ISteamMatchmaking_SetLobbyMemberData(g_steam.mm, g_lobby, "irbuild", BuildSha256().c_str());
	S.SteamAPI_ISteamMatchmaking_SetLobbyMemberData(g_steam.mm, g_lobby, "irlvl", NetRulesLevel().c_str());
}

void ForgetArrival(uint64 member)
{
	g_buildSeen.Forget(member);
}

void SetPresence()
{
	if (g_lobby) {
		const std::string connect = "+connect_lobby " + std::to_string(g_lobby);
		S.SteamAPI_ISteamFriends_SetRichPresence(g_steam.friends, "connect", connect.c_str());
		const std::string status = g_rankedPresence.empty() ? TrFmt("In room %s", {Data(g_lobby, "name")}) : g_rankedPresence;
		S.SteamAPI_ISteamFriends_SetRichPresence(g_steam.friends, "status", status.c_str());
	}
	else {
		S.SteamAPI_ISteamFriends_ClearRichPresence(g_steam.friends);
		if (!g_rankedPresence.empty()) S.SteamAPI_ISteamFriends_SetRichPresence(g_steam.friends, "status", g_rankedPresence.c_str());
	}
}

void RefreshRankedPresence()
{
	const std::string text = LeagueRankedPresence();
	if (text == g_rankedPresence) return;
	g_rankedPresence = text;
	SetPresence();
}

void AssignNumbers()
{
	if (!OwnLobby()) return;
	const int n = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, g_lobby);
	std::vector<uint64> members;
	const uint64 owner = S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_lobby);
	members.push_back(owner);
	// Who left is forgotten, so that coming back starts a new wait for its build; another room starts with nobody.
	{
		std::vector<unsigned long long> present;
		for (int i = 0; i < n; i++) present.push_back(S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, g_lobby, i));
		if (g_buildRoom != g_lobby) {
			g_buildRoom = g_lobby;
			g_buildSeen.Clear();
		}
		g_buildSeen.KeepOnly(present);
	}
	for (int i = 0; i < n; i++) {
		const uint64 m = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, g_lobby, i);
		if (m == owner || IsBanned(g_lobby, m)) continue;
		const bool numbered = !Data(g_lobby, ("k:" + std::to_string(m)).c_str()).empty();
		if (AdmitBuild(m, numbered)) members.push_back(m);
	}
	int maxK = atoi(Data(g_lobby, "kmax").c_str());
	std::map<int, uint64> holder;
	std::vector<uint64> need;
	for (uint64 m : members) {
		const int k = atoi(Data(g_lobby, ("k:" + std::to_string(m)).c_str()).c_str());
		if (k > maxK) maxK = k;
		if (!k) need.push_back(m);
		else if (holder.count(k)) {
			LogI("steam", "%s and %s had the same virtual IP 127.77.0.%d; %s gets another", Name(holder[k]).c_str(), Name(m).c_str(), k, Name(m).c_str());
			need.push_back(m);
		}
		else holder[k] = m;
	}
	for (uint64 m : need) {
		const int k = ++maxK;
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, ("k:" + std::to_string(m)).c_str(), std::to_string(k).c_str());
		LogI("steam", "%s gets virtual IP 127.77.0.%d", Name(m).c_str(), k);
	}
	if (!need.empty()) S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "kmax", std::to_string(maxK).c_str());
}

void RefreshOwnKey()
{
	if (!OwnLobby()) return;
	const std::string own = OwnKey();
	if (!own.empty() && Data(g_lobby, "key") != own) S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "key", own.c_str());
}

void TakeOverHostData()
{
	if (!OwnLobby()) return;
	const std::string prev = Data(g_lobby, "hostid");
	if (_strtoui64(prev.c_str(), nullptr, 10) == g_steam.me) return;
	const OnlineHostTransfer transfer = ReadHostTransfer();
	const bool handedOver = transfer.to == g_steam.me && transfer.from && transfer.from == _strtoui64(prev.c_str(), nullptr, 10);
	if (!prev.empty() && !handedOver && *reinterpret_cast<void **>(addr::kGame) == nullptr) {
		const std::string host = Data(g_lobby, "host");
		LogI("steam", "the host (%s) left before the game started; out of the room", host.c_str());
		Notice((host.empty() ? std::string("The host") : host) + Tr(" has closed the room."));
		Leave();
		return;
	}
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "hostid", std::to_string(g_steam.me).c_str());
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "host", g_myName.c_str());
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "irbuild", BuildSha256().c_str());
	LogI("steam", "the room is in my charge (%s)", handedOver ? "host transfer" : "previous host left");
}

void PublishPlayerList()
{
	if (!OwnLobby()) return;
	const int n = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, g_lobby);
	std::string list = Name(g_steam.me), ids = std::to_string(g_steam.me);
	for (int i = 0; i < n; i++) {
		const uint64 m = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, g_lobby, i);
		if (m == g_steam.me) continue;
		list += "\n" + Name(m);
		ids += "," + std::to_string(m);
	}
	static std::string last;
	static uint64 lastLobby = 0;
	if (list + ids == last && lastLobby == g_lobby) return;
	last = list + ids;
	lastLobby = g_lobby;
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "plist", list.c_str());
	// So the room list can show who is a patron; the names alone cannot say it.
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "pids", ids.c_str());
}

std::map<uint64, DWORD> g_sentDoneAt;
std::map<uint64, std::pair<std::string, DWORD>> g_restarting;
}

namespace steamnet_impl {
namespace {
std::map<uint64, std::string> g_prevMembers;
uint64 g_prevMembersLobby = 0;

void TrackRestarting(OnlineRoom &room)
{
	const DWORD now = GetTickCount();
	if (!room.id || !room.owner || room.id != g_prevMembersLobby) {
		g_restarting.clear();
		g_prevMembers.clear();
		g_prevMembersLobby = room.owner ? room.id : 0;
	}
	std::map<uint64, std::string> current;
	for (const OnlineMember &m : room.members) current[m.id] = m.name;
	for (const auto &prev : g_prevMembers) {
		if (current.count(prev.first)) continue;
		const auto done = g_sentDoneAt.find(prev.first);
		if (done != g_sentDoneAt.end() && now - done->second < 180000) {
			g_restarting[prev.first] = {prev.second, now};
			LogI("steam", "%s left the room after receiving the mods (restarting the game)", prev.second.c_str());
		}
	}
	for (auto it = g_restarting.begin(); it != g_restarting.end();) {
		const bool kicked = Data(room.id, "kick").find(";" + std::to_string(it->first) + ";") != std::string::npos;
		if (current.count(it->first) || kicked || now - it->second.second > 120000) {
			it = g_restarting.erase(it);
			continue;
		}
		OnlineMember m;
		m.id = it->first;
		m.name = it->second.first;
		room.restarting.push_back(m);
		++it;
	}
	if (room.owner) g_prevMembers = current;
}
}
}

namespace steamnet_impl {
void UpdateRoom()
{
	OnlineRoom room;
	std::vector<std::pair<uint64_t, int>> peers;
	int myK = 0;
	if (g_lobby && !g_signal.kickedHandled && Data(g_lobby, "kick").find(";" + std::to_string(g_steam.me) + ";") != std::string::npos) {
		g_signal.kickedHandled = true;
		Notice("You have been kicked from the room.");
		g_signal.kicked = true;
		if (DownloadActive()) FailDownload("you were kicked from the room");
		Leave();
		g_signal.kickedHandled = false;
		return;
	}
	// A game that comes back with the room's build waits for the host to take it off the list.
	if (g_lobby && !BuildSha256().empty()) {
		const char *announced = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberData(g_steam.mm, g_lobby, g_steam.me, "irbuild");
		const char *level = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberData(g_steam.mm, g_lobby, g_steam.me, "irlvl");
		if (!announced || BuildSha256() != announced || !level || NetRulesLevel() != level) AnnounceOwnBuild();
	}
	if (g_lobby && !g_signal.kickedHandled && IdListHas(Data(g_lobby, "nobuild"), g_steam.me) && CompareBuilds(BuildSha256(), Data(g_lobby, "irbuild")) != BuildMatch::kSame) {
		g_signal.kickedHandled = true;
		LogW("steam", "the host turned this game away: its build %s is not the room's %s", BuildShortId(BuildSha256()).c_str(), BuildShortId(Data(g_lobby, "irbuild")).c_str());
		Notice(TrFmt("That room uses another build of Imperivm Resurrected %s. Both must install the same build.", {ModVersionText()}));
		g_signal.joinRefused = true;
		if (DownloadActive()) FailDownload("the room uses another build");
		Leave();
		g_signal.kickedHandled = false;
		return;
	}
	if (g_lobby) {
		room.id = g_lobby;
		room.info = ReadLobby(g_lobby);
		room.transfer = ReadHostTransfer();
		static std::string lastTransfer;
		if (!room.transfer.key.empty() && room.transfer.key != lastTransfer) {
			lastTransfer = room.transfer.key;
			ResetRoomScenario();
		}
		const uint64 owner = S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_lobby);
		room.owner = owner == g_steam.me;
		room.contentSync = g_lobby == g_pendingJoin.syncLobby;
		ReadReadyUltimatum(room, owner);
		const int n = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, g_lobby);
		for (int i = 0; i < n; i++) {
			OnlineMember m;
			m.id = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, g_lobby, i);
			if (m.id != g_steam.me && m.id != owner && IsBanned(g_lobby, m.id)) {
				room.bannedPresent++;
				continue;
			}
			m.name = Name(m.id);
			m.number = atoi(Data(g_lobby, ("k:" + std::to_string(m.id)).c_str()).c_str());
			m.owner = m.id == owner;
			m.me = m.id == g_steam.me;
			m.route = m.me ? "you" : RouteInfo(m.id);
			if (!m.me) {
				LogRouteChange(m.id, m.name, m.route);
				LogSilence(m.id, m.name, room.info.playing);
			}
			if (m.me) myK = m.number;
			else if (m.number) peers.push_back({m.id, m.number});
			room.members.push_back(m);
		}
	}
	{
		std::vector<NetPeerStat> stats;
		for (const OnlineMember &m : room.members) {
			if (m.me) continue;
			NetPeerStat n = NetStatOf(m.id);
			n.name = m.name;
			n.number = m.number;
			stats.push_back(n);
		}
		std::lock_guard<std::mutex> lock(g_peerStats.mx);
		g_peerStats.stats = std::move(stats);
	}
	static uint64 heldLobby = 0;
	static bool heldPlaying = false;
	static int heldMyK = 0;
	static std::map<uint64_t, int> heldNumbers;
	static std::map<uint64_t, DWORD> heldGoneAt;
	const DWORD kHoldGoneMs = 120000;
	if (heldLobby != g_lobby) {
		heldLobby = g_lobby;
		heldPlaying = false;
		heldMyK = 0;
		heldNumbers.clear();
		heldGoneAt.clear();
	}
	if (room.info.playing) heldPlaying = true;
	if (heldPlaying) {
		if (myK) heldMyK = myK;
		else if (heldMyK) myK = heldMyK;
		for (const auto &p : peers) {
			heldNumbers[p.first] = p.second;
			heldGoneAt.erase(p.first);
		}
	}
	TrackRestarting(room);
	{
		static std::map<uint64, std::string> before;
		std::map<uint64, std::string> now;
		for (const OnlineMember &m : room.members) {
			if (!m.me) now[m.id] = m.name;
		}
		for (const auto &gone : before) {
			if (now.count(gone.first)) continue;
			if (heldPlaying && heldNumbers.count(gone.first)) {
				LogI("steam", "%s no longer appears in the room mid-game; their connection is kept in case they return", Name(gone.first).c_str());
				continue;
			}
			SteamNetworkingIdentity who = Identity(gone.first);
			S.SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser(g_steam.msgs, who);
			LogI("steam", "connection with %s closed (left the room)", Name(gone.first).c_str());
			bool restarting = false;
			for (const OnlineMember &r : room.restarting) {
				if (r.id == gone.first) restarting = true;
			}
			if (room.owner && !restarting) {
				GameRoomPlayerLeft(gone.second);
				UiWakeGameThread();
			}
		}
		before = now;
	}
	static uint64 knownLobby = 0;
	static std::set<uint64> known;
	if (knownLobby != room.id) {
		knownLobby = room.id;
		known.clear();
	}
	// Whoever leaves is forgotten: one let back in mid-game is seen arriving again, and the room closes behind them.
	for (auto it = known.begin(); it != known.end();) {
		bool present = false;
		for (const OnlineMember &m : room.members) present = present || m.id == *it;
		if (present) ++it;
		else it = known.erase(it);
	}
	if (room.owner && room.info.playing) {
		for (const OnlineMember &m : room.members) {
			if (m.me || known.count(m.id)) continue;
			known.insert(m.id);
			if (g_rejoinAllowed.count(m.id)) {
				LogI("rejoin", "%s is back in the room", m.name.c_str());
				S.SteamAPI_ISteamMatchmaking_SetLobbyJoinable(g_steam.mm, g_lobby, false);
			}
			else if (Data(g_lobby, ("k:" + std::to_string(m.id)).c_str()).empty()) {
				LogW("rejoin", "%s entered the in-game room without permission; out", m.name.c_str());
				std::string list = Data(g_lobby, "kick");
				if (list.empty()) list = ";";
				list += std::to_string(m.id) + ";";
				S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "kick", list.c_str());
			}
		}
	}
	if (heldPlaying) {
		const DWORD tick = GetTickCount();
		for (auto it = heldNumbers.begin(); it != heldNumbers.end();) {
			bool present = false;
			for (const auto &p : peers) present = present || p.first == it->first;
			if (present) {
				++it;
				continue;
			}
			const int quiet = VnetSilenceMs(it->first);
			const bool alive = quiet >= 0 && quiet < 10000;
			if (alive) heldGoneAt.erase(it->first);
			const DWORD since = alive ? tick : heldGoneAt.emplace(it->first, tick).first->second;
			if (!alive && tick - since > kHoldGoneMs) {
				S.SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser(g_steam.msgs, Identity(it->first));
				LogW("steam", "connection with %s closed (did not return to the room in %u s)", Name(it->first).c_str(), kHoldGoneMs / 1000);
				heldGoneAt.erase(it->first);
				it = heldNumbers.erase(it);
				continue;
			}
			peers.push_back({it->first, it->second});
			++it;
		}
	}
	VnetSetPeers(myK, peers);
	{
		std::vector<uint64_t> ids;
		for (const OnlineMember &m : room.members) ids.push_back(m.id);
		PatronsWatch(ids);
	}
	std::unique_lock<std::mutex> lock(g_lock);
	const bool same = g_room.id == room.id;
	room.chat = same ? g_room.chat : std::vector<OnlineChatLine>();
	room.chatSerial = same ? g_room.chatSerial : 0;
	if (same) {
		auto has = [](const std::vector<OnlineMember> &list, uint64_t id) {
			for (const OnlineMember &m : list) {
				if (m.id == id) return true;
			}
			return false;
		};
		SYSTEMTIME now;
		GetLocalTime(&now);
		auto notice = [&](const std::string &text) {
			OnlineChatLine l;
			l.system = true;
			l.text = text;
			l.minute = now.wHour * 60 + now.wMinute;
			room.chat.push_back(l);
			room.chatSerial++;
		};
		for (const OnlineMember &m : room.members) {
			if (!m.me && !has(g_room.members, m.id)) {
				// A patron gets one line, with their laurel, instead of the usual one.
				const PatronTier tier = PatronOf(m.id).tier;
				notice(tier != PatronTier::None ? PatronJoinedNotice(m.name, tier) : m.name + Tr(" has joined the room"));
				room.chat.back().id = m.id;
				room.chat.back().who = m.name;
				if (tier != PatronTier::None) {
					room.chat.back().patron = true;
					UiSoundPlay(3);
				}
				else {
					UiSoundPlay(2);
					PatronsAnnounceLater(room.id, m.id, m.name);
				}
			}
		}
		for (const OnlineMember &m : g_room.members) {
			if (!m.me && !has(room.members, m.id) && !has(room.restarting, m.id)) notice(m.name + Tr(" has left the room"));
		}
		while (room.chat.size() > 300) room.chat.erase(room.chat.begin());
	}
	const bool renamed = same && !room.owner && !g_room.info.name.empty() && !room.info.name.empty() && g_room.info.name != room.info.name;
	g_room = room;
	lock.unlock();
	if (renamed) {
		LogI("steam", "the host renamed the room to \"%s\"", room.info.name.c_str());
		SetPresence();
	}
}

void AddChatLine(uint64_t id, const std::string &who, const std::string &text, int scope, const std::string &to)
{
	OnlineChatLine l;
	l.scope = scope;
	l.to = to;
	l.id = id;
	l.who = who;
	l.text = text;
	SYSTEMTIME now;
	GetLocalTime(&now);
	l.minute = now.wHour * 60 + now.wMinute;
	l.at = GetTickCount();
	std::lock_guard<std::mutex> lock(g_lock);
	g_share.typing.erase(id);
	g_room.chat.push_back(l);
	g_room.chatSerial++;
	if (g_room.chat.size() > 300) g_room.chat.erase(g_room.chat.begin());
}


void RequestLobbySearch()
{
	S.SteamAPI_ISteamMatchmaking_AddRequestLobbyListStringFilter(g_steam.mm, "imperivm", "1", k_ELobbyComparisonEqual);
	S.SteamAPI_ISteamMatchmaking_AddRequestLobbyListDistanceFilter(g_steam.mm, k_ELobbyDistanceFilterWorldwide);
	S.SteamAPI_ISteamMatchmaking_AddRequestLobbyListResultCountFilter(g_steam.mm, 100);
	S.SteamAPI_ISteamMatchmaking_RequestLobbyList(g_steam.mm);
}

void Leave()
{
	AbortDownload();
	if (g_spectate.lobby || g_spectate.wanted) CloseSpectators();
	g_startedAt = 0;
	g_startedAtMs = 0;
	if (!g_lobby) {
		g_leave.at = 0;
		g_leave.active = false;
		return;
	}
	const uint64 left = g_lobby;
	S.SteamAPI_ISteamMatchmaking_LeaveLobby(g_steam.mm, g_lobby);
	LogI("steam", "out of room %llu", g_lobby);
	g_lobby = 0;
	SetPresence();
	UpdateRoom();
	bool search = false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_room = OnlineRoom();
		for (auto it = g_search.lobbies.begin(); it != g_search.lobbies.end();) {
			if (it->id == left || _strtoui64(Data(it->id, "main").c_str(), nullptr, 10) == left) it = g_search.lobbies.erase(it);
			else ++it;
		}
		if (!g_leave.skipRefresh && !g_search.loading) {
			g_search.loading = true;
			g_search.loadingSince = GetTickCount();
			search = true;
		}
	}
	g_leave.at = 0;
	g_leave.active = false;
	if (search) RequestLobbySearch();
}

void ResolvePendingJoin()
{
	const uint64 id = g_pendingJoin.id;
	g_pendingJoin.id = 0;
	if (!id) return;
	if (IsBanned(id, g_steam.me)) {
		LogW("steam", "not entering room %llu: the host kicked you out of it", id);
		Notice("You have been kicked from the room.");
		g_signal.joinRefused = true;
		return;
	}
	Join(id);
}

void Join(uint64 lobby)
{
	if (g_lobby == lobby && !g_leave.active) return;
	g_leave.skipRefresh = true;
	Leave();
	g_leave.skipRefresh = false;
	LogI("steam", "entering room %llu", lobby);
	g_pendingJoin.joiningLobby = lobby;
	S.SteamAPI_ISteamMatchmaking_JoinLobby(g_steam.mm, lobby);
}

}

namespace steamnet_impl {
namespace {
std::map<std::string, std::string> g_mainSent;

void SpecSet(const char *k, const std::string &v)
{
	std::string &old = g_spectate.sent[k];
	if (old == v) return;
	if (S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_spectate.lobby, k, v.c_str())) old = v;
}

void MainSet(const char *k, const std::string &v)
{
	auto it = g_mainSent.find(k);
	if (it != g_mainSent.end() && it->second == v) return;
	g_mainSent[k] = v;
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, k, v.c_str());
}
}
}

namespace steamnet_impl {
void OpenSpectators(int delay, int visibility)
{
	{
		std::lock_guard<std::mutex> lock(g_spectate.mx);
		g_spectate.wanted = true;
		g_spectate.delay = (std::max)(0, (std::min)(600, delay));
	}
	g_spectate.visibility = visibility;
	if (!OwnLobby()) return;
	if (g_spectate.lobby || g_spectate.creating) return;
	g_spectate.creating = true;
	g_spectate.creatingSince = GetTickCount();
	const ELobbyType type = visibility == 1 ? k_ELobbyTypeFriendsOnly : visibility == 2 ? k_ELobbyTypePrivate : k_ELobbyTypePublic;
	S.SteamAPI_ISteamMatchmaking_CreateLobby(g_steam.mm, type, 250);
}

void CloseSpectators()
{
	{
		std::lock_guard<std::mutex> lock(g_spectate.mx);
		g_spectate.wanted = false;
	}
	if (g_spectate.lobby) {
		if (S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_spectate.lobby) == g_steam.me) {
			SpecSet("playing", "");
			SpecSet("t0", "");
			SpecSet("t0ms", "");
		}
		S.SteamAPI_ISteamMatchmaking_LeaveLobby(g_steam.mm, g_spectate.lobby);
		LogI("steam", "spectator room closed");
		{
			std::lock_guard<std::mutex> lock(g_spectate.mx);
			g_spectate.lobby = 0;
		}
		if (OwnLobby()) {
			S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "sl", "");
			S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "sd", "");
		}
	}
	g_spectate.sent.clear();
	g_mainSent.clear();
	std::lock_guard<std::mutex> lock(g_spectate.mx);
	g_spectate.ids.clear();
}

void MirrorSpectators()
{
	if (g_spectate.creating && GetTickCount() - g_spectate.creatingSince > kSearchPatienceMs) {
		g_spectate.creating = false;
		LogI("steam", "the spectator room was never created; trying again");
	}
	if (g_spectate.wanted && !g_spectate.lobby && !g_spectate.creating && g_lobby) OpenSpectators(g_spectate.delay, g_spectate.visibility);
	if (!g_spectate.lobby) return;
	if (!OwnLobby()) return;
	static const char *const kCopy[] = {"name", "host", "hostid", "map", "mode", "key", "scen", "pw", "irver", "irlvl", "irbuild", "mods", "slots", "plist", "pids", "opts", "rules", "save", "t0", "t0ms", "playing", "modsv", "nopt", "drop"};
	SpecSet("irs", Data(g_lobby, "irm"));
	for (const char *k : kCopy) SpecSet(k, Data(g_lobby, k));
	// The broadcast of an unlisted room (a ranked match's) has its own audience.
	const std::string access = Data(g_lobby, "vis");
	SpecSet("vis", access == "2" ? std::to_string(g_spectate.visibility) : access);
	SpecSet("main", std::to_string(g_lobby));
	SpecSet("delay", std::to_string(g_spectate.delay));
	MainSet("sl", std::to_string(g_spectate.lobby));
	MainSet("sd", std::to_string(g_spectate.delay));
	static DWORD lastBeat = 0;
	if (GetTickCount() - lastBeat > 30000) {
		lastBeat = GetTickCount();
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_spectate.lobby, "alive", std::to_string(static_cast<long long>(time(nullptr))).c_str());
	}
	std::vector<uint64_t> ids;
	const int n = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, g_spectate.lobby);
	for (int i = 0; i < n; i++) {
		const uint64 m = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, g_spectate.lobby, i);
		if (m != g_steam.me) ids.push_back(m);
	}
	std::lock_guard<std::mutex> lock(g_spectate.mx);
	g_spectate.ids = std::move(ids);
}

void FoldSpectator(OnlineLobby &row, const OnlineLobby &s)
{
	row.specLobby = s.id;
	row.spectators = s.spectators;
	row.specDelay = s.specDelay;
	// The main room can already be waiting for another game while its spectator mirror is still catching up.
	if (row.playing && s.playing && !row.started && !row.startedMs) {
		row.started = s.started;
		row.startedMs = s.startedMs;
	}
}

void MergeSpectateLobbies(std::vector<OnlineLobby> &list)
{
	std::vector<OnlineLobby> specs, rest;
	for (const OnlineLobby &l : list) (l.spectate ? specs : rest).push_back(l);
	for (OnlineLobby &s : specs) {
		const uint64 mainId = _strtoui64(Data(s.id, "main").c_str(), nullptr, 10);
		bool merged = false;
		for (OnlineLobby &l : rest) {
			if (l.id != mainId) continue;
			FoldSpectator(l, s);
			merged = true;
		}
		if (merged) continue;
		// An unlisted room stays out of the list: nobody but its players enters it, and its game shows as something to watch.
		if (mainId && mainId != g_lobby && Data(mainId, "vis") != "2" && Data(mainId, "imperivm") == "1" && Data(mainId, "v") == kProtocol &&
			_strtoui64(Data(mainId, "hostid").c_str(), nullptr, 10) != g_steam.me && !StaleLobby(mainId)) {
			OnlineLobby mainLobby = ReadLobby(mainId);
			FoldSpectator(mainLobby, s);
			rest.push_back(mainLobby);
			continue;
		}
		s.spectate = false;
		s.specOnly = true;
		s.specLobby = s.id;
		rest.push_back(s);
	}
	list = std::move(rest);
}
}

namespace steamnet_impl {
void RoomOnMessage(uint64 peer, uint8_t type, const std::string &text)
{
	unsigned seq = 0;
	int ms = 0;
	if (type == kRmCountdown && sscanf_s(text.c_str(), "%u %d", &seq, &ms) == 2) {
		const int ping = NetStatOf(peer).ping;
		const int lag = ping > 0 ? (std::min)(ping / 2, 1000) : 0;
		ms = (std::max)(0, (std::min)(ms, 60000) - lag);
		LogD("room", "countdown %u from the host: %d ms (ping %d)", seq, ms, ping);
		GameRoomCountdownReceived(seq, ms);
		UiWakeGameThread();
	}
	else if (type == kRmCountdownCancel && sscanf_s(text.c_str(), "%u", &seq) == 1) {
		GameRoomCountdownReceived(seq, -1);
		UiWakeGameThread();
	}
	else if (type == kRmTyping) {
		std::lock_guard<std::mutex> lock(g_lock);
		if (text == "1") g_share.typing[peer] = GetTickCount();
		else g_share.typing.erase(peer);
	}
	else if (type == kRmChatAllies || type == kRmChatPrivate) {
		const std::string line = text.c_str();
		if (line.find_first_not_of(' ') == std::string::npos) return;
		AddChatLine(peer, Name(peer), line, type == kRmChatAllies ? kChatAllies : kChatPrivate);
		UiSoundPlay(0);
	}
}
}

namespace {
void SendToMembers(uint8_t type, const std::string &data)
{
	const int n = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, g_lobby);
	for (int i = 0; i < n; i++) {
		const uint64 m = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, g_lobby, i);
		if (m != g_steam.me) g_share.rejoinOut.push_back({m, type, data});
	}
	PumpRejoinOut();
}
}

void SteamSendChatTo(const std::vector<uint64_t> &to, int scope, const std::string &toName, const std::string &text)
{
	if (!SteamOnlineReady() || text.empty() || text.size() > kRoomChatMax || to.empty()) return;
	Post([to, scope, toName, text] {
		if (!g_lobby) return;
		for (const uint64_t who : to) {
			if (who != g_steam.me && InLobby(g_lobby, who)) g_share.rejoinOut.push_back({who, scope == kChatAllies ? kRmChatAllies : kRmChatPrivate, text});
		}
		PumpRejoinOut();
		AddChatLine(g_steam.me, Name(g_steam.me), text, scope, toName);
	});
}

void SteamSendTyping(bool on)
{
	if (!SteamOnlineReady()) return;
	Post([on] {
		if (g_lobby) SendToMembers(kRmTyping, on ? "1" : "0");
	});
}

bool SteamSendRoomCountdown(unsigned seq, int ms)
{
	if (!SteamOnlineReady()) return false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_room.id || !g_room.owner) return false;
	}
	char text[32];
	if (ms >= 0) sprintf_s(text, "%u %d", seq, ms);
	else sprintf_s(text, "%u", seq);
	const uint8_t type = ms >= 0 ? kRmCountdown : kRmCountdownCancel;
	const std::string data = text;
	Post([type, data] {
		if (OwnLobby()) SendToMembers(type, data);
	});
	return true;
}

std::string SteamCurrentRoomName()
{
	if (g_leave.active) return std::string();
	std::lock_guard<std::mutex> lock(g_lock);
	return g_room.id ? g_room.info.name : std::string();
}

bool SteamRenameRoom(const std::string &name)
{
	if (!SteamOnlineReady() || name.empty()) return false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_room.id || !g_room.owner) return false;
	}
	Post([name] {
		if (!OwnLobby()) {
			LogW("steam", "the room was not renamed: this PC no longer owns it");
			return;
		}
		const std::string before = Data(g_lobby, "name");
		if (before == name) return;
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "name", name.c_str());
		g_creating.name = name;
		LogI("steam", "room \"%s\" renamed to \"%s\"", before.c_str(), name.c_str());
		SetPresence();
		UpdateRoom();
		MirrorSpectators();
	});
	return true;
}
