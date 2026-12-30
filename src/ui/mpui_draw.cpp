// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <mutex>
#include <atomic>

#include "ui/textedit.h"
#include "MinHook.h"
#include "core/log.h"
#include "ui/modui.h"
#include "net/lanbeacon.h"
#include "mods/civsets.h"
#include "net/rejoin.h"
#include "net/spectator.h"
#include "net/steamnet.h"
#include "net/typing.h"
#include "net/leagueclient_tourney.h"
#include "addr/state.h"

#include "game/mappreview.h"
#include "ui/hovertip.h"
#include "ui/leaguemastery.h"
#include "ui/leaguemodsprep.h"
#include "ui/leagueui.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_tourney.h"
#include "ui/patronui.h"

using namespace mpui_impl;

int g_bgW = 0;
int g_bgH = 0;
DWORD g_bgTime = 0;

std::string BackgroundCachePath()
{
	char path[MAX_PATH] = {};
	GetModuleFileNameA(nullptr, path, MAX_PATH);
	if (char *slash = strrchr(path, '\\')) *(slash + 1) = 0;
	return std::string(path) + "imperivm-resurrected\\_cache\\menu-background.bmp";
}

bool MostlyBlack(const uint32_t *buf, size_t n)
{
	unsigned long long sum = 0;
	size_t count = 0;
	for (size_t i = 0; i < n; i += 997, count++) sum += ((buf[i] >> 16) & 255) + ((buf[i] >> 8) & 255) + (buf[i] & 255);
	return count == 0 || sum / count < 30;
}

void PersistBackground(const uint32_t *buf, int w, int h)
{
	static bool done = false;
	if (done) return;
	done = true;
	const std::string path = BackgroundCachePath();
	CreateDirectoryA((path.substr(0, path.rfind('\\'))).c_str(), nullptr);
	FILE *fp = nullptr;
	if (fopen_s(&fp, path.c_str(), "wb") != 0 || !fp) return;
	const int stride = (w * 3 + 3) & ~3;
	unsigned char head[54] = {'B', 'M'};
	*reinterpret_cast<unsigned *>(head + 2) = 54 + stride * h;
	*reinterpret_cast<unsigned *>(head + 10) = 54;
	*reinterpret_cast<unsigned *>(head + 14) = 40;
	*reinterpret_cast<int *>(head + 18) = w;
	*reinterpret_cast<int *>(head + 22) = h;
	*reinterpret_cast<unsigned short *>(head + 26) = 1;
	*reinterpret_cast<unsigned short *>(head + 28) = 24;
	fwrite(head, 1, 54, fp);
	std::vector<unsigned char> line(stride, 0);
	for (int y = h - 1; y >= 0; y--) {
		const uint32_t *row = buf + static_cast<size_t>(y) * w;
		for (int x = 0; x < w; x++) {
			line[x * 3 + 0] = static_cast<unsigned char>(row[x] & 255);
			line[x * 3 + 1] = static_cast<unsigned char>((row[x] >> 8) & 255);
			line[x * 3 + 2] = static_cast<unsigned char>((row[x] >> 16) & 255);
		}
		fwrite(line.data(), 1, stride, fp);
	}
	fclose(fp);
}

void SaveBackground(const uint32_t *buf, int w, int h, bool darkened)
{
	if (g_bgW == w && g_bgH == h && GetTickCount() - g_bgTime < 300) return;
	const size_t n = static_cast<size_t>(w) * h;
	g_bg.resize(n);
	for (size_t i = 0; i < n; i++) g_bg[i] = darkened ? buf[i] : 0xff000000u | ((buf[i] >> 1) & 0x7f7f7f);
	g_bgW = w;
	g_bgH = h;
	g_bgTime = GetTickCount();
}

std::atomic<bool> g_wakePosted{false};

void MpUiSetGameWindow(HWND hwnd)
{
	g_wakeWnd = hwnd;
}

void MpUiWakeHandled()
{
	g_wakePosted = false;
}

