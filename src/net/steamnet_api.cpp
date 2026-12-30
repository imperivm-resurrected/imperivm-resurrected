// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cstring>
#pragma warning(push)
#pragma warning(disable : 4996 4828)
#pragma warning(pop)
#include "core/buildid.h"
#include "core/guard.h"
#include "core/syncdiag.h"
#include "mods/mods.h"
#include "i18n/tr.h"

#include "net/nettune.h"
#include "net/animavatar.h"
#include "net/patrons.h"
#include "net/steamnet_internal.h"
#include "net/typing.h"
#include "core/version.h"

using namespace steamnet_impl;

void StartSteamOnline()
{
	SafeThread(SteamThread).detach();
}

bool SteamOnlineReady()
{
	return g_ready;
}

bool SteamDisconnected()
{
	return g_ready && !g_loggedOn;
}

std::string SteamOnlineStatus()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_status;
}

std::string SteamOnlinePlayerName()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_myName;
}

uint64_t SteamOwnId()
{
	return SteamOnlineReady() ? g_steam.me : 0;
}

std::map<uint64_t, std::shared_ptr<const OnlineAvatar>> g_avatars;
std::map<uint64_t, DWORD> g_avatarAsked;

void LoadAvatar(uint64 id)
{
	// The big discs of the match and the profile drew the 64 px picture at twice its size: the 184 px one when Steam has it (-1 while it
	// brings it, asked again shortly), the medium one meanwhile.
	const int largeImage = S.SteamAPI_ISteamFriends_GetLargeFriendAvatar ? S.SteamAPI_ISteamFriends_GetLargeFriendAvatar(g_steam.friends, id) : 0;
	const bool large = largeImage > 0;
	const int image = large ? largeImage : S.SteamAPI_ISteamFriends_GetMediumFriendAvatar(g_steam.friends, id);
	if (image == 0) {
		S.SteamAPI_ISteamFriends_RequestUserInformation(g_steam.friends, id, false);
		return;
	}
	if (image < 0) return;
	ISteamUtils *utils = S.SteamAPI_SteamUtils_v011();
	uint32 w = 0, h = 0;
	if (!S.SteamAPI_ISteamUtils_GetImageSize(utils, image, &w, &h) || !w || !h || w > 256 || h > 256) return;
	std::vector<uint8_t> rgba(w * h * 4);
	if (!S.SteamAPI_ISteamUtils_GetImageRGBA(utils, image, rgba.data(), static_cast<int>(rgba.size()))) return;
	auto a = std::make_shared<OnlineAvatar>();
	a->large = large || !S.SteamAPI_ISteamFriends_GetLargeFriendAvatar;
	a->width = static_cast<int>(w);
	a->height = static_cast<int>(h);
	a->bgra.resize(w * h);
	for (size_t i = 0; i < a->bgra.size(); i++) {
		const uint8_t *p = &rgba[i * 4];
		a->bgra[i] = (static_cast<uint32_t>(p[3]) << 24) | (p[0] << 16) | (p[1] << 8) | p[2];
	}
	std::lock_guard<std::mutex> lock(g_lock);
	g_avatars[id] = a;
}

std::shared_ptr<const OnlineAvatar> SteamAvatar(uint64_t id)
{
	if (!id || !SteamOnlineReady()) return nullptr;
	if (auto moving = AnimatedAvatar(id)) return moving;
	std::shared_ptr<const OnlineAvatar> have;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const auto it = g_avatars.find(id);
		if (it != g_avatars.end()) have = it->second;
		if (have && have->large) return have;
		DWORD &asked = g_avatarAsked[id];
		if (asked && GetTickCount() - asked < 2000) return have;
		asked = GetTickCount();
	}
	Post([id] { LoadAvatar(id); });
	return have;
}

void SteamRefreshLobbies()
{
	if (!SteamOnlineReady()) return;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_search.loading) {
			if (GetTickCount() - g_search.loadingSince < kSearchPatienceMs) return;
			LogW("steam", "the room search did not respond; repeating");
		}
		g_search.loading = true;
		g_search.loadingSince = GetTickCount();
	}
	Post([] { RequestLobbySearch(); });
}

void SteamRequestLobbyData(uint64_t id)
{
	if (!id || !SteamOnlineReady()) return;
	Post([id] { S.SteamAPI_ISteamMatchmaking_RequestLobbyData(g_steam.mm, id); });
}

unsigned SteamLobbyDataSerial(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_lock);
	const auto it = g_search.dataSerial.find(id);
	return it == g_search.dataSerial.end() ? 0 : it->second;
}

uint64_t SteamTakeResync()
{
	const unsigned long long id = g_resync.lobby.exchange(0);
	return id && GetTickCount() - g_resync.at < 8000 ? id : 0;
}

