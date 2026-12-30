// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include "app/overlay.h"
#include "core/config.h"
#include "core/guard.h"
#include "core/log.h"
#include "game/allycolors.h"
#include "game/autosave.h"
#include "game/cheats.h"
#include "game/controls.h"
#include "game/loadcurtain.h"
#include "game/playerpov_capture.h"
#include "game/worldzoom.h"
#include "game/zoomview.h"
#include "hooks/audio.h"
#include "hooks/displaymode.h"
#include "hooks/tweaks.h"
#include "net/leagueclient.h"
#include "net/rejoin.h"
#include "net/spectator.h"
#include "ui/battlesui.h"
#include "ui/chatui.h"
#include "ui/controlsui.h"
#include "ui/creditsui.h"
#include "ui/helpui.h"
#include "ui/objectivesui.h"
#include "ui/modui.h"
#include "ui/conquestui.h"
#include "ui/diplomacyui.h"
#include "ui/mpui.h"
#include "ui/gamemenuui.h"
#include "ui/gamepage.h"
#include "ui/leaguedropui.h"
#include "ui/leaguesearchui.h"
#include "ui/mainmenuui.h"
#include "ui/optionsui.h"
#include "ui/profileui.h"
#include "ui/savesui.h"
#include "ui/support.h"
#include "ui/updateui.h"

namespace {

bool g_closing = false;
bool g_uiCapture = false;

// The multiplayer screens can stand while the game sends no frames; the league's polls (queue, match, cups, link)
// would stop with them and the server would drop the player from the queue.
void RunGameQueue()
{
	MpUiWakeHandled();
	Guard("game queue", [] {
		AutosaveQuitIfReady();
		TweaksResolutionTick();
		MpUiGameThreadTick();
		GameMenuUiSyncStatisticsControls();
		ProfileUiGameTick();
		GamePageGameTick();
		MainMenuUiGameTick();
		RejoinMenuTick();
		SpectatorGameThreadTick();
		LeagueGameThreadTick();
	});
}

bool InterfaceTakes(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	// WindowFromPoint asks the game's own window with this message, at once and inside whoever called it: a screen that looks up the cursor
	// with its lock taken (the view sent to the spectators) would find that lock taken by itself. No screen answers it.
	if (msg == WM_NCHITTEST) return false;
	bool uiHandled = false;
	Guard("interface message", [&] {
		uiHandled = LeagueSearchUiHandleMessage(msg, wp, lp) || ChatUiHandleMessage(msg, wp, lp) || UpdateUiHandleMessage(msg, wp, lp) || ControlsUiHandleMessage(msg, wp, lp) || SupportHandleMessage(msg, wp, lp) || HelpUiHandleMessage(msg, wp, lp) || ObjectivesUiHandleMessage(msg, wp, lp) ||
			GameMenuUiHandleMessage(msg, wp, lp) || LeagueDropUiHandleMessage(msg, wp, lp) || DiplomacyUiHandleMessage(msg, wp, lp) || OptionsUiHandleMessage(msg, wp, lp) || ConquestUiHandleMessage(msg, wp, lp) || GamePageHandleMessage(msg, wp, lp) || ProfileUiHandleMessage(msg, wp, lp) || BattlesUiHandleMessage(msg, wp, lp) || CreditsUiHandleMessage(msg, wp, lp) || ModUiHandleCornerMessage(msg, wp, lp) || MainMenuUiHandleMessage(msg, wp, lp) || SavesUiHandleMessage(msg, wp, lp) || ModUiHandleMessage(msg, wp, lp) || MpUiHandleMessage(msg, wp, lp);
	});
	// A press taken by a screen keeps the mouse until it is let go, so a scroll bar's thumb follows it out of the window too.
	if (msg == WM_LBUTTONUP && g_uiCapture) {
		g_uiCapture = false;
		if (GetCapture() == hwnd) ReleaseCapture();
	}
	else if (uiHandled && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) && !GetCapture()) {
		SetCapture(hwnd);
		g_uiCapture = true;
	}
	return uiHandled;
}

bool GameInputTakes(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT &result)
{
	result = 0;
	if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) {
		bool bigMapHandled = false, worldHandled = false;
		Guard("big map", [&] { bigMapHandled = ZoomViewHandleMouse(hwnd, msg, wp, lp); });
		if (bigMapHandled) return true;
		Guard("continuous zoom", [&] { worldHandled = WorldZoomHandleMouse(hwnd, msg, wp, lp); });
		if (worldHandled) return true;
	}
	if (SpectatorHandleKey(msg, static_cast<unsigned>(wp), static_cast<long>(lp))) return true;
	if (CheatsHandleKey(msg, static_cast<unsigned>(wp), static_cast<long>(lp))) return true;
	if (AllyColorsHandleKey(msg, static_cast<unsigned>(wp), static_cast<long>(lp))) return true;
	if (WorldZoomHandleKey(msg, wp, lp)) return true;
	if (OverlayHandleKey(msg, wp, lp)) return true;
	unsigned vk;
	bool down;
	if (ControlsMouseButton(msg, static_cast<unsigned>(wp), vk, down)) {
		// The whole way of a key, as the shortcuts of the mod are looked for along it.
		SendMessageW(hwnd, down ? WM_KEYDOWN : WM_KEYUP, vk, down ? 1 : 0xC0000001);
		result = msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_XBUTTONDBLCLK ? TRUE : 0;
		return true;
	}
	return ControlsEatChar(msg, static_cast<unsigned>(wp), (lp & (1 << 30)) != 0);
}