void WakeGameThread()
{
	const HWND hwnd = g_wakeWnd;
	if (hwnd && !g_wakePosted.exchange(true) && !PostMessageA(hwnd, kMsgMpUiWake, 0, 0)) g_wakePosted = false;
}

void MpUiWakeGameThread()
{
	WakeGameThread();
}

void MpUiObserveFrame(const uint32_t *buf, int w, int h)
{
	if (MpUiMainMenuVisible() && !GameRoomActive() && !MostlyBlack(buf, static_cast<size_t>(w) * h)) {
		SaveBackground(buf, w, h, false);
		PersistBackground(buf, w, h);
	}
}

namespace mpui_impl {
// Away from the room, who comes and goes still shows: the room's own lines about it are not on screen.
void ReadCurrentRoom()
{
	const uint64_t lastRoom = g_s.room.id;
	const uint32_t lastSerial = g_s.room.chatSerial;
	g_s.room = SteamCurrentRoom();
	if (g_s.room.id != lastRoom) g_s.chatScope = kChatAll;
	static TypingNotice typing;
	const TypingNotice::Say say = typing.Step(g_s.room.id, g_s.chatInput, GetTickCount());
	if (say != TypingNotice::Say::Nothing) SteamSendTyping(say == TypingNotice::Say::Started);
	if (!RoomAway(g_s) || g_s.room.id != lastRoom || g_s.room.chatSerial <= lastSerial) return;
	const size_t fresh = std::min<size_t>(g_s.room.chat.size(), g_s.room.chatSerial - lastSerial);
	for (size_t i = g_s.room.chat.size() - fresh; i < g_s.room.chat.size(); i++) {
		if (g_s.room.chat[i].system) ModUiToast(g_s.room.chat[i].text);
	}
}
}

bool OverlayActive(const State &st)
{
	if (st.changingHost) return true;
	// Away from the room, only the lobby's own windows: the room is open but not on screen.
	if (RoomAway(st)) return st.dropOpen || st.searching || st.passPrompt || st.syncConfirm || st.syncPhase;
	if (st.game.active) return st.dropOpen || st.setupDialog || EmojiPanelShown(st) || (st.game.picker && !SaveMapPicking(st));
	return st.dropOpen || st.searching || st.connecting || st.passPrompt || st.syncConfirm || st.syncPhase || st.recoverAsk ||
		RejoinClientActive() || RejoinClientFailed() || (st.room.id && st.room.info.spectate) ||
		(st.room.id && !st.gameClosedAt);
}

