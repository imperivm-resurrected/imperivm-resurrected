// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "addr/state.h"
#include "addr/world.h"
#include "game/bigmap.h"
#include "game/chat.h"
#include "game/controls.h"
#include "game/gamelayout.h"
#include "game/playerpov_capture.h"
#include "game/playerpov_sample.h"
#include "game/worldcam.h"
#include "game/zoomview.h"
#include "hooks/displaymode.h"
#include "hooks/selectionguard.h"

namespace {
using povcapture::Rect;

// The native view manager and CWindow both use inclusive rectangles. What the map view shows is the camera's while the continuous zoom draws
// it, and the game's view otherwise.
bool MapRects(Rect &pixels, Rect &map)
{
	__try {
		const char *window = *reinterpret_cast<const char **>(addr::kMapView);
		const char *visible = *reinterpret_cast<const char **>(addr::kVisibleMgr);
		if (!window || !visible || !(Field<unsigned>(window, 0x28) & 2)) return false;
		const short *r = reinterpret_cast<const short *>(window + 0x10);
		pixels = {r[0], r[1], r[2], r[3]};
		int shown[4];
		if (!WorldCamShown(WorldCamNow(), shown)) memcpy(shown, visible + 0x618, sizeof(shown));
		map = {shown[0], shown[1], shown[2], shown[3]};
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool BarRect(Rect &r)
{
	if (!ControlsCmdBarRect(r.left, r.top, r.right, r.bottom)) return false;
	--r.right;
	--r.bottom;
	return true;
}

const Rect kFraction{0, 0, 65535, 65535};
struct Capture {
	int width = 0, height = 0;
	bool allowMouse = true, leftDown = false, dragging = false;
	int downX = 0, downY = 0;
	PovPoint down;
	povcapture::Samples samples;
};
Capture g;

bool GameplayInput()
{
	const HWND window = DisplayGameWindow();
	if (!window || GetForegroundWindow() != window || DisplaySteamOverlayOpen()) return false;
	return BigMapShown() ? !GameDialogOpen() : ControlsMapHasFocus();
}

PovPoint CapturePoint(int x, int y)
{
	if (x < 0 || x >= g.width || y < 0 || y >= g.height) return {};
	int px = 0, py = 0, onMap[2] = {};
	if (ZoomViewScreenPoint(x, y, onMap)) return {PovSpace::Map, onMap[0], onMap[1]};
	Rect pixels, map;
	if (BarRect(pixels) && Project(pixels, kFraction, x, y, px, py)) return {PovSpace::Bar, px, py, ControlsPovCommandAt(x, y)};
	if (MapRects(pixels, map) && Project(pixels, map, x, y, px, py) && GameMapWindowAt(x, y)) return {PovSpace::Map, px, py};
	if (Project({0, 0, g.width - 1, g.height - 1}, kFraction, x, y, px, py)) return {PovSpace::Hud, px, py};
	return {};
}

bool MatchClock(uint32_t &clock)
{
	__try {
		const char *game = *reinterpret_cast<const char **>(addr::kGame);
		if (!game) return false;
		clock = Field<uint32_t>(game, layout::kGameClock);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// CSelectionManager's effective selection is also updated by control groups, the command bar and keyboard shortcuts.
unsigned ReadSelection(uint16_t *handles)
{
	__try {
		const char *manager = *reinterpret_cast<const char **>(addr::kSelectionManager);
		if (!manager) return 0;
		const char *selection = manager + 0xf0;
		const unsigned count = std::min(Field<unsigned>(selection, 0x1c), kPovMaxSelection);
		const char *head = Field<const char *>(selection, 0x18);
		if (!head || !count) return 0;
		const char *node = Field<const char *>(head, 0);
		unsigned n = 0;
		for (unsigned i = 0; i < count && node && node != head; ++i) {
			const uint16_t handle = Field<uint16_t>(node, 8);
			if (handle != 0xffff) handles[n++] = handle;
			node = Field<const char *>(node, 0);
		}
		return n;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}

bool UnitPoint(uint16_t handle, PovPoint &point)
{
	__try {
		const char *object = SelectionMapObject(handle);
		void *map = *reinterpret_cast<void **>(addr::kMap);
		if (!object || !map) return false;
		const unsigned x = Field<unsigned>(object, 0x24), y = Field<unsigned>(object, 0x28);
		if (x >= 4000000 || y >= 4000000) return false;
		unsigned position[2] = {x, y};
		typedef unsigned(__fastcall *Height_t)(void *, void *, unsigned *);
		const int ground = static_cast<int>(reinterpret_cast<Height_t>(addr::kGetHeightAt)(map, nullptr, position));
		point = {PovSpace::Map, static_cast<int>(x), static_cast<int>((y * 181) >> 8) - ground};
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}
}

void PlayerPovHide()
{
	g.allowMouse = g.leftDown = g.dragging = false;
}

void PlayerPovReset() { g = Capture(); }

void PlayerPovMouse(unsigned msg, int x, int y)
{
	if (!g.width || !g.height) return;
	const bool left = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK;
	const bool right = msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK;
	if (!left && !right && msg != WM_MOUSEMOVE && msg != WM_LBUTTONUP && msg != WM_RBUTTONUP) return;
	g.allowMouse = true;
	if (msg == WM_LBUTTONUP) g.leftDown = g.dragging = false;
	if (g.leftDown && msg == WM_MOUSEMOVE && (std::abs(x - g.downX) >= 4 || std::abs(y - g.downY) >= 4)) g.dragging = true;
	if (!left && !right) return;
	if (!GameplayInput()) {
		PlayerPovHide();
		return;
	}
	PlayerPovFrame frame;
	if (!MatchClock(frame.clock)) return;
	frame.cursor = CapturePoint(x, y);
	frame.strategicMap = BigMapShown();
	if (left) {
		g.down = frame.cursor;
		g.downX = x;
		g.downY = y;
		g.leftDown = g.down.space == PovSpace::Map && (!frame.strategicMap || ZoomViewBoxHeld());
		g.dragging = false;
	}
	if (g.dragging) frame.dragStart = g.down;
	frame.click = left ? PovClick::Left : PovClick::Right;
	g.samples.Click(std::move(frame));
}

void PlayerPovCollect(uint32_t clock, int width, int height, std::vector<PlayerPovFrame> &out)
{
	g.width = width;
	g.height = height;
	g.samples.TakeClicks(out);
	if (!g.samples.PollDue(GetTickCount())) return;
	PlayerPovFrame frame;
	frame.clock = clock;
	frame.strategicMap = BigMapShown();
	int x = 0, y = 0;
	if (!GameplayInput()) {
		PlayerPovHide();
		g.allowMouse = true; // The cursor can already be over the game when it regains focus, without a mouse message.
	} else if (g.allowMouse && DisplayGameCursor(x, y)) frame.cursor = CapturePoint(x, y);
	if (g.dragging && frame.cursor.space == PovSpace::Map) frame.dragStart = g.down;
	uint16_t handles[kPovMaxSelection];
	const unsigned n = ReadSelection(handles);
	g.samples.Observe(std::move(frame), handles, n, out);
}

bool PlayerPovScreenPoint(const PovPoint &point, int width, int height, int &x, int &y)
{
	Rect pixels, map;
	switch (point.space) {
	case PovSpace::Map:
		if (BigMapShown()) {
			if (!ZoomViewPointOnScreen(point.x, point.y, &x, &y)) return false;
		}
		else if (!MapRects(pixels, map) || !Project(map, pixels, point.x, point.y, x, y) || !GameMapWindowAt(x, y)) return false;
		break;
	case PovSpace::Bar:
		if (!BarRect(pixels) || !Project(kFraction, pixels, point.x, point.y, x, y)) return false;
		if (point.command) {
			if (!ControlsPovCommandRect(point.command, pixels.left, pixels.top, pixels.right, pixels.bottom)) return false;
			--pixels.right;
			--pixels.bottom;
			AnchorCommand(pixels, x, y);
		}
		break;
	case PovSpace::Hud:
		return Project(kFraction, {0, 0, width - 1, height - 1}, point.x, point.y, x, y);
	default:
		return false;
	}
	return x >= 0 && x < width && y >= 0 && y < height;
}

bool PlayerPovUnitScreen(uint16_t handle, int width, int height, int &x, int &y)
{
	PovPoint point;
	return handle != 0xffff && UnitPoint(handle, point) && PlayerPovScreenPoint(point, width, height, x, y);
}