bool DisplayMessageTakes(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == WM_SIZE && DisplayIsWindowed()) {
		InvalidateRect(hwnd, nullptr, FALSE);
	}
	if (msg == WM_SYSKEYDOWN && wp == VK_RETURN && (lp & (1 << 29)) && !(lp & (1 << 30))) {
		Config &c = MutableConfig();
		c.windowed = !c.windowed;
		SaveConfig();
		LogI("display", "Alt+Enter: %s", c.windowed ? "windowed mode" : "full screen");
		DisplayApplySettings(true);
		TweaksModeSwitched();
		return true;
	}
	// Alt alone would open the window's own menu, and the game would wait for it.
	if (msg == WM_SYSCOMMAND && (wp & 0xfff0) == SC_KEYMENU && lp == 0) return true;
	return msg == WM_SYSCHAR && wp == VK_RETURN;
}

void NoteWindowState(UINT msg, WPARAM wp)
{
	if (msg == WM_ACTIVATEAPP) LogI("display", "window %s", wp ? "returns to the foreground" : "goes to the background");
	if (msg == WM_ACTIVATEAPP && GetConfig().muteInBackground && !g_closing) {
		AudioSetBackgroundMute(wp == FALSE);
	}
	if (msg == WM_ACTIVATEAPP && !g_closing) Guard("background pause", [&] { TweaksWindowActive(wp != FALSE); });
	if (msg == WM_CLOSE || msg == WM_DESTROY || (msg == WM_SYSCOMMAND && (wp & 0xfff0) == SC_CLOSE)) {
		if (!g_closing) {
			LogI("display", "window: closing (message 0x%x)", msg);
			// Out of the ranked queue before the game goes: nobody is matched with a player who left.
			LeagueQueueLeave();
		}
		g_closing = true;
		AudioSetBackgroundMute(false);
	}
}

// A window made bigger or smaller has the game take the new size, and taking it builds the match's view again: in a network game this
// computer alone did it, once with a fault halfway that lost a shared timer, and the game desynced. With other humans in the match the
// game keeps its size and the picture is scaled to the window; minimizing, and coming back to the same size, still reach it.
bool KeepMatchSize(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg != WM_SIZE || wp == SIZE_MINIMIZED || !TweaksOthersInMatch()) return false;
	int w = 0, h = 0;
	DisplayGetLogicalSize(hwnd, w, h);
	if (w <= 0 || h <= 0 || (LOWORD(lp) == w && HIWORD(lp) == h)) return false;
	static DWORD logged = 0;
	if (GetTickCount() - logged > 5000) {
		logged = GetTickCount();
		LogI("display", "window now %ux%u in a match with other players: the game stays at %dx%d and the picture is scaled", LOWORD(lp), HIWORD(lp), w, h);
	}
	InvalidateRect(hwnd, nullptr, FALSE);
	return true;
}

LRESULT GameWindowHandler(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == kMsgMpUiWake) {
		RunGameQueue();
		return 0;
	}
	MpUiSetGameWindow(hwnd);
	WorldZoomNoteAlt(msg, wp, lp);
	// A screen that waits for the player is not a loading one. The jumps of the spectator's bar take presses while they load.
	if ((msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_KEYDOWN) && LoadCurtainUp() && !SpectatorJumping()) LoadCurtainLift("the player acts");
	if ((msg == WM_ACTIVATEAPP && !wp) || msg == WM_KILLFOCUS || msg == WM_MOUSELEAVE || msg == WM_CANCELMODE ||
		(msg == WM_CAPTURECHANGED && lp && reinterpret_cast<HWND>(lp) != hwnd)) {
		PlayerPovHide();
		// Leaving the window is not losing the mouse: a press held out of it comes back with its release.
		if (msg != WM_MOUSELEAVE) Guard("continuous zoom", [] { WorldZoomButtonsLost(); });
	}
	if (OverlayHandleMouse(hwnd, msg, wp, lp) || InterfaceTakes(hwnd, msg, wp, lp)) {
		if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) PlayerPovHide();
		return 0;
	}
	if (msg >= WM_MOUSEMOVE && msg <= WM_RBUTTONDBLCLK) {
		PlayerPovMouse(msg, static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
	}
	LRESULT result = 0;
	if (GameInputTakes(hwnd, msg, wp, lp, result)) return result;
	if (DisplayMessageTakes(hwnd, msg, wp, lp)) return 0;
	NoteWindowState(msg, wp);
	if (KeepMatchSize(hwnd, msg, wp, lp)) return 0;
	return DisplayForwardMessage(hwnd, msg, wp, lp);
}

const bool g_registered = (DisplaySetWindowHandler(&GameWindowHandler), true);

}
