// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/gamemenuui.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/log.h"
#include "game/gamemenu.h"
#include "game/gamestats.h"
#include "game/options.h"
#include "net/matchseats.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/fullscreen.h"
#include "ui/gamemenuui_view.h"
#include "ui/modui.h"
#include "ui/mpui.h"
#include "ui/playername.h"
#include "ui/savesui.h"
#include "ui/tableview.h"
#include "ui/widgets.h"

using namespace ui;
using namespace gamemenuui;

namespace {

const int kNativeLoad = 0x1001, kNativeYes = 0x1002, kNativeNo = 0x1003, kNativeBack = 0x1007, kNativeQuit = 0x1006, kNativeQuitReplay = 0x100b;
const int kTitleId = 0x1007f, kEndMessageId = 0x1009, kRatingIds[] = {0x100c, 0x100d};
const DWORD kReadEveryMs = 120;

struct RowSpec {
	int id;
	const char *label;
	bool strong, startsGroup;
	const char *shortLabel = nullptr;
};

const RowSpec kMenuRows[] = {
	{kNativeBack, "Back to game", true, false},
	{0x1001, "Load game", false, false},
	{0x1002, "Save game", false, false},
	{0x1003, "Options", false, false},
	{0x1004, "Restart", false, true},
	{0x1005, "Surrender", false, false},
	{kNativeQuit, "Quit", false, false},
};

const RowSpec kEndRows[] = {
	{kNativeBack, "Continue", true, false},
	{0x1005, "Statistics", false, false},
	{0x1001, "Load game", false, false, "Load"},
	{0x1002, "Save game", false, false, "Save"},
	{0x1003, "Options", false, false},
	{0x1004, "Restart", false, true},
	{kNativeQuit, "Quit", false, false},
	{kNativeQuitReplay, "Quit", false, false},
};

enum Screen { kScreenNone, kScreenMenu, kScreenEnd, kScreenStats, kScreenConfirm };

struct State {
	Screen screen = kScreenNone;
	void *dlg = nullptr;
	View view;
	std::vector<Hit> hits;
	bool mouseDown = false;
	bool statsShown = false;
	DWORD lastRead = 0;
	// Where the window was painted, for what is measured in its own units.
	int left = 0;
	float scale = 1;