bool SteamLobbiesLoading()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_search.loading && GetTickCount() - g_search.loadingSince < kSearchPatienceMs;
}

std::vector<OnlineLobby> SteamLobbies()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_search.lobbies;
}

void SteamCreateLobby(const OnlineCreateSettings &s)
{
	if (!SteamOnlineReady()) return;
	Post([s] {
		g_leave.skipRefresh = true;
		Leave();
		g_leave.skipRefresh = false;
		g_creating = s;
		// An unlisted room (2) is a public lobby of Steam that this mod lists nowhere ("vis" 2): a Private one is entered only through an
		// invitation, which no player who comes back to its game has (isteammatchmaking.h), while a public one is entered by its id once
		// joinable. The host keeps it closed during the game and opens it only to a player of that game it lets back in
		// (SteamRejoinAllow); anyone else who enters is put out.
		const ELobbyType type = s.visibility == 1 ? k_ELobbyTypeFriendsOnly : k_ELobbyTypePublic;
		S.SteamAPI_ISteamMatchmaking_CreateLobby(g_steam.mm, type, std::max(2, std::min(8, s.maxPlayers)));
	});
}

void SteamJoinLobby(uint64_t id, const std::string &password, bool forContentSync)
{
	if (!SteamOnlineReady()) return;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_pendingJoin.password = password;
	}
	Post([id, forContentSync] {
		g_pendingJoin.invite = false;
		g_pendingJoin.syncLobby = forContentSync ? id : 0;
		if (id == g_lobby && !g_leave.active) return;
		g_pendingJoin.id = id;
		g_pendingJoin.deadline = GetTickCount() + 1500;
		S.SteamAPI_ISteamMatchmaking_RequestLobbyData(g_steam.mm, id);
	});
}

bool SteamPasswordMatches(const OnlineLobby &lobby, const std::string &password)
{
	return lobby.passwordHash.empty() || Fnv(password) == lobby.passwordHash;
}

bool SteamTakeJoinRefused()
{
	return g_signal.joinRefused.exchange(false);
}

bool SteamTakeWrongPassword()
{
	return g_signal.wrongPassword.exchange(false);
}

bool SteamTakeCreateFailed()
{
	return g_signal.createFailed.exchange(false);
}

uint32_t SteamMembership()
{
	return g_membership;
}

void SteamLeaveLobby(uint32_t onlyIfMembership)
{
	if (!SteamOnlineReady()) return;
	Post([onlyIfMembership] {
		if (!g_lobby) {
			Leave();
			return;
		}
		if (onlyIfMembership && g_membership != onlyIfMembership) return;
		g_leave.active = true;
		g_leave.at = GetTickCount() + 500;
	});
}

OnlineRoom SteamCurrentRoom()
{
	if (g_leave.active) return OnlineRoom();
	std::lock_guard<std::mutex> lock(g_lock);
	OnlineRoom room = g_room;
	for (OnlineMember &m : room.members) {
		const auto typing = g_share.typing.find(m.id);
		m.typing = typing != g_share.typing.end() && GetTickCount() - typing->second < TypingNotice::kForgetMs;
		const auto it = g_share.sendProgress.find(m.id);
		if (it != g_share.sendProgress.end() && it->second.second) {
			m.receiving = static_cast<int>(it->second.first * 100 / it->second.second);
			m.receivingBytes = it->second.second;
		}
		else {
			const auto ext = g_share.extProgress.find(m.id);
			if (ext != g_share.extProgress.end() && GetTickCount() - ext->second.stamp < 6000) {
				m.receiving = static_cast<int>(ext->second.got * 100 / ext->second.total);
				m.receivingBytes = ext->second.total;
			}
		}
	}
	return room;
}

void SteamAddPatronJoined(uint64_t room, uint64_t id, const std::string &name)
{
	OnlineChatLine l;
	l.system = true;
	l.patron = true;
	l.id = id;
	l.who = name;
	l.text = PatronJoinedNotice(name, PatronOf(id).tier);
	SYSTEMTIME now;
	GetLocalTime(&now);
	l.minute = now.wHour * 60 + now.wMinute;
	std::lock_guard<std::mutex> lock(g_lock);
	if (!room || g_room.id != room) return;
	// The usual join line went out before the lookup answered: it becomes the patron's line.
	for (auto it = g_room.chat.rbegin(); it != g_room.chat.rend(); ++it) {
		if (it->system && !it->patron && it->id == id) {
			it->patron = true;
			it->who = name;
			it->text = l.text;
			g_room.chatSerial++;
			return;
		}
	}
	g_room.chat.push_back(l);
	g_room.chatSerial++;
	if (g_room.chat.size() > 300) g_room.chat.erase(g_room.chat.begin());
}

