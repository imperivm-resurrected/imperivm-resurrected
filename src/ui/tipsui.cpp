// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/tipsui.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/log.h"
#include "game/tipsfiles.h"
#include "ui/fullscreen.h"
#include "ui/mpui.h"
#include "ui/tipsui_view.h"
#include "ui/widgets.h"

using namespace ui;
using namespace tipsui;

namespace {

// Whether the first tip is any one of them (true) or always the first of the list (false).
constexpr bool kRandomFirst = true;

// What the main menu's row knows: whether the files of the language and packages of this signature have a tip.
struct Known {
	std::string signature;
	bool read = false, any = false;
};

struct State {
	bool open = false, loaded = false, mouseDown = false, escArmed = false;
	View view;
	std::vector<Hit> hits;
};

std::mutex g_lock;
State g_s;
Canvas g_canvas;
// Only the game thread touches this.
Known g_known;
// The press that opens or closes the screen must not reach what is under it when the button comes up.
bool g_swallowUp = false;

void Step(State &st, int step)
{
	const int count = st.view.tips ? static_cast<int>(st.view.tips->size()) : 0;
	st.view.index = TipsStep(count, st.view.index, step);
}

bool Handle(UINT msg, WPARAM wp, LPARAM lp, bool &close)
{
	std::lock_guard<std::mutex> lock(g_lock);
	State &st = g_s;
	const POINT at = {static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
	switch (msg) {
	case WM_MOUSEMOVE:
		st.view.mouseX = at.x;
		st.view.mouseY = at.y;
		// The game moves its cursor with these.
		return false;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		st.mouseDown = true;
		g_swallowUp = true;
		int arg = 0;
		switch (HitActionAt(st.hits, at, arg, kActNone)) {
		case kActPrevious: Step(st, -1); break;
		case kActNext: Step(st, 1); break;
		case kActClose: close = true; break;
		default: break;
		}
		return true;
	}
	case WM_LBUTTONUP:
		st.mouseDown = false;
		return true;
	case WM_MOUSEWHEEL:
		Step(st, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1);
		return true;
	case WM_KEYDOWN:
		switch (wp) {
		case VK_ESCAPE: st.escArmed = true; break;
		case VK_LEFT:
		case VK_UP:
		case VK_PRIOR:
		case VK_BACK: Step(st, -1); break;
		case VK_RIGHT:
		case VK_DOWN:
		case VK_NEXT:
		case VK_SPACE:
		case VK_RETURN: Step(st, 1); break;
		default: break;
		}
		return true;
	case WM_KEYUP:
		// On the release, as the game does: closing on the press would leave the release to the menu under it.
		if (wp == VK_ESCAPE && st.escArmed) {
			st.escArmed = false;
			close = true;
		}
		return true;
	default:
		return (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || (msg >= WM_KEYFIRST && msg <= WM_KEYLAST && msg != WM_SYSKEYDOWN && msg != WM_SYSKEYUP);
	}
}

}

bool TipsUiAvailable()
{
	const std::string signature = TipsSignature();
	if (!g_known.read || g_known.signature != signature) {
		g_known.signature = signature;
		g_known.any = !TipsRead().empty();
		g_known.read = true;
	}
	return g_known.any;
}

void TipsUiOpen()
{
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_s = State();
		g_s.open = true;
		// Opened by a click: its release comes to this screen. By a key there is none.
		g_swallowUp = (GetKeyState(VK_LBUTTON) & 0x8000) != 0;
	}
	LogI("ui", "tips: the screen opens");
	// In the menu the game sends no frames: its next tick is the one that reads the files.
	MpUiWakeGameThread();
}

bool TipsUiIsOpen()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_s.open;
}

void TipsUiGameTick()
{
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_s.open || g_s.loaded) return;
	}
	auto tips = std::make_shared<const std::vector<Tip>>(TipsRead());
	std::lock_guard<std::mutex> lock(g_lock);
	if (!g_s.open || g_s.loaded) return;
	g_s.loaded = true;
	g_s.view.tips = tips;
	g_s.view.index = kRandomFirst && !tips->empty() ? static_cast<int>(GetTickCount() % tips->size()) : 0;
	LogI("ui", "tips: %d to show", static_cast<int>(tips->size()));
}

bool TipsUiNeedsDraw()
{
	return TipsUiIsOpen();
}

void TipsUiDraw(uint32_t *buf, int w, int h)
{
	View view;
	std::vector<Hit> previous;
	bool mouseDown = false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		// Until the files are read there is nothing to show, not even that there are no tips.
		if (!g_s.open || !g_s.loaded) return;
		view = g_s.view;
		previous = g_s.hits;
		mouseDown = g_s.mouseDown;
	}
	PanelRender r(g_canvas, buf, w, h);
	if (!BeginWindow(r, kScreenW, kScreenH, 40)) return;
	r.Press(previous, mouseDown, {view.mouseX, view.mouseY});
	PaintTipsScreen(r.p, view);
	r.End();
	std::lock_guard<std::mutex> lock(g_lock);
	g_s.hits = std::move(r.hits);
}

bool TipsUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
	// Also after the screen closed: the release of the click that opened or closed it must not reach the menu.
	if (msg == WM_LBUTTONUP && g_swallowUp) {
		g_swallowUp = false;
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.mouseDown = false;
		return true;
	}
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_s.open) return false;
	}
	bool close = false;
	const bool consumed = Handle(msg, wp, lp, close);
	if (close) {
		std::lock_guard<std::mutex> lock(g_lock);
		g_s = State();
		LogI("ui", "tips: the screen closes");
	}
	return consumed;
}