	int InWindow(int x) const { return static_cast<int>((x - left) / scale); }
};

std::mutex g_lock;
State g_s;
Canvas g_canvas;
bool g_swallowUp = false, g_escArmed = false, g_enterArmed = false;

// The mod's own screens and the room handle what the game asks behind them.
bool OtherScreenOwnsInput() { return ModUiIsOpen() || MpUiNeedsDraw(); }

template <size_t N>
std::vector<Row> ReadRows(void *dlg, const RowSpec (&specs)[N], bool onlyVisible)
{
	std::vector<Row> rows;
	for (const RowSpec &spec : specs) {
		const NativeButtonState state = NativeButton(dlg, spec.id);
		if (!state.exists || (onlyVisible && !state.visible)) continue;
		Row row;
		row.id = spec.id;
		row.label = spec.label;
		if (spec.shortLabel) row.shortLabel = spec.shortLabel;
		row.enabled = state.enabled;
		row.strong = spec.strong;
		row.startsGroup = spec.startsGroup;
		rows.push_back(row);
	}
	return rows;
}

// A screen with no buttons would leave the player with nothing to press: the game's own takes over.
Screen CurrentScreen(void *&dlg)
{
	dlg = nullptr;
	if (OtherScreenOwnsInput()) return kScreenNone;
	dlg = ConfirmOpen();
	if (dlg) return kScreenConfirm;
	if (OptionsDialogOpen() || SavesUiNeedsDraw()) return kScreenNone;
	dlg = StatisticsOpen();
	if (dlg) return NativeButton(dlg, kStatsClose).exists ? kScreenStats : kScreenNone;
	dlg = EndMenuVisible();
	if (dlg) return ReadRows(dlg, kEndRows, true).empty() ? kScreenNone : kScreenEnd;
	dlg = GameMenuVisible();
	if (dlg) return ReadRows(dlg, kMenuRows, false).empty() ? kScreenNone : kScreenMenu;
	return kScreenNone;
}

// Whose each seat is, noted as the game goes: at its end some have left the room.
std::map<int, uint64_t> g_seats;
void SeatsTick()
{
	constexpr DWORD kEveryMs = 2000;
	static DWORD readAt = 0;
	const DWORD now = GetTickCount();
	if (now - readAt < kEveryMs) return;
	readAt = now;
	g_seats.clear();
	std::vector<uint64_t> known;
	const std::array<uint64_t, 8> ids = MatchSeatIdsSeen();
	for (size_t i = 0; i < ids.size(); i++) {
		if (!ids[i]) continue;
		g_seats[static_cast<int>(i)] = ids[i];
		known.push_back(ids[i]);
	}
	if (!known.empty()) PatronsWatch(known);
}

void ReadStatistics(void *dlg, View &v)
{
	const int count = std::max(0, std::min(8, StatisticsPlayerCount(dlg)));
	for (int row = 0; row < count; row++) v.statsPlayers.push_back(StatisticsPlayerIndex(dlg, row));
	v.statsData = GameStatsSnapshot();
	v.ids = g_seats;
}

void ReadEndMenu(void *dlg, View &v)
{
	v.title = NativeText(dlg, kTitleId);
	if (v.title.empty()) v.title = "MENU";
	v.titleSpacing = 1;
	v.statsData = GameStatsSnapshot();
	v.ids = g_seats;
	v.rows = ReadRows(dlg, kEndRows, true);
	if (GameHasSeveralHumans()) {
		for (Row &row : v.rows) {
			if (row.id == kNativeLoad) row.enabled = false;
		}
	}
	const std::string message = NativeText(dlg, kEndMessageId);
	if (!message.empty()) v.notes.push_back(message);
	for (int id : kRatingIds) {
		const std::string rating = NativeText(dlg, id);
		if (!rating.empty()) v.notes.push_back(rating);
	}
}

int HitAt(const State &st, POINT at, int &arg, RECT *rect = nullptr)
{
	const Hit *hit = TopHitAt(st.hits, at);
	if (!hit) return kActNone;
	arg = hit->arg;
	if (rect) *rect = hit->r;
	return hit->action;
}

int EscapeButton(Screen screen, void *dlg)
{
	switch (screen) {
	case kScreenConfirm: return kNativeNo;
	case kScreenStats: return kStatsClose;
	case kScreenEnd: return NativeButton(dlg, kNativeBack).visible ? kNativeBack : 0;
	default: return kNativeBack;
	}
}

}

void GameMenuUiGameTick(bool rendererAvailable)
{
	GameStatsTick();
	SeatsTick();
	void *dlg = nullptr;
	Screen screen = CurrentScreen(dlg);
	if (!rendererAvailable && screen == kScreenStats) {
		dlg = nullptr;
		screen = kScreenNone;
	}
	bool opened = false, covered = false, refresh = false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const bool changed = screen != g_s.screen || dlg != g_s.dlg;
		covered = !changed && screen == kScreenStats && !g_s.hits.empty();
		refresh = changed || GetTickCount() - g_s.lastRead >= kReadEveryMs;
		if (changed) {
			LogD("ui", "game menu screen: %d -> %d", static_cast<int>(g_s.screen), static_cast<int>(screen));
			g_s.hits.clear();
			g_s.mouseDown = false;
			g_s.statsShown = false;
			opened = screen == kScreenStats || screen == kScreenEnd;
		}
	}
	SetCoveredStatistics(covered ? dlg : nullptr);
	if (rendererAvailable && (screen == kScreenMenu || screen == kScreenConfirm || screen == kScreenEnd)) HideNativeDialog(dlg, screen == kScreenEnd);
	if (!refresh) return;
	if (opened) GameStatsSampleNow();
	View fresh;
	if (screen == kScreenMenu) fresh.rows = ReadRows(dlg, kMenuRows, false);
	else if (screen == kScreenEnd) ReadEndMenu(dlg, fresh);
	else if (screen == kScreenConfirm) fresh.question = ConfirmText();
	else if (screen == kScreenStats) ReadStatistics(dlg, fresh);
	std::lock_guard<std::mutex> lock(g_lock);
	fresh.mouseX = g_s.view.mouseX;
	fresh.mouseY = g_s.view.mouseY;
	fresh.stats = opened ? StatsFilters() : g_s.view.stats;
	g_s.screen = screen;
	g_s.dlg = dlg;
	g_s.view = std::move(fresh);
	g_s.lastRead = GetTickCount();
}