void SteamSendChat(const std::string &text)
{
	if (!SteamOnlineReady() || text.empty()) return;
	Post([text] {
		if (g_lobby) S.SteamAPI_ISteamMatchmaking_SendLobbyChatMsg(g_steam.mm, g_lobby, text.c_str(), static_cast<int>(text.size()) + 1);
	});
}

namespace {
std::mutex g_quietMx;
std::vector<uint64_t> g_quiet;
}

void SteamQuietInvitesFrom(const std::vector<uint64_t> &players)
{
	std::lock_guard<std::mutex> lock(g_quietMx);
	g_quiet = players;
}

namespace steamnet_impl {
bool QuietInviter(uint64_t who)
{
	std::lock_guard<std::mutex> lock(g_quietMx);
	return std::find(g_quiet.begin(), g_quiet.end(), who) != g_quiet.end();
}
}

namespace {
void OpenProfileInClient(uint64_t id)
{
	const std::string url = "steam://url/SteamIDPage/" + std::to_string(id);
	ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenChatInClient(uint64_t id)
{
	const std::string url = "steam://friends/message/" + std::to_string(id);
	ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	LogI("steam", "chat with a player opened in the Steam client");
}
}

void SteamOpenChat(uint64_t id)
{
	if (!id) return;
	if (!SteamOnlineReady()) {
		OpenChatInClient(id);
		return;
	}
	Post([id] {
		ISteamUtils *utils = S.SteamAPI_SteamUtils_v011();
		if (!g_steam.friends || !utils || !S.SteamAPI_ISteamUtils_IsOverlayEnabled(utils)) {
			OpenChatInClient(id);
			return;
		}
		S.SteamAPI_ISteamFriends_ActivateGameOverlayToUser(g_steam.friends, "chat", id);
		LogI("steam", "chat with a player opened in the overlay");
	});
}

void SteamOpenProfile(uint64_t id)
{
	if (!id) return;
	if (!SteamOnlineReady()) {
		OpenProfileInClient(id);
		return;
	}
	Post([id] {
		ISteamUtils *utils = S.SteamAPI_SteamUtils_v011();
		if (g_steam.friends && utils && S.SteamAPI_ISteamUtils_IsOverlayEnabled(utils)) S.SteamAPI_ISteamFriends_ActivateGameOverlayToUser(g_steam.friends, "steamid", id);
		else OpenProfileInClient(id);
	});
}

std::vector<uint64_t> SteamFriendIds()
{
	static std::mutex mx;
	static std::vector<uint64_t> friends;
	static DWORD readAt = 0;
	static bool asked = false;
	if (!SteamOnlineReady()) return {};
	std::lock_guard<std::mutex> lock(mx);
	if (!asked && (!readAt || GetTickCount() - readAt > 60000)) {
		asked = true;
		Post([] {
			std::vector<uint64_t> list;
			const int count = g_steam.friends ? S.SteamAPI_ISteamFriends_GetFriendCount(g_steam.friends, k_EFriendFlagImmediate) : 0;
			for (int i = 0; i < count && i < 500; i++) {
				const uint64 f = S.SteamAPI_ISteamFriends_GetFriendByIndex(g_steam.friends, i, k_EFriendFlagImmediate);
				if (f) list.push_back(f);
			}
			std::lock_guard<std::mutex> done(mx);
			if (list.size() != friends.size()) LogI("steam", "%d friends read for the leaderboard", static_cast<int>(list.size()));
			friends = std::move(list);
			readAt = GetTickCount();
			asked = false;
		});
	}
	return friends;
}

std::vector<SteamFriendInfo> SteamFriendsInfo()
{
	static std::mutex mx;
	static std::vector<SteamFriendInfo> friends;
	static DWORD readAt = 0;
	static bool asked = false;
	if (!SteamOnlineReady()) return {};
	std::lock_guard<std::mutex> lock(mx);
	if (!asked && (!readAt || GetTickCount() - readAt > 10000)) {
		asked = true;
		Post([] {
			std::vector<SteamFriendInfo> list;
			const uint32 app = S.SteamAPI_ISteamUtils_GetAppID(S.SteamAPI_SteamUtils_v011());
			const int count = g_steam.friends ? S.SteamAPI_ISteamFriends_GetFriendCount(g_steam.friends, k_EFriendFlagImmediate) : 0;
			for (int i = 0; i < count && i < 500; i++) {
				const uint64 f = S.SteamAPI_ISteamFriends_GetFriendByIndex(g_steam.friends, i, k_EFriendFlagImmediate);
				if (!f) continue;
				SteamFriendInfo x;
				x.id = f;
				x.name = Name(f);
				FriendGameInfo_t gi = {};
				x.inGame = S.SteamAPI_ISteamFriends_GetFriendGamePlayed(g_steam.friends, f, &gi) && gi.m_gameID.AppID() == app;
				x.presence = FriendPresenceOf(static_cast<int>(S.SteamAPI_ISteamFriends_GetFriendPersonaState(g_steam.friends, f)), x.inGame);
				list.push_back(x);
			}
			std::sort(list.begin(), list.end(), [](const SteamFriendInfo &a, const SteamFriendInfo &b) {
				return FriendListBefore(a.presence, a.name, b.presence, b.name);
			});
			std::lock_guard<std::mutex> done(mx);
			friends = std::move(list);
			readAt = GetTickCount();
			asked = false;
		});
	}
	return friends;
}

void SteamOpenWebPage(const std::string &url)
{
	if (_strnicmp(url.c_str(), "https://", 8) != 0 && _strnicmp(url.c_str(), "http://", 7) != 0) return;
	auto browser = [url] {
		ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		LogI("steam", "web page opened in the browser");
	};
	if (!SteamOnlineReady()) {
		browser();
		return;
	}
	Post([url, browser] {
		ISteamUtils *utils = S.SteamAPI_SteamUtils_v011();
		if (!g_steam.friends || !utils || !S.SteamAPI_ISteamFriends_ActivateGameOverlayToWebPage || !S.SteamAPI_ISteamUtils_IsOverlayEnabled(utils)) {
			browser();
			return;
		}
		S.SteamAPI_ISteamFriends_ActivateGameOverlayToWebPage(g_steam.friends, url.c_str(), k_EActivateGameOverlayToWebPageMode_Modal);
		LogI("steam", "web page opened in the overlay");
	});
}

void SteamInviteFriends()
{
	if (!SteamOnlineReady()) return;
	Post([] {
		if (g_lobby) S.SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog(g_steam.friends, g_lobby);
	});
}

std::string SteamTakeNotice()
{
	std::lock_guard<std::mutex> lock(g_lock);
	std::string n = g_notice;
	g_notice.clear();
	return n;
}

std::string SteamOwnGameplayKey()
{
	return OwnKey();
}

void SteamRepublishContent()
{
	if (!SteamOnlineReady()) return;
	Post([] { RepublishContent(); });
}

RoomContent SteamRoomContent(const OnlineLobby &lobby, const std::string &ownKey, bool strictMap, bool watching)
{
	RoomContentFacts facts;
	facts.roomKey = lobby.gameplayKey;
	facts.ownKey = ownKey;
	facts.mapModId = lobby.scenModId;
	facts.haveMapMod = !lobby.scenModId.empty() && ModsMountedHasExact(lobby.scenModId, lobby.scenModVersion);
	const bool viewer = watching || lobby.spectate || lobby.specOnly;
	facts.mapSimple = !strictMap && lobby.scenSimple && (viewer || (!lobby.playing && !lobby.started));
	return CompareRoomContent(facts);
}

void SteamLeaveForContent(bool strictMap)
{
	if (!SteamOnlineReady()) return;
	Post([strictMap] {
		if (!g_lobby) return;
		const uint64 lobby = g_lobby;
		const OnlineLobby info = ReadLobby(lobby);
		const RoomContent content = SteamRoomContent(info, OwnKey(), strictMap);
		if (!RoomContentDiffers(content)) return;
		if (!info.spectate) RememberLobby(lobby);
		Leave();
		RefuseForContent(lobby, info, content);
	});
}

namespace {
// Sets a value of the room this computer holds, once for each room and value: the game thread publishes the same value again and again.
void PublishOwned(const char *key, const std::string &value)
{
	static std::map<std::string, std::pair<uint64, std::string>> sent;
	if (!OwnLobby()) return;
	std::pair<uint64, std::string> &last = sent[key];
	if (last.first == g_lobby && last.second == value) return;
	last = {g_lobby, value};
	S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, key, value.c_str());
}
}

