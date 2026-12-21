// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "game/roomhold.h"

#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cstdint>

#include "addr/engine.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamemenu.h"
#include "game/gameroom.h"

#pragma intrinsic(_ReturnAddress)

namespace {
// CVXUIMenuFrame::OnMessage switches the menu on 0x35430000 (posted by SwitchMenu); the second message is the mod's own, for the way
// back to the room. The frame keeps the menu on screen at +0x68.
const unsigned kMsgSwitchMenu = 0x35430000, kMsgBackToRoom = 0x35430052, kFlagVisible = 2, kMainMenuSize = 0x78;
const size_t kFrameMenu = 0x68;
// CVXUIMultiplayerGame::HostInternetGame reads these: the GameSpy manager it made, and whether the room is announced on the Internet.
const size_t kRoomOwnsGameSpy = 0x8194, kRoomInternet = 0x819c;
// The room's chat (CVXUIMPChat, made in its OnShow) is a window of the desktop of its own, not one of the room's: hidden with it.
const size_t kRoomChat = 0x8224;
// CWindow: its desktop; the desktop: the modal window on top.
const size_t kWindowDesktop = 0x08, kDesktopModal = 0x370;
const DWORD kPostedMs = 5000;
enum Want { kWantNone, kWantLeave, kWantBack };

typedef unsigned(__fastcall *FrameOnMessage_t)(void *frame, void *edx, int *msg);
typedef void(__fastcall *SwitchMenu_t)(void *frame, void *edx, void *menu);
typedef void(__fastcall *Finish_t)(void *frame, void *edx, int result);
typedef void *(__fastcall *FrameDelete_t)(void *frame, void *edx, unsigned flags);
typedef void(__cdecl *VoidFn_t)();
typedef void(__fastcall *ThisOnly_t)(void *self);
typedef void *(__cdecl *OperatorNew_t)(unsigned size);
typedef void *(__fastcall *MainMenuCtor_t)(void *menu, void *edx, int complete);
typedef void(__fastcall *ModifyFlags_t)(void *window, void *edx, unsigned set, unsigned clear, int invalidate);
typedef void(__fastcall *Invalidate_t)(void *window, void *edx, int rect, int erase);
typedef void(__fastcall *Delete_t)(void *self, void *edx, int flags);
typedef void(__fastcall *SetFocus_t)(void *desktop, void *edx, void *window);
typedef void(__fastcall *PostMessage_t)(void *self, void *edx, void *target, unsigned msg, int a, int b, int delay);
typedef int(__fastcall *IsKindOf_t)(void *obj, void *edx, const char *cls);

FrameOnMessage_t g_origOnMessage = nullptr;
SwitchMenu_t g_origSwitch = nullptr;
Finish_t g_origFinish = nullptr;
FrameDelete_t g_origFrameDelete = nullptr;
void (*g_onLeft)() = nullptr;
VoidFn_t g_origRefreshModals = nullptr;
bool g_installed = false;
std::atomic<int> g_want{kWantNone};
std::atomic<bool> g_heldFlag{false};

// Only the game thread touches these.
void *g_held = nullptr;
// The main menu posted to take the room's place, not on screen yet.
void *g_menuFor = nullptr;
DWORD g_menuAt = 0;
// A menu the room asked for by itself: the kept room closes as it comes, as the room on screen would.
void *g_closeWith = nullptr;
bool g_backPosted = false;
DWORD g_backAt = 0;
// Asked while a window of the game was over the menu: since when it waits for it to close.
DWORD g_backWaitFrom = 0;
// The room's own StartGame ended the menus: its game starts, the room is not left.
bool g_roomGame = false;
// The game's windows hidden with the room, shown again with it.
void *g_hiddenChat = nullptr, *g_hiddenOptions = nullptr;

template <class T> T VFunc(void *obj, size_t offset)
{
	return reinterpret_cast<T>((*reinterpret_cast<void ***>(obj))[offset / 4]);
}

char *Frame()
{
	return *reinterpret_cast<char **>(addr::kMenuFrame);
}

void **Current(void *frame)
{
	return reinterpret_cast<void **>(static_cast<char *>(frame) + kFrameMenu);
}

bool GameRunning()
{
	return *reinterpret_cast<void **>(addr::kGame) != nullptr;
}

void SetVisible(void *window, bool on)
{
	reinterpret_cast<ModifyFlags_t>(addr::kModifyFlags)(window, nullptr, on ? kFlagVisible : 0, on ? 0 : kFlagVisible, 1);
}

// The focus could stay in a text box of the hidden room, and ActivateMenuDialog leaves it there.
void Focus(void *window)
{
	void *root = *reinterpret_cast<void **>(addr::kUIRoot);
	if (root) VFunc<SetFocus_t>(root, 0x78)(root, nullptr, window);
}

void Destroy(void *menu)
{
	VFunc<Delete_t>(menu, 0)(menu, nullptr, 1);
}

void SetHeld(void *room)
{
	g_held = room;
	g_heldFlag = room != nullptr;
	if (!room) {
		g_hiddenChat = g_hiddenOptions = nullptr;
		g_backWaitFrom = 0;
	}
}

bool FromRoomCode(uintptr_t at)
{
	return at >= addr::kGetGameOptions && at < addr::kMpGameCtor;
}

void *HideIfShown(void *window)
{
	if (!window || !NativeWindowVisible(window)) return nullptr;
	SetVisible(window, false);
	return window;
}

// The room's chat and its options, when they are windows of their own: what the room showed besides itself.
void HideRoomWindows(void *room)
{
	void *chat = *reinterpret_cast<void **>(static_cast<char *>(room) + kRoomChat);
	void *options = *reinterpret_cast<void **>(addr::kGameOptionsDialog);
	g_hiddenChat = HideIfShown(chat);
	g_hiddenOptions = options != chat ? HideIfShown(options) : nullptr;
}

void ShowRoomWindows(void *room)
{
	if (g_hiddenChat && g_hiddenChat == *reinterpret_cast<void **>(static_cast<char *>(room) + kRoomChat)) SetVisible(g_hiddenChat, true);
	if (g_hiddenOptions && g_hiddenOptions == *reinterpret_cast<void **>(addr::kGameOptionsDialog)) SetVisible(g_hiddenOptions, true);
	g_hiddenChat = g_hiddenOptions = nullptr;
}

// A window of the game open over the menu on screen (Options, a message): the menu cannot be swapped from under it.
bool ModalOver(void *room, void *current)
{
	char *desktop = *reinterpret_cast<char **>(static_cast<char *>(room) + kWindowDesktop);
	void *modal = desktop ? *reinterpret_cast<void **>(desktop + kDesktopModal) : nullptr;
	return modal && modal != current;
}

bool IsKind(void *menu, uintptr_t nameAddr)
{
	__try {
		char *w = static_cast<char *>(menu);
		char *obj = w + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(w + 4) + 4);
		const char *cls = *reinterpret_cast<const char *const *>(nameAddr);
		return reinterpret_cast<IsKindOf_t>((*reinterpret_cast<void ***>(obj))[1])(obj, nullptr, cls) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The lobby or another room: the player is on their way into another game, and the kept room is left.
bool TakesRoomsPlace(void *menu)
{
	return IsKind(menu, addr::kClassNameCVXUIMultiplayerGame) || IsKind(menu, addr::kClassNameCVXUIMultiplayerLobby) ||
		IsKind(menu, addr::kClassNameCVXUIOBLobby);
}

// Before the frame shows what comes, as the frame destroys the room it had on screen.
void CloseHeld(const char *why)
{
	void *room = g_held;
	SetHeld(nullptr);
	LogI("room", "the room kept behind the menu closes: %s", why);
	Destroy(room);
}

// What CVXUIMenuFrame::OnMessage does for a switch, without ActivateMenuDialog: the room's .ini is not read again over its controls,
// and its OnShow does not run again (the mod's would empty its chat and reset its countdown). The menu that goes is repainted whole,
// as RepaintClosedMenusWhole has the game do.
void Restore(void *frame)
{
	void *room = g_held;
	void **current = Current(frame);
	void *old = *current;
	if (old && old != room) {
		VFunc<Invalidate_t>(old, 0x30)(old, nullptr, 0, 0);
		Destroy(old);
	}
	*current = room;
	SetVisible(room, true);
	ShowRoomWindows(room);
	SetHeld(nullptr);
	Focus(room);
	LogI("room", "back in the room");
}

unsigned __fastcall HookOnMessage(void *frame, void *edx, int *msg)
{
	const unsigned code = static_cast<unsigned>(msg[0x10 / 4]);
	if (code == kMsgBackToRoom) {
		g_backPosted = false;
		if (g_held) Restore(frame);
		return 0;
	}
	if (code != kMsgSwitchMenu) return g_origOnMessage(frame, edx, msg);
	void *next = reinterpret_cast<void *>(msg[0x14 / 4]);
	void **current = Current(frame);
	if (next && next == g_menuFor) {
		g_menuFor = nullptr;
		void *room = GameRoomDialog();
		if (!room || *current != room || g_held) {
			LogW("room", "the room was gone before the main menu came: that menu is dropped");
			Destroy(next);
			return 0;
		}
		// Without a menu on screen the frame destroys none and shows the main menu.
		*current = nullptr;
		const unsigned r = g_origOnMessage(frame, edx, msg);
		SetVisible(room, false);
		SetHeld(room);
		HideRoomWindows(room);
		Focus(next);
		const char *r8 = static_cast<const char *>(room);
		LogI("room", "kept behind the main menu (GameSpy %s, own %d, Internet %d)", *reinterpret_cast<void **>(addr::kGameSpyManager) ? "on" : "off",
			*reinterpret_cast<const int *>(r8 + kRoomOwnsGameSpy), *reinterpret_cast<const int *>(r8 + kRoomInternet));
		return r;
	}
	if (next && next == g_closeWith) {
		g_closeWith = nullptr;
		if (g_held) CloseHeld("the room left by itself");
	}
	// The multiplayer screens refuse another room while one is kept: this is a room of one's own (Single player) or the lobby, from the
	// menus. The room is left, as for a game.
	else if (g_held && next && next != g_held && TakesRoomsPlace(next)) {
		if (g_onLeft) g_onLeft();
		CloseHeld("the lobby or another room opens");
	}
	return g_origOnMessage(frame, edx, msg);
}

// The room's own code (a kick or a cancelled game in OnDisconnected, a start refused in StartGame, its Leave in OnMessage, GameSpy
// failing in HostInternetGame) switches the menu from inside CVXUIMultiplayerGame.
void __fastcall HookSwitchMenu(void *frame, void *edx, void *menu)
{
	const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress());
	if ((g_held || g_menuFor) && menu && FromRoomCode(from)) {
		g_closeWith = menu;
		LogI("room", "the room kept behind the menu asks for another screen by itself");
	}
	g_origSwitch(frame, edx, menu);
}

// The menus end for a game: the room's own (StartGame), or one the player started from the menus.
void __fastcall HookFinish(void *frame, void *edx, int result)
{
	if (g_held && FromRoomCode(reinterpret_cast<uintptr_t>(_ReturnAddress()))) {
		g_roomGame = true;
		LogI("room", "the game of the room kept behind the menu starts");
	}
	g_origFinish(frame, edx, result);
}

// RunMainMenuLoop destroys the frame once the menus end, and the kept room with it, among its windows. Unless it is the room's own game
// that starts, the room is left first, as its Leave would, so the others and Steam see the player go.
void *__fastcall HookFrameDelete(void *frame, void *edx, unsigned flags)
{
	if (frame != Frame()) return g_origFrameDelete(frame, edx, flags);
	if (g_held && !g_roomGame) {
		LogI("room", "the menus close for something else (a game, the editor, quitting): the room kept behind them is left");
		if (g_onLeft) g_onLeft();
	}
	SetHeld(nullptr);
	g_roomGame = false;
	g_menuFor = g_closeWith = nullptr;
	g_backPosted = false;
	return g_origFrameDelete(frame, edx, flags);
}

// Where RunMainMenuLoop calls HostInternetGame for the room on screen, once a turn: the kept room is served the same.
void __cdecl HookRefreshModals()
{
	g_origRefreshModals();
	if (g_held && g_held == GameRoomDialog() && !GameRunning()) reinterpret_cast<ThisOnly_t>(addr::kMpGameHostInternet)(g_held);
}

void Leave(void *room)
{
	char *frame = Frame();
	if (!frame || !room || g_held || g_menuFor || GameRunning()) return;
	if (*Current(frame) != room) {
		LogW("room", "to the main menu: the room is not the screen on show, nothing done");
		return;
	}
	void *mem = reinterpret_cast<OperatorNew_t>(addr::kOperatorNew)(kMainMenuSize);
	if (!mem) return;
	g_menuFor = reinterpret_cast<MainMenuCtor_t>(addr::kMainMenuCtor)(mem, nullptr, 1);
	g_menuAt = GetTickCount();
	reinterpret_cast<SwitchMenu_t>(addr::kMenuSwitchMenu)(frame, nullptr, g_menuFor);
	LogI("room", "to the main menu, the room kept");
}

void Back()
{
	char *frame = Frame();
	if (!frame || g_backPosted) return;
	if (!g_held) {
		// Asked before the main menu came: once it has.
		if (g_menuFor) g_want = kWantBack;
		return;
	}
	// A window of the game over the menu (Options, Load game) closes first, as the screens of the mod over it are asked to: the menu under
	// it cannot go from under it. One that stays keeps the player where they are.
	const DWORD now = GetTickCount();
	if (ModalOver(g_held, *Current(frame))) {
		if (!g_backWaitFrom) g_backWaitFrom = now;
		if (now - g_backWaitFrom < kPostedMs) g_want = kWantBack;
		else {
			g_backWaitFrom = 0;
			LogW("room", "a window of the game stays over the menu: not back to the room");
		}
		return;
	}
	g_backWaitFrom = 0;
	g_backPosted = true;
	g_backAt = now;
	reinterpret_cast<PostMessage_t>(addr::kWindowPostMessage)(frame, nullptr, frame, kMsgBackToRoom, 0, 0, 0);
	LogI("room", "back to the room asked");
}
}