bool GameMenuUiNeedsDraw()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_s.screen != kScreenNone;
}

bool GameMenuUiShowsBoard()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_s.screen == kScreenStats || (g_s.screen == kScreenEnd && HasBoard(g_s.view));
}

void GameMenuUiSyncStatisticsControls()
{
	void *ready = nullptr;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_s.screen == kScreenStats && !g_s.hits.empty()) ready = g_s.dlg;
	}
	if (ready) {
		void *live = nullptr;
		if (CurrentScreen(live) != kScreenStats || live != ready) ready = nullptr;
	}
	SetCoveredStatistics(ready);
}

void GameMenuUiDraw(uint32_t *buf, int w, int h, void *coveredStats, const RECT *cleared)
{
	Screen screen = kScreenNone;
	void *dlg = nullptr;
	View view;
	std::vector<Hit> previous;
	bool mouseDown = false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		screen = g_s.screen;
		dlg = g_s.dlg;
		view = g_s.view;
		previous = g_s.hits;
		mouseDown = g_s.mouseDown;
	}
	if (screen == kScreenNone) return;
	const bool board = screen == kScreenEnd && HasBoard(view), whole = board || screen == kScreenStats;
	const int designW = screen == kScreenConfirm ? kConfirmW : screen == kScreenStats ? kStatsW : board ? kBoardW : kMenuW;
	const int designH = screen == kScreenConfirm ? kConfirmH : screen == kScreenStats ? kStatsH : board ? BoardHeight(view) : MenuHeight(view);
	PanelRender r(g_canvas, buf, w, h);
	const bool began = whole ? BeginWindow(r, designW, designH, 0, BoardScale(w, h, designW, designH), false) : BeginWindow(r, designW, designH, 16);
	if (!began) {
		std::lock_guard<std::mutex> lock(g_lock);
		if (screen == kScreenStats && g_s.dlg == dlg && !g_s.hits.empty()) {
			g_s.hits.clear();
			g_s.statsShown = false;
			MpUiWakeGameThread();
		}
		return;
	}
	const auto paint = [&](PanelRender &to) {
		to.Press(previous, mouseDown, {view.mouseX, view.mouseY});
		if (screen == kScreenConfirm) PaintConfirm(to.p, view);
		else if (screen == kScreenStats) PaintStatistics(to.p, view);
		else if (board) PaintEndBoard(to.p, view);
		else PaintMenu(to.p, view);
		if (whole) PaintPlayerNameTips(to.p, designW, designH);
	};
	paint(r);
	// Only blend over a game frame captured after the native statistics controls were hidden.
	const bool present = screen != kScreenStats || coveredStats == dlg;
	const StatsFilters &f = view.stats;
	const uint32_t shape = static_cast<uint32_t>(screen) | static_cast<uint32_t>(f.view) << 4 | static_cast<uint32_t>(f.metric) << 8 | (f.teams ? 1u << 12 : 0u) |
		(f.sortAscending ? 1u << 13 : 0u) | (f.hidden << 16 ^ TableSerial() << 20);
	if (present && whole && cleared) EndWindowThrough(r, *cleared, shape, paint);
	else if (present) r.End();
	if (whole) TablePainted(kTableBoard);
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_s.screen == screen && g_s.dlg == dlg) {
		if (screen == kScreenStats && g_s.hits.empty() && !r.hits.empty()) MpUiWakeGameThread();
		g_s.hits = std::move(r.hits);
		g_s.left = r.ox;
		g_s.scale = r.s;
		g_s.statsShown = screen == kScreenStats && present;
	}
}