void SteamSetHosting(bool hosting)
{
	if (!SteamOnlineReady()) return;
	Post([hosting] {
		if (OwnLobby()) {
			S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "hosting", hosting ? "1" : "");
			LogI("steam", "game %s", hosting ? "created in the game: the others can join now" : "closed");
		}
	});
}

void SteamPublishOptions(const std::string &text)
{
	if (!SteamOnlineReady()) return;
	static std::string pending;
	static DWORD pendingTick = 0;
	if (text == pending && GetTickCount() - pendingTick < 2000) return;
	pending = text;
	pendingTick = GetTickCount();
	Post([text] { PublishOwned("opts", text); });
}

void SteamPublishRules(unsigned rules)
{
	if (!SteamOnlineReady()) return;
	char text[16];
	sprintf_s(text, "%x", rules);
	const std::string value = text;
	Post([value] { PublishOwned("rules", value); });
}

void SteamPublishTeamColors(bool on)
{
	if (!SteamOnlineReady()) return;
	Post([on] { PublishOwned("tcol", on ? "1" : "0"); });
}

void SteamPublishCivSets(const std::string &value)
{
	if (!SteamOnlineReady()) return;
	Post([value] {
		static std::string last;
		static uint64 lastLobby = 0;
		if (!g_lobby || S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_lobby) != g_steam.me) return;
		if (value == last && g_lobby == lastLobby) return;
		last = value;
		lastLobby = g_lobby;
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "civsets", value.c_str());
	});
}

