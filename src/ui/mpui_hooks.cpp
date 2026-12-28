// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <mutex>
#include <atomic>

#include "ui/textedit.h"
#include "MinHook.h"
#include "hooks/codepatch.h"
#include "hooks/hookcount.h"
#include "hooks/orderdelay.h"
#include "core/leagueseats.h"
#include "core/log.h"
#include "net/hosthandoff.h"
#include "ui/conquestui.h"
#include "ui/mainmenuui.h"
#include "ui/modui.h"
#include "mods/vfs.h"
#include "ui/savesui.h"
#include "addr/net.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "game/loadcurtain.h"
#include "game/roomhold.h"

#include "ui/mpui_internal.h"

using namespace mpui_impl;

namespace mpui_impl {
namespace {
typedef bool(__cdecl *BoolFn_t)();
BoolFn_t g_origUpdateXmlExists = nullptr;
BoolFn_t g_origIsNewUpdate = nullptr;

bool __cdecl HookUpdateXmlExists() { return true; }

bool __cdecl HookIsNewUpdateAvailable()
{
	static int last = -1;
	const int n = ModUiUpdatesAvailable();
	if (n != last) {
		last = n;
		LogI("ui", "main menu update indicator: %d content packs have an update", n);
		VfsLogStats();
	}
	return n > 0;
}
}
}

namespace mpui_impl {
std::atomic<bool> g_menuRefresh{false};
std::atomic<HWND> g_wakeWnd{nullptr};
}

namespace mpui_impl {
namespace {
unsigned __fastcall HookMainMenuOnMessage(void *dlg, void *edx, int *msg);
}
}

namespace mpui_impl {
void RunMenuRefresh(void *dlg)
{
	int fake[16] = {};
	fake[0x10 / 4] = 0x1934f937;
	HookMainMenuOnMessage(dlg, nullptr, fake);
}
}

namespace mpui_impl {
namespace {
unsigned __fastcall HookMainMenuOnMessage(void *dlg, void *edx, int *msg)
{
	g_mainMenu = dlg;
	if (g_menuRefresh.exchange(false) && static_cast<unsigned>(msg[0x10 / 4]) != 0x1934f937) RunMenuRefresh(dlg);
	if (static_cast<unsigned>(msg[0x10 / 4]) == kMsgButtonClick) {
		void *sender = reinterpret_cast<void *>(msg[0xc / 4]);
		const int id = sender ? reinterpret_cast<GetId_t>((*reinterpret_cast<void ***>(sender))[0x1c / 4])(sender) : 0;
		// With the room kept behind the menu, Multiplayer is the mod's screen over the menu: the game's lobby would take the room's place.
		if (id == kIdMultiplayer && RoomHeld()) {
			std::lock_guard<std::mutex> lock(g_lock);
			g_s.classicPending = false;
			g_mainMenu = dlg;
			OpenMpMenu(true);
			ApplyOpenSection();
			return 0;
		}
		if (id == kIdMainMenuMods) {
			ModUiOpen();
			return 0;
		}
		if (id == kIdLoadGame) {
			SavesUiOpen();
			return 0;
		}
		if (id == kIdMultiplayer) {
			std::lock_guard<std::mutex> lock(g_lock);
			if (!g_s.classicPending) {
				g_mainMenu = dlg;
				OpenMpMenu(true);
				ApplyOpenSection();
				return 0;
			}
			g_s.classicPending = false;
		}
	}
	return g_origMainMenu(dlg, edx, msg);
}
}
}

typedef int(__cdecl *ShowModalMenu_t)(void *, const char *, const char *, int, int, void *, int);
ShowModalMenu_t g_origShowModal = nullptr;

std::string g_joinModalText;
const char *const kConquestVictoryIni = "conquestvictory.ini";