void RoomHoldInstall(bool knownExe)
{
	if (!knownExe) return;
	g_installed = HookFunction(addr::kMenuFrameOnMessage, &HookOnMessage, &g_origOnMessage) &&
		HookFunction(addr::kMenuSwitchMenu, &HookSwitchMenu, &g_origSwitch) &&
		HookFunction(addr::kRefreshModalMenus, &HookRefreshModals, &g_origRefreshModals) &&
		HookFunction(addr::kMenuFinish, &HookFinish, &g_origFinish) && HookFunction(addr::kMenuFrameDelete, &HookFrameDelete, &g_origFrameDelete);
	LogAt(g_installed ? kLogInfo : kLogError, "room", "the room kept behind the main menu: %s", g_installed ? "ready" : "could NOT hook");
}

void RoomHoldTick()
{
	if (!g_installed) return;
	void *room = GameRoomDialog();
	if (g_held && room != g_held) {
		LogI("room", "the room kept behind the menu is gone");
		SetHeld(nullptr);
	}
	// A game started, or a posted message never came (the frame went with it): what was waiting for it is forgotten.
	const DWORD now = GetTickCount();
	if (g_menuFor && (GameRunning() || now - g_menuAt > kPostedMs)) g_menuFor = nullptr;
	if (g_backPosted && (GameRunning() || now - g_backAt > kPostedMs)) g_backPosted = false;
	if (!g_held && !g_menuFor) g_closeWith = nullptr;
	switch (g_want.exchange(kWantNone)) {
	case kWantLeave: Leave(room); break;
	case kWantBack: Back(); break;
	default: break;
	}
}

void RoomHoldLeave()
{
	g_want = kWantLeave;
}

void RoomHoldReturn()
{
	g_want = kWantBack;
}

bool RoomHeld()
{
	return g_heldFlag;
}

void RoomHoldSetLeftHandler(void (*onLeft)())
{
	g_onLeft = onLeft;
}