void SteamPublishSlots(const std::string &text)
{
	if (!SteamOnlineReady()) return;
	static std::string pending;
	static DWORD pendingTick = 0;
	if (text == pending && GetTickCount() - pendingTick < 2000) return;
	pending = text;
	pendingTick = GetTickCount();
	Post([text] { PublishOwned("slots", text); });
}

void SteamPublishDefeated(const std::string &lines)
{
	if (!SteamOnlineReady()) return;
	Post([lines] { PublishOwned("out", lines); });
}

void SteamPublishSaveColors(const std::string &text)
{
	if (!SteamOnlineReady()) return;
	static std::string pending;
	static uint32_t pendingMembership = 0;
	if (text == pending && SteamMembership() == pendingMembership) return;
	pending = text;
	pendingMembership = SteamMembership();
	Post([text] {
		if (!OwnLobby()) return;
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "savecolors", text.c_str());
	});
}

void SteamRequestMods(const std::vector<OnlineMod> &mods)
{
	if (!SteamOnlineReady()) return;
	Post([mods] {
		if (!g_lobby) return;
		AbortDownload();
		g_share.in = InTransfer();
		g_share.in.host = S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_lobby);
		g_share.in.tempRoot = ModsFolderPath() + "\\_downloads\\room";
		DeleteTree(g_share.in.tempRoot);
		MakeDirs(g_share.in.tempRoot);
		std::string text;
		uint64_t total = 0;
		for (const OnlineMod &m : mods) {
			text += m.id + "\t" + m.version + "\n";
			total += m.bytes;
		}
		{
			std::lock_guard<std::mutex> lock(g_lock);
			g_share.download = OnlineModDownload();
			g_share.download.active = true;
			g_share.download.total = total;
		}
		if (ShareSend(g_share.in.host, kShReq, text.data(), text.size()) != k_EResultOK) {
			FailDownload("could not contact the host");
			return;
		}
		LogI("content-share", "mods over steam: %u mods requested from the host (%llu bytes)", static_cast<unsigned>(mods.size()), total);
	});
}

OnlineModDownload SteamModDownload()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_share.download;
}

void SteamResetModDownload()
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_share.download = OnlineModDownload();
}

void SteamSetRejoin(uint64_t lobby)
{
	char value[64];
	sprintf_s(value, "%llu %llu", static_cast<unsigned long long>(lobby), static_cast<unsigned long long>(time(nullptr)));
	WritePrivateProfileStringA("Online", "ReturnToRoom", value, IniPath().c_str());
}

void SteamPublishScenario(const std::string &path)
{
	if (!SteamOnlineReady()) return;
	Post([path] { PublishScenario(path); });
}

OnlineMapStatus SteamMapStatus()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_share.mapStatus;
}

void SteamPublishSave(const std::string &file, const std::string &name)
{
	if (!SteamOnlineReady()) return;
	Post([file, name] { PublishSave(file, name); });
}

OnlineMapStatus SteamSaveStatus()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_share.saveStatus;
}

void SteamPublishWatchers(int count)
{
	if (!SteamOnlineReady()) return;
	static int pending = -1;
	static DWORD pendingTick = 0;
	if (count == pending && GetTickCount() - pendingTick < 2000) return;
	pending = count;
	pendingTick = GetTickCount();
	Post([count] { PublishOwned("watching", count > 0 ? std::to_string(count) : std::string()); });
}

int SteamRoomWatchers()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_room.info.watching;
}

void SteamSetPlaying(bool playing)
{
	if (!SteamOnlineReady()) return;
	const uint32_t membership = SteamMembership();
	Post([playing, membership] {
		if (!OwnLobby() || membership != g_membership || g_leave.active) return;
		if (playing && Data(g_lobby, "playing") == "1") return;
		if (playing && !g_startedAtMs) {
			FILETIME ft;
			GetSystemTimeAsFileTime(&ft);
			const unsigned long long now = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
			g_startedAtMs = static_cast<long long>((now - 116444736000000000ULL) / 10000ULL);
			const unsigned serverSeconds = SteamServerSeconds();
			g_startedAt = serverSeconds ? serverSeconds : g_startedAtMs.load() / 1000;
		}
		else if (!playing) {
			g_startedAt = 0;
			g_startedAtMs = 0;
		}
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "t0", playing ? std::to_string(g_startedAt.load()).c_str() : "");
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "t0ms", playing ? std::to_string(g_startedAtMs.load()).c_str() : "");
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "playing", playing ? "1" : "");
		S.SteamAPI_ISteamMatchmaking_SetLobbyJoinable(g_steam.mm, g_lobby, !playing);
		MirrorSpectators();
		LogI("steam", "room %s", playing ? "in game (closed to new players)" : "open again");
	});
}