int __cdecl HookShowModalMenu(void *winos, const char *ini, const char *text, int a, int b, void *c, int d)
{
	std::string missingMap = LoadCurtainTakeMissingMap();
	if (!missingMap.empty()) {
		missingMap = Tr("You do not have the map of this replay: ") + missingMap.substr(missingMap.find_last_of("/\\") + 1);
		text = missingMap.c_str();
	}
	if (g_flow.inJoin) {
		LogD("lobby", "game message during the join: (not shown) %s", text ? text : "");
		if (!g_flow.joinAbort) g_joinModalText = text ? text : "";
		return 0;
	}
	LogD("lobby", "game message: (%s) %s", ini ? ini : "?", text ? text : "");
	LoadCurtainLift("a message of the game");
	bool wasOpen = false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		wasOpen = g_s.open;
		if (wasOpen) {
			const bool joining = g_s.connecting || g_autoJoin.active;
			g_s.connecting = false;
			g_autoJoin.active = false;
			g_s.open = false;
			if (joining) ModUiToast(std::string("The game says: ") + (text ? text : ""));
		}
	}
	const size_t iniLen = ini ? strlen(ini) : 0, victoryLen = strlen(kConquestVictoryIni);
	const bool victory = iniLen >= victoryLen && _stricmp(ini + iniLen - victoryLen, kConquestVictoryIni) == 0;
	if (victory) ConquestUiVictoryShown(text);
	g_gameModal++;
	const int r = g_origShowModal(winos, ini, text, a, b, c, d);
	g_gameModal--;
	if (victory) ConquestUiVictoryClosed();
	if (wasOpen && *reinterpret_cast<void **>(addr::kGame) == nullptr) {
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.open = true;
	}
	return r;
}

typedef int(__cdecl *JoinGameByIP_t)(unsigned ip);
JoinGameByIP_t g_origJoinByIP = nullptr;

int __cdecl HookJoinGameByIP(unsigned ip)
{
	const uint32_t handoff = g_autoJoin.active ? g_autoJoin.handoffMembership : 0;
	if (handoff) {
		// The engine reads the list selection again when Join is clicked.
		std::lock_guard<std::mutex> lock(g_lock);
		const auto dial = CheckHostReconnectDial(handoff, SteamMembership(), HostRoomReconnecting(g_s), ip, RoomOwnerAddress(g_s));
		if (dial == HostReconnectDial::Superseded) return 1;
		if (dial == HostReconnectDial::Retry) {
			RetryHostRoomConnection(g_s);
			LogW("lobby", "native selection changed during host transfer; retrying in the same lobby");
			return 1;
		}
	}
	else {
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_s.room.id && !HostRowMatches(ip, true, RoomOwnerAddress(g_s))) {
			LogW("lobby", "the game chosen is not the host's through Steam; searching again");
			return 1;
		}
	}
	GameRoomUseOnlineName(SteamOnlinePlayerName());
	LogI("lobby", "connecting to the host %s", RoomNumberOfAddress(ip) ? "through Steam" : "by the local network");
	const DWORD t0 = GetTickCount();
	g_flow.joinAbort = false;
	g_flow.joinCount++;
	g_flow.inJoin = true;
	const int r = g_origJoinByIP(ip);
	g_flow.inJoin = false;
	if (g_flow.joinAbort.exchange(false)) {
		LogW("lobby", "join: cancelled (%lu ms)", GetTickCount() - t0);
		return r ? r : 1;
	}
	LogAt(r ? kLogWarn : kLogInfo, "lobby", "join: %s (%lu ms)", r ? "could not connect" : "connected, waiting for the game room", GetTickCount() - t0);
	if (r) {
		const std::string why = g_joinModalText;
		g_joinModalText.clear();
		std::lock_guard<std::mutex> lock(g_lock);
		if (handoff) {
			if (handoff == SteamMembership() && RetryHostRoomConnection(g_s))
				LogW("lobby", "native join failed after host transfer; retrying in the same lobby");
			return r;
		}
		g_s.connecting = false;
		g_autoJoin.active = false;
		g_autoJoin.selected = 0;
		g_s.classicPending = false;
		g_flow.backToMain = true;
		ModUiToast(why.find("versi") != std::string::npos ? why : "Couldn't join the host's game. Try again from the list.");
		SteamLeaveLobby();
		if (!g_s.open) OpenMpMenu(false);
	}
	return r;
}