void MpUiDraw(uint32_t *buf, int w, int h)
{
	State st;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_s.open) return;
		if (SpectatorViewing() && !SpectatorCovering()) {
			g_s.open = false;
			return;
		}
		g_s.ready = SteamOnlineReady();
		g_s.status = SteamOnlineStatus();
		g_s.loading = SteamLobbiesLoading();
		g_s.lobbies = SteamLobbies();
		// The rooms of the game's own local network, beside Steam's, while the list is on screen.
		if (g_s.view == kViewList && (!g_s.game.active || RoomAway(g_s))) {
			AddLanRooms(g_s.lobbies);
			FollowSelectedRoom();
		}
		else LanBeaconStop();
		ReadCurrentRoom();
		if (g_s.room.id) g_s.lan = false;
		else if (g_s.lan && GameRoomActive()) {
			for (const GameRoomChatLine &l : GameRoomChat(g_s.room.chatSerial)) {
				OnlineChatLine c;
				c.who = l.who;
				c.text = l.text;
				c.minute = l.minute;
				c.at = l.at;
				g_s.room.chat.push_back(c);
			}
		}
		SyncTick();
		if (LeagueModsPrepReady()) {
			// The game restarts for the league's mods only when that cuts nothing off: no room, search, match or tournament game on.
			const auto tourney = LeagueTourneyMine();
			const TourneyNext &next = tourney->mine.next;
			const bool tourneyOn = next.present && (next.status == TourneyMatchStatus::Ready || next.status == TourneyMatchStatus::Live);
			LeagueModsPrepTick(!g_s.room.id && !g_s.connecting && !g_s.game.active && g_s.syncPhase == 0 && g_s.ranked.view.phase == LeagueRankedPhase::Idle &&
				!tourneyOn);
		}
		g_s.map = SteamMapStatus();
		if (g_s.map.state == 1) {
			static DWORD lastUnready = 0;
			const GameRoomSnapshot snap = GameRoomGet();
			if (snap.active && !snap.host && !snap.busy && GetTickCount() - lastUnready > 1500) {
				for (const GameRoomSlot &s : snap.slots) {
					if (s.used && s.local && s.ready) {
						lastUnready = GetTickCount();
						GameRoomToggleReady("scenario changed");
						LogI("room", "the host changed the scenario; you are not ready until you have it");
						break;
					}
				}
			}
		}
		g_s.save = SteamSaveStatus();
		bool roomOwner = false;
		for (const OnlineMember &m : g_s.room.members) {
			if (m.me && m.owner) roomOwner = true;
		}
		if (g_s.room.id) g_s.skirmishCivs = false;
		if (g_s.room.id && !roomOwner) {
			// The host can change the sets while the room is open: tell the guest, whatever happens to their own civilization.
			if (g_s.civSetsRoom == g_s.room.id && g_s.civSetsSeen != g_s.room.info.civSets) ModUiToast("The host changed the civilizations of the room.");
			g_s.civSetsRoom = g_s.room.id;
			g_s.civSetsSeen = g_s.room.info.civSets;
			CivRoomSetsSet(CivSetsSplit(g_s.room.info.civSets));
		}
		else if (!g_s.skirmishCivs && !g_s.lan && !g_s.room.id && !g_s.connecting && !g_s.autoHost && !g_flow.hostPending && !g_flow.inJoin && !g_autoJoin.active && !RejoinBusy()) {
			CivRoomSetsSet({});
		}
		if (g_s.joinCheck.id) {
			const State::JoinCheck check = g_s.joinCheck;
			if (SteamLobbyDataSerial(check.id) != check.serial || GetTickCount() - check.since > 1200) {
				g_s.joinCheck = State::JoinCheck();
				const OnlineLobby *fresh = nullptr;
				for (const OnlineLobby &l : g_s.lobbies) {
					if (l.id == check.id) fresh = &l;
				}
				if (fresh) TryJoinNow(*fresh, check.password, check.watch);
				else ModUiToast("That room is no longer open.");
			}
		}
		if (const uint64_t resync = SteamTakeResync()) {
			for (const OnlineLobby &l : g_s.lobbies) {
				const bool watch = l.specLobby == resync && (l.id != resync || l.specOnly);
				if (l.id == resync || watch) TryJoinNow(l, g_s.joinPassInput, watch);
			}
		}
		if (g_s.ownKey.empty()) g_s.ownKey = SteamOwnGameplayKey();
		if (g_s.view == kViewList && (!g_s.room.id || RoomAway(g_s)) && g_s.ready && !g_s.joinCheck.id && GetTickCount() - g_s.selectedPoll > 2500) {
			const std::vector<int> vis = Visible(g_s);
			if (g_s.selected >= 0 && g_s.selected < static_cast<int>(vis.size()) && !g_s.lobbies[vis[g_s.selected]].lan) {
				g_s.selectedPoll = GetTickCount();
				SteamRequestLobbyData(g_s.lobbies[vis[g_s.selected]].id);
			}
		}
		if (g_s.discordJoin) {
			const OnlineLobby *found = nullptr;
			for (const OnlineLobby &l : g_s.lobbies) {
				if (l.id == g_s.discordJoin) found = &l;
			}
			if (found) {
				const OnlineLobby lobby = *found;
				g_s.discordJoin = 0;
				LogI("discord", "joining room %s", lobby.name.c_str());
				TryJoin(lobby, "");
			}
			else if (GetTickCount() - g_s.discordJoinAt > 6000) {
				const uint64_t id = g_s.discordJoin;
				g_s.discordJoin = 0;
				LogW("discord", "the room is not in the list; trying to join directly");
				SteamJoinLobby(id, "");
			}
			else if (GetTickCount() - g_s.discordJoinRefresh > 1500) {
				g_s.discordJoinRefresh = GetTickCount();
				SteamRefreshLobbies();
			}
		}
		if (g_s.autoHost && g_s.room.id && roomOwner) {
			g_s.autoHost = false;
			DoAction(kHostGame, 0);
		}
		if (g_s.room.id && !roomOwner && g_s.room.info.hosting && !g_s.changingHost && g_s.room.transfer.key.empty() && !RejoinBusy()) {
			if (!g_s.autoEntered && !g_s.connecting && !g_s.game.active && !g_s.syncPhase && !g_s.syncConfirm && HostReconnectMayStart(g_s)) {
				g_s.autoEntered = true;
				LogI("lobby", "the host created the game; joining alone");
				DoAction(kEnterGame, 0);
			}
		}
		else {
			g_s.autoEntered = false;
		}
		if (!g_s.hostSave.file.empty()) {
			if (g_s.room.id && roomOwner && !g_s.hostSavePublished) {
				SteamPublishSave(g_s.hostSave.file, g_s.hostSave.name);
				g_s.hostSavePublished = true;
			}
			else if (!g_s.room.id && g_s.hostSavePublished) {
				g_s.hostSave = SaveEntry();
				g_s.hostSavePublished = false;
			}
		}
		GameRoomSnapshot snap = GameRoomGet();
		const bool justClosed = !snap.active && g_s.game.active && (g_s.startingCover || (g_s.gameWasActive && !g_s.leftByUser));
		if (snap.active && !snap.online && !g_s.game.active && !g_s.room.id) {
			CivRoomSetsSet(DefaultCivSets(ModsMountedChoice())); // a new skirmish starts with the civilizations of its Rules entry
			g_s.skirmishCivs = true;
		}
		if (!snap.active) g_s.civEdit = false;
		if (!justClosed) g_s.game = std::move(snap);
		g_s.canRequestReady = !justClosed && CanRequestRoomReady(g_s);
		g_s.readyUltimatumLeftMs = justClosed ? -1 : RoomReadyUltimatumLeftMs(g_s);
		ApplyPredicted(g_s.game, g_s.predicted);
		ApplySeatDisplay(g_s.game);
		ApplySaveLook(g_s.game);
		RedirectReplacedRaces(g_s.game);
		ResetDisallowedRaces(g_s.game);
		if (!g_s.game.active && (g_s.dropKind <= kDropPreset || g_s.dropKind == kDropBonus || g_s.dropKind == kDropTeam || g_s.dropKind == kDropMod)) g_s.dropOpen = false;
		if (!EmojiPanelShown(g_s)) g_s.emojis.open = false;
		if (g_s.dropOpen && g_s.dropKind == kDropSlot && (g_flow.arrivingIds[g_s.dropIndex & 7] || g_s.game.slots[g_s.dropIndex & 7].joining)) {
			g_s.dropOpen = false;
		}
		if (!g_s.game.picker && g_s.pickOpened) {
			g_s.pickSel = -1;
			g_s.pick.scroll = 0;
			g_s.pickOpened = false;
			g_s.pickSearch.clear();
			g_s.pickDelete = -1;
			g_s.pickGone.clear();
			g_s.pickNote.clear();
			if (g_s.focus == kPickSearchField) g_s.focus = kNoField;
		}
		else if (g_s.game.picker && !g_s.pickOpened) {
			g_s.pickOpened = true;
			CupScenariosRescan();
			MapPreviewReset();
		}
		const std::string name = SteamOnlinePlayerName();
		g_s.player = name.empty() ? "Player" : name;
		if (g_s.ready && (!g_s.room.id || RoomAway(g_s)) && GetTickCount() - g_s.lastRefresh > 15000) {
			g_s.lastRefresh = GetTickCount();
			SteamRefreshLobbies();
		}
		const std::string notice = SteamTakeNotice();
		if (!notice.empty()) ModUiToast(notice);
		RankedFrame();
		ClansFrame();
		QuickFrame();
		st = g_s;
		st.reconnectingHost = !st.game.active && HostRoomReconnecting(st);
	}
	// Every screen of the menu, the lobby as much as the room, covers the whole screen over the engraved map.
	const ScreenView view = ScreenViewFor(w, h);
	st.viewW = view.w;
	st.viewH = view.h;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.uiScale = view.s;
		g_s.viewW = st.viewW;
		g_s.viewH = st.viewH;
	}
	PanelRender r(g_canvas, buf, w, h);
	if (!BeginFullScreen(r, view, "multiplayer")) return;
	r.Focus(st.tabAction, st.tabArg);
	if (st.mouseDown || GetTickCount() - st.pressTime < 150) {
		r.p.pressAction = st.pressAction;
		r.p.pressArg = st.pressArg;
	}
	// Only the lists painted in this frame may take clicks: a scrollbar left from
	// another view would catch them where it used to be.
	g_detail.geomOut = ListGeom();
	g_chat.geomOut = ListGeom();
	g_roomsPageOut = -1;
	// A player's badge opens their row on the ranked screens, and their profile on the others and in a room.
	if (!st.game.active || RoomAway(st)) {
		if (st.view == kViewRanked && !st.room.id) LeagueBadgeClicksBegin(kRankedAct, kRkBadge, kRkBadgeEnd - kRkBadge);
		else LeagueBadgeClicksBegin(kRankedAct, kRkBadgeProfile, kRkProfileArgEnd - kRkBadgeProfile, "Click: see their profile");
	}
	st.mapTypeHover = HoveredMapType(r.p, st);
	PaintScreen(r.p, st);
	PaintContextMenu(r.p, st.menu, st.viewW, st.viewH, kMenuPick, kMenuClose, st.mouseX, st.mouseY);
	LeagueBadgeClicksEnd();
	// The clan's card has its own.
	if ((OverlayActive(st) && st.setupDialog != kSetupOpenClan) || st.dropOpen || st.speedDrag || st.menu.open) ClearHoverTip();
	PaintHoverTip(r.p, st.viewW, st.viewH);
	PaintPatronTip(r.p, st.viewW, st.viewH);
	PaintLeagueBadgeTip(r.p, st.viewW, st.viewH);
	PaintMasteryTip(r.p, st.viewW, st.viewH);
	WakeGameThread();
	r.End(255);
	// Asked before the lock: it takes it.
	const bool hiddenRoom = TourneyRoomHidden(st) || RankedRoomHidden(st) || RankedRoomLeaving(st) || RoomAway(st);
	std::lock_guard<std::mutex> lock(g_lock);
	g_s.hits = std::move(r.hits);
	g_s.paneAreas = OverlayActive(st) && !EmojiPanelShown(st) ? std::vector<PaneArea>() : std::move(r.panes);
	// Over the room only the panel's own list takes the wheel.
	if (EmojiPanelShown(st)) {
		g_s.paneAreas.erase(std::remove_if(g_s.paneAreas.begin(), g_s.paneAreas.end(), [](const PaneArea &a) { return a.id != kPaneEmojis; }), g_s.paneAreas.end());
	}
	if (g_s.lobbyReveal && g_roomsPageOut >= 0) {
		g_s.pages[kPagesRooms] = g_roomsPageOut;
		g_s.lobbyReveal = false;
	}
	g_s.syncGeom = g_syncGeomOut;
	g_s.createModsGeom = g_createModsGeomOut;
	const bool overlay = OverlayActive(st);
	// A hidden cup room was not painted: its lists, where they were last drawn, would take the match page's clicks.
	g_s.pickGeom = hiddenRoom ? ListGeom() : g_pickGeomOut;
	g_s.optGeom = overlay || !st.game.active || hiddenRoom ? ListGeom() : g_optGeomOut;
	g_s.detailGeom = overlay ? ListGeom() : g_detail.geomOut;
	g_s.chatGeom = overlay ? ListGeom() : g_chat.geomOut;
}