void SteamSetSpectators(bool allow, int delaySeconds)
{
	if (!SteamOnlineReady()) return;
	Post([allow, delaySeconds] {
		if (allow) OpenSpectators(delaySeconds, g_spectate.visibility);
		else CloseSpectators();
	});
}

bool SteamSpectatorsOpen(int &delaySeconds)
{
	std::lock_guard<std::mutex> lock(g_spectate.mx);
	delaySeconds = g_spectate.delay;
	return g_spectate.wanted && g_spectate.lobby != 0;
}

long long SteamGameStartedAt()
{
	return g_startedAt;
}

long long SteamGameStartedAtMs()
{
	if (const long long own = g_startedAtMs) return own;
	std::lock_guard<std::mutex> lock(g_lock);
	return g_room.info.startedMs;
}

std::vector<uint64_t> SteamSpectatorIds()
{
	std::lock_guard<std::mutex> lock(g_spectate.mx);
	return g_spectate.ids;
}

void SteamSpectatorSend(uint64_t peer, uint8_t type, const std::string &data)
{
	if (!SteamOnlineReady() || !peer) return;
	Post([peer, type, data] {
		g_share.rejoinOut.push_back({peer, type, data});
		PumpRejoinOut();
	});
}

void SteamResetStaleSession(uint64_t peer)
{
	if (!SteamOnlineReady() || !peer) return;
	Post([peer] {
		SteamNetworkingIdentity who = Identity(peer);
		SteamNetConnectionInfo_t info = {};
		SteamNetConnectionRealTimeStatus_t status = {};
		const ESteamNetworkingConnectionState st =
			S.SteamAPI_ISteamNetworkingMessages_GetSessionConnectionInfo(g_steam.msgs, who, &info, &status);
		if (st != k_ESteamNetworkingConnectionState_ProblemDetectedLocally && st != k_ESteamNetworkingConnectionState_ClosedByPeer) return;
		S.SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser(g_steam.msgs, who);
		LogI("steam", "restarting the session with %s, which was broken (reason %d: %s)", Name(peer).c_str(), static_cast<int>(info.m_eEndReason), info.m_szEndDebug);
	});
}

void SteamRenewRoom()
{
	if (!SteamOnlineReady()) return;
	Post([] {
		if (g_lobby && !g_leave.active) S.SteamAPI_ISteamMatchmaking_JoinLobby(g_steam.mm, g_lobby);
	});
}

void SteamKick(uint64_t member)
{
	if (!SteamOnlineReady() || !member) return;
	Post([member] {
		if (!OwnLobby() || member == g_steam.me || Data(g_lobby, "playing") == "1") return;
		std::string list = Data(g_lobby, "kick");
		if (list.empty()) list = ";";
		const std::string id = std::to_string(member);
		if (list.find(";" + id + ";") == std::string::npos) list += id + ";";
		S.SteamAPI_ISteamMatchmaking_SetLobbyData(g_steam.mm, g_lobby, "kick", list.c_str());
		DropTransfers(member);
		LogI("steam", "%s kicked from the room", Name(member).c_str());
		UpdateRoom();
	});
}

void SteamRequestSeat(int slot)
{
	if (!SteamOnlineReady()) return;
	Post([slot] {
		if (!g_lobby) return;
		const uint64 owner = S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_lobby);
		if (!owner || owner == g_steam.me) return;
		const std::string text = std::to_string(slot);
		ShareSend(owner, kShSeat, text.data(), text.size());
		LogD("room", "asking the host for slot %d", slot + 1);
	});
}

void SteamSetMemberLimit(int n)
{
	if (!SteamOnlineReady() || n <= 0) return;
	static int pending = -1;
	static uint32_t pendingMembership = 0;
	if (n == pending && SteamMembership() == pendingMembership) return;
	pending = n;
	pendingMembership = SteamMembership();
	Post([n] {
		if (!OwnLobby()) return;
		if (S.SteamAPI_ISteamMatchmaking_GetLobbyMemberLimit(g_steam.mm, g_lobby) == n) return;
		S.SteamAPI_ISteamMatchmaking_SetLobbyMemberLimit(g_steam.mm, g_lobby, n);
		LogI("steam", "the room now admits %d players", n);
	});
}