typedef int(__fastcall *PumpMessages_t)(void *winos);
PumpMessages_t g_origPumpMessages = nullptr;

// The game's loop peeks at the messages and updates again at once, never waiting: in the menus it spun a whole core for nothing.
// Outside a game it now waits for a message (input, a repaint, a timer) or a few milliseconds before each turn of the loop. In a game it
// spun the same, thousands of turns a second of which a few did something: after a turn that did nothing (no turn of the match, done in
// less than kIdleTurnMs) it waits a millisecond at most, or until a message comes. What the match does hangs from its clock and not from
// how many times the loop goes round, and while it has turns to catch up with it never waits.
const DWORD kMenuWaitMs = 4;
const double kIdleTurnMs = 1.0;
const LONGLONG kGameWait100ns = 10000;

void WaitInGame()
{
	static unsigned turns = 0;
	static LARGE_INTEGER left = {};
	static const double freq = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return static_cast<double>(f.QuadPart);
	}();
	// High resolution (CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, Windows 10 1803 on): Windows 11 drops timeBeginPeriod for a hidden window.
	static const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x2, TIMER_ALL_ACCESS);
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	const unsigned played = OrderDelayTurns();
	const bool idle = played == turns && left.QuadPart && static_cast<double>(now.QuadPart - left.QuadPart) * 1000.0 / freq < kIdleTurnMs;
	turns = played;
	if (idle && !LoadCurtainUp()) {
		LARGE_INTEGER due;
		due.QuadPart = -kGameWait100ns;
		if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) MsgWaitForMultipleObjects(1, &timer, FALSE, 15, QS_ALLINPUT);
		else MsgWaitForMultipleObjects(0, nullptr, FALSE, 1, QS_ALLINPUT);
	}
	QueryPerformanceCounter(&left);
}

int __fastcall HookPumpMessages(void *winos)
{
	if (g_flow.inJoin && g_flow.joinAbort) return 0;
	if (!g_flow.inJoin) {
		if (*reinterpret_cast<void **>(addr::kGame) == nullptr) MsgWaitForMultipleObjects(0, nullptr, FALSE, kMenuWaitMs, QS_ALLINPUT);
		else WaitInGame();
	}
	return g_origPumpMessages(winos);
}

const int kIdReleaseLabel = 0x1022;
const char kGameReleaseText[] = "Release 1.0";
const unsigned kFlagVisible = 0x2;

typedef int(__fastcall *MainMenuOnShow_t)(void *dlg);
typedef void(__fastcall *GetTextA_t)(void *text, void *edx, char *buf, int size);
typedef void(__fastcall *ModifyFlags_t)(void *wnd, void *edx, unsigned set, unsigned clear, int invalidate);
MainMenuOnShow_t g_origMainMenuOnShow = nullptr;

void HideGameReleaseLabel(void *dlg)
{
	void **vt = *reinterpret_cast<void ***>(dlg);
	void *label = reinterpret_cast<GetChild_t>(vt[0x7c / 4])(dlg, nullptr, kIdReleaseLabel, *reinterpret_cast<const char **>(addr::kClassNameCUITextW));
	if (!label) return;
	char text[64] = {};
	reinterpret_cast<GetTextA_t>(addr::kTextGetTextA)(label, nullptr, text, sizeof(text) - 1);
	if (strcmp(text, kGameReleaseText) != 0) return;
	reinterpret_cast<ModifyFlags_t>(addr::kModifyFlags)(label, nullptr, 0, kFlagVisible, 1);
}

int __fastcall HookMainMenuOnShow(void *dlg)
{
	const int r = g_origMainMenuOnShow(dlg);
	// Known from its first showing, not its first message: after a game the menu is shown with no click yet, and the cup page that
	// follows a cup game opens over it (StepAfterGame) only once the mod knows it.
	g_mainMenu = dlg;
	HideGameReleaseLabel(dlg);
	MainMenuUiShown(dlg);
	return r;
}

typedef void(__fastcall *MainMenuDtor_t)(void *dlg);
MainMenuDtor_t g_origMainMenuDtor = nullptr;