bool GameMenuUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
	// The click that closes a screen must not reach the map when the button comes up.
	if (msg == WM_LBUTTONUP && g_swallowUp) {
		g_swallowUp = false;
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.mouseDown = false;
		if (TableHeld()) TableUp();
		StatsViewRelease(g_s.view.stats, g_s.view.statsData.get(), g_s.view.statsPlayers, static_cast<short>(LOWORD(lp)));
		return true;
	}
	// A release another screen took leaves the flag up: it must not eat the release of a later click.
	if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) g_swallowUp = false;
	void *dlg = nullptr;
	const Screen screen = CurrentScreen(dlg);
	if (screen == kScreenStats) {
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_s.dlg != dlg || !g_s.statsShown) return false;
	}
	if (screen == kScreenNone) {
		// The screen went away with the key still down: its release is not for the game, which opens its menu on it.
		if (msg == WM_KEYUP && ((wp == VK_ESCAPE && g_escArmed) || (wp == VK_RETURN && g_enterArmed))) {
			g_escArmed = g_enterArmed = false;
			return true;
		}
		return false;
	}
	const POINT at = {static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
	int clickId = 0;
	bool consumed = true;
	switch (msg) {
	case WM_MOUSEMOVE: {
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.view.mouseX = at.x;
		g_s.view.mouseY = at.y;
		if (TableHeld()) TableMoved(g_s.InWindow(at.x));
		consumed = false;
		break;
	}
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_s.screen != screen) break;
		g_s.mouseDown = true;
		g_swallowUp = true;
		int arg = 0;
		RECT rect = {};
		const int action = HitAt(g_s, at, arg, &rect);
		if (action == kActButton) clickId = arg;
		else if (action == kActYes) clickId = kNativeYes;
		else if (action == kActNo) clickId = kNativeNo;
		else if (action == kActSteam) {
			const auto id = g_s.view.ids.find(arg);
			if (id != g_s.view.ids.end()) SteamOpenProfile(id->second);
		}
		else if (action == kActTable) TableDown(arg, g_s.InWindow(at.x), msg == WM_LBUTTONDBLCLK);
		else if (action == kActStats) StatsViewPress(g_s.view.stats, arg, rect, at.x);
		break;
	}
	case WM_RBUTTONDOWN: {
		std::lock_guard<std::mutex> lock(g_lock);
		if (screen == kScreenStats) g_s.view.stats.chart.zoom = ChartSpan();
		break;
	}
	case WM_KEYDOWN:
		if (wp == VK_ESCAPE) g_escArmed = true;
		else if (wp == VK_RETURN) g_enterArmed = true;
		break;
	// On the release, as the game does: closing on the press would leave it the release, and it would open its menu again.
	case WM_KEYUP:
		if (wp == VK_ESCAPE && g_escArmed) {
			g_escArmed = false;
			clickId = EscapeButton(screen, dlg);
		}
		else if (wp == VK_RETURN && g_enterArmed) {
			g_enterArmed = false;
			if (screen == kScreenConfirm) clickId = kNativeYes;
		}
		break;
	case WM_CHAR:
		break;
	default:
		consumed = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
		break;
	}
	// The game's dialog can close itself and call back into the mod: no lock here.
	if (screen == kScreenStats && clickId == kStatsClose) SetCoveredStatistics(nullptr);
	if (clickId == kNativeLoad && screen == kScreenEnd) EndMenuLoadGame(dlg);
	else if (clickId) NativeButtonClick(dlg, clickId);
	// The game closed the end menu to open the statistics, and this is the way back to it.
	if (screen == kScreenStats && clickId == kStatsClose) ToggleGameMenu();
	return consumed;
}