void SteamSendSwap(uint64_t to, const std::string &text)
{
	if (!SteamOnlineReady() || !to) return;
	Post([to, text] {
		if (to == g_steam.me) {
			std::lock_guard<std::mutex> lock(g_seats.mx);
			g_seats.swaps.push_back({g_steam.me, text});
			return;
		}
		ShareSend(to, kShSwap, text.data(), text.size());
	});
}

bool SteamTakeSwap(uint64_t &from, std::string &text)
{
	std::lock_guard<std::mutex> lock(g_seats.mx);
	if (g_seats.swaps.empty()) return false;
	from = g_seats.swaps.front().first;
	text = g_seats.swaps.front().second;
	g_seats.swaps.pop_front();
	return true;
}

void SteamRequestColor(int slot, uint32_t rgb)
{
	if (!SteamOnlineReady()) return;
	Post([slot, rgb] {
		if (!g_lobby) return;
		const uint64 owner = S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_lobby);
		if (!owner || owner == g_steam.me) return;
		char text[32];
		sprintf_s(text, "%d %06x", slot, rgb & 0xffffff);
		ShareSend(owner, kShColor, text, strlen(text));
	});
}

bool SteamTakeColorRequest(int &slot, uint32_t &rgb)
{
	std::lock_guard<std::mutex> lock(g_seats.mx);
	if (g_seats.colors.empty()) return false;
	slot = g_seats.colors.front().first;
	rgb = g_seats.colors.front().second;
	g_seats.colors.pop_front();
	return true;
}

void SteamPublishCustomColors(const std::string &text)
{
	if (!SteamOnlineReady()) return;
	static std::string last;
	if (text == last) return;
	last = text;
	Post([text] { PublishOwned("pcolors", text); });
}

bool SteamTakeSeatRequest(uint64_t &member, int &slot)
{
	std::lock_guard<std::mutex> lock(g_seats.mx);
	if (g_seats.requests.empty()) return false;
	member = g_seats.requests.front().first;
	slot = g_seats.requests.front().second;
	g_seats.requests.pop_front();
	return true;
}

std::vector<std::string> SteamMissingScenario()
{
	std::vector<std::string> out;
	std::lock_guard<std::mutex> lock(g_lock);
	const std::vector<std::string> f = SplitTabs(g_share.scenarioValue);
	const bool fromMod = f.size() >= 6 && !f[3].empty();
	if (f.size() < 3 || (_strtoui64(f[1].c_str(), nullptr, 10) == 0 && !fromMod)) return out;
	for (const OnlineMember &m : g_room.members) {
		if (m.me) continue;
		const auto it = g_share.mapHave.find(m.id);
		if (it == g_share.mapHave.end() || it->second != g_share.scenarioValue) out.push_back(m.name);
	}
	return out;
}

std::string SteamScenarioModName()
{
	std::lock_guard<std::mutex> lock(g_lock);
	const std::vector<std::string> f = SplitTabs(g_share.scenarioValue);
	return f.size() >= 6 && !f[3].empty() ? f[5] : std::string();
}

std::string SteamVersionMismatch(const std::string &roomVersion, const std::string &roomRulesLevel, const std::string &roomBuild)
{
	const std::string mine = ModVersionText();
	if (roomVersion == mine) {
		if (BuildSha256().empty() && BuildShaValid(roomBuild)) {
			return "This game could not read its own mod DLL, so it cannot join rooms that check the build. Reinstall Imperivm Resurrected.";
		}
		if (!BuildSha256().empty() && CompareBuilds(BuildSha256(), roomBuild) == BuildMatch::kDifferent) {
			LogW("steam", "the room runs the build %s and this game %s", BuildShortId(roomBuild).c_str(), BuildShortId(BuildSha256()).c_str());
			return TrFmt("That room uses another build of Imperivm Resurrected %s. Both must install the same build.", {mine});
		}
		const std::string ownLevel = NetRulesLevel();
		if (roomRulesLevel.empty() || roomRulesLevel == ownLevel) return "";
		std::string roomRules, roomSim, ownRules, ownSim;
		SplitRulesLevel(roomRulesLevel, roomRules, roomSim);
		SplitRulesLevel(ownLevel, ownRules, ownSim);
		if (roomRules == ownRules) {
			LogW("steam", "the room's simulation differs from this game's: %s (room %s, here %s)", SimSignatureDiff(roomSim, ownSim).c_str(), roomSim.c_str(),
				ownSim.c_str());
			return Tr("That room's host plays with other settings that change the game (Config.ini, or CrashFix in imperivm-mod.ini). Both must use the same ones.");
		}
		LogW("steam", "the room uses %s %s and this build %s", mine.c_str(), roomRulesLevel.c_str(), ownLevel.c_str());
		return TrFmt("That room uses another build of Imperivm Resurrected %s. Both must install the same build.", {mine});
	}
	if (roomVersion.empty()) {
		return "That room uses an old version of Imperivm Resurrected (before 0.29). The host has to update to play "
			   "with you.";
	}
	if (ModsCompareVersions(roomVersion, mine) > 0) {
		return TrFmt("That room uses Imperivm Resurrected %s and you have %s. Update from the main menu to join.", {roomVersion, mine});
	}
	return TrFmt("That room uses Imperivm Resurrected %s, older than your %s. The host has to update to play with you.", {roomVersion, mine});
}