void __fastcall HookMainMenuDtor(void *dlg)
{
	if (dlg == g_mainMenu) g_mainMenu = nullptr;
	MainMenuUiDestroyed(dlg);
	g_origMainMenuDtor(dlg);
}

void InstallMpUi(bool knownExe)
{
	if (!knownExe) return;
	StartRoomCountdown();
	void *target = reinterpret_cast<void *>(addr::kMainMenuOnMessage);
	if (HookCreate(target, reinterpret_cast<void *>(&HookMainMenuOnMessage), reinterpret_cast<void **>(&g_origMainMenu)) ==
			MH_OK &&
		HookEnable(target) == MH_OK) {
		LogI("lobby", "new menu ready");
	}
	void *update = reinterpret_cast<void *>(addr::kLobbyUpdate);
	if (HookCreate(update, reinterpret_cast<void *>(&HookLobbyUpdate), reinterpret_cast<void **>(&g_origLobbyUpdate)) != MH_OK ||
		HookEnable(update) != MH_OK) {
		LogE("lobby", "could not hook the classic list (automatic join disabled)");
	}
	// The game asked whether the chat of GameSpy, long gone, could change a name with spaces or accents, and the question stopped the
	// entry to the room.
	const uint8_t asks[] = {0x8b, 0x81, 0x1c, 0x01, 0x00, 0x00, 0xc3}, never[] = {0x33, 0xc0, 0xc3, 0x90, 0x90, 0x90, 0xc3};
	if (!PatchCode(addr::kOnlineNickChanged, asks, never, sizeof(never))) LogE("lobby", "the question about the player's name stays");
	void *modal = reinterpret_cast<void *>(addr::kShowModalMenu);
	if (HookCreate(modal, reinterpret_cast<void *>(&HookShowModalMenu), reinterpret_cast<void **>(&g_origShowModal)) == MH_OK) {
		HookEnable(modal);
	}
	void *pump = reinterpret_cast<void *>(addr::kPumpMessages);
	if (HookCreate(pump, reinterpret_cast<void *>(&HookPumpMessages), reinterpret_cast<void **>(&g_origPumpMessages)) == MH_OK) {
		HookEnable(pump);
	}
	void *join = reinterpret_cast<void *>(addr::kJoinGameByIP);
	if (HookCreate(join, reinterpret_cast<void *>(&HookJoinGameByIP), reinterpret_cast<void **>(&g_origJoinByIP)) == MH_OK) {
		HookEnable(join);
	}
	void *mmShow = reinterpret_cast<void *>(addr::kMainMenuOnShow);
	if (HookCreate(mmShow, reinterpret_cast<void *>(&HookMainMenuOnShow), reinterpret_cast<void **>(&g_origMainMenuOnShow)) == MH_OK) {
		HookEnable(mmShow);
	}
	void *mmDtor = reinterpret_cast<void *>(addr::kMainMenuDtor);
	if (HookCreate(mmDtor, reinterpret_cast<void *>(&HookMainMenuDtor), reinterpret_cast<void **>(&g_origMainMenuDtor)) == MH_OK) {
		HookEnable(mmDtor);
	}
	void *xmlExists = reinterpret_cast<void *>(addr::kUpdateXmlExists);
	if (HookCreate(xmlExists, reinterpret_cast<void *>(&HookUpdateXmlExists), reinterpret_cast<void **>(&g_origUpdateXmlExists)) == MH_OK) {
		HookEnable(xmlExists);
	}
	void *newUpdate = reinterpret_cast<void *>(addr::kIsNewUpdateAvailable);
	if (HookCreate(newUpdate, reinterpret_cast<void *>(&HookIsNewUpdateAvailable), reinterpret_cast<void **>(&g_origIsNewUpdate)) == MH_OK) {
		HookEnable(newUpdate);
	}
	void *gameMenu = reinterpret_cast<void *>(addr::kGameMenuOnMessage);
	if (HookCreate(gameMenu, reinterpret_cast<void *>(&HookGameMenuMsg), reinterpret_cast<void **>(&g_origGameMenuMsg)) == MH_OK) {
		HookEnable(gameMenu);
	}
}