void SteamReportDownloadProgress(uint64_t got, uint64_t total)
{
	static DWORD last = 0;
	if (!SteamOnlineReady() || !total || GetTickCount() - last < 1000) return;
	last = GetTickCount();
	Post([got, total] {
		if (!g_lobby) return;
		const uint64 owner = S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_lobby);
		if (!owner || owner == g_steam.me) return;
		const std::string text = std::to_string(got) + " " + std::to_string(total);
		ShareSend(owner, kShProgress, text.data(), text.size());
	});
}

void SteamBroadcastCamera(int player, int x, int y, int zoom, uint32_t clock)
{
	if (!SteamOnlineReady()) return;
	Post([player, x, y, zoom, clock] {
		if (!g_lobby) return;
		// An older version reads the first three or four numbers and leaves the rest.
		const std::string text = std::to_string(player) + " " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(clock) + " " +
			std::to_string(zoom);
		const int n = S.SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(g_steam.mm, g_lobby);
		for (int i = 0; i < n; i++) {
			const uint64 m = S.SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(g_steam.mm, g_lobby, i);
			if (m != g_steam.me) ShareSend(m, kShCam, text.data(), text.size());
		}
	});
}

uint64_t SteamPovRoom(uint64_t &host)
{
	std::lock_guard<std::mutex> lock(g_lock);
	const OnlineLobby &info = g_room.info;
	if (!g_room.id || !info.playing || info.spectate || !info.specLobby || info.startedMs <= 0) return 0;
	for (const auto &member : g_room.members) {
		if (member.owner) {
			host = member.id;
			return info.startedMs;
		}
	}
	return 0;
}

void SteamSendPlayerPov(uint64_t host, uint64_t match, const std::string &wire)
{
	if (!host || !SteamOnlineReady()) return;
	Post([host, match, wire] {
		if (g_lobby && S.SteamAPI_ISteamMatchmaking_GetLobbyOwner(g_steam.mm, g_lobby) == host &&
			Data(g_lobby, "t0ms") == std::to_string(match))
			ShareSend(host, kShPov, wire.data(), wire.size());
	});
}

std::vector<NetPeerStat> SteamNetStats()
{
	std::lock_guard<std::mutex> lock(g_peerStats.mx);
	return g_peerStats.stats;
}

bool SteamTakeKicked()
{
	return g_signal.kicked.exchange(false);
}

void SteamRejoinSend(uint64_t peer, uint8_t type, const std::string &data)
{
	if (!SteamOnlineReady() || !peer) return;
	Post([peer, type, data] {
		if (IsBanned(g_lobby, peer)) return;
		g_rejoinAllowed.insert(peer);
		g_share.rejoinOut.push_back({peer, type, data});
		PumpRejoinOut();
	});
}

void SteamRejoinAllow(uint64_t peer)
{
	if (!SteamOnlineReady() || !peer) return;
	Post([peer] {
		if (IsBanned(g_lobby, peer)) return;
		g_rejoinAllowed.insert(peer);
		if (OwnLobby()) {
			S.SteamAPI_ISteamMatchmaking_SetLobbyJoinable(g_steam.mm, g_lobby, true);
			LogI("rejoin", "room open for %s", Name(peer).c_str());
		}
	});
}

void SteamRejoinJoin(uint64_t lobby)
{
	if (!SteamOnlineReady() || !lobby) return;
	g_signal.rejoinJoining = true;
	g_signal.joinFailCode = 0;
	Post([lobby] { Join(lobby); });
}

int SteamRejoinJoinFailed()
{
	return g_signal.joinFailCode.exchange(0);
}

void SteamRejoinJoinEnd()
{
	g_signal.rejoinJoining = false;
	g_signal.joinFailCode = 0;
}

uint64_t SteamRejoinLobby()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_room.id;
}

int SteamLobbyNumberOf(uint64_t id)
{
	if (!g_lobby || !id) return 0;
	return atoi(Data(g_lobby, ("k:" + std::to_string(id)).c_str()).c_str());
}
