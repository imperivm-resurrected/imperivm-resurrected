// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/diplomacyui.h"

#include <algorithm>
#include <mutex>
#include <vector>

#include "core/log.h"
#include "game/chat.h"
#include "game/diplomacy.h"
#include "game/diplomacyrules.h"
#include "net/voice.h"
#include "ui/diplomacyui_view.h"
#include "ui/fullscreen.h"
#include "ui/modui.h"
#include "ui/mpui.h"
#include "ui/widgets.h"

using namespace ui;
using namespace diplomacyui;

namespace {

const DWORD kReadEveryMs = 120;
const unsigned kBits[4] = {diplomacy::kCeasefire, diplomacy::kVision, diplomacy::kSupport, diplomacy::kControl};

struct State {
	void *dlg = nullptr;
	View view;
	std::vector<Hit> hits;
	bool mouseDown = false;
	DWORD lastRead = 0;
	int wheelRest = 0;
};

std::mutex g_lock;
State g_s;
Canvas g_canvas;
bool g_swallowUp = false, g_escArmed = false, g_enterArmed = false;

bool OtherScreenOwnsInput() { return ModUiIsOpen() || MpUiNeedsDraw(); }

void *OpenDialog()
{
	DiplomacyDialogState state;
	if (OtherScreenOwnsInput() || !DiplomacyDialogRead(state)) return nullptr;
	return state.dlg;
}

// What a click asks of the game's dialog; done outside the lock, since the dialog can close and call back.
struct Command {
	enum Kind { kNone, kSetMine, kSetAllied, kApply, kCancel, kMute, kMuteVoice } kind = kNone;
	int row = 0;
	unsigned flags = 0;
	bool on = false;
	uint64_t voice = 0;
};

// The cards' scroll bar, under the lock: a press on it, the drag that follows and its end.
bool BarMouse(UINT msg, WPARAM wp, POINT at)
{
	ScrollTo to;
	const bool took = ScrollbarMouse(g_s.view.bar, g_s.hits, msg, wp, at, to);
	if (to.id == kBarCards) g_s.view.scroll = std::max(0, std::min(MaxScroll(g_s.view), to.pos));
	return took;
}

Command CommandFor(const View &v, int action, int arg)
{
	Command cmd;
	const int index = arg / kArgStride, sub = arg % kArgStride;
	const bool validCard = index >= 0 && index < static_cast<int>(v.cards.size());
	switch (action) {
	// Locked, the ceasefire stays as it is: a preset only when it keeps it, the other permissions one by one.
	case kActPreset: {
		if (!validCard || sub >= diplomacy::kPresetCustom) break;
		const unsigned flags = diplomacy::PresetFlags(static_cast<diplomacy::Preset>(sub));
		if (v.locked && (flags & diplomacy::kCeasefire) != (v.cards[index].mine & diplomacy::kCeasefire)) break;
		cmd = {Command::kSetMine, index, flags};
		break;
	}
	case kActToggle:
		if (!validCard || sub >= 4 || (v.locked && kBits[sub] == diplomacy::kCeasefire)) break;
		cmd = {Command::kSetMine, index, v.cards[index].mine ^ kBits[sub]};
		break;
	case kActAccept: {
		if (arg < 0 || arg >= static_cast<int>(v.cards.size())) break;
		unsigned offered = diplomacy::Offered(v.cards[arg].mine, v.cards[arg].theirs);
		if (v.locked) offered &= ~diplomacy::kCeasefire;
		if (offered) cmd = {Command::kSetMine, arg, v.cards[arg].mine | offered};
		break;
	}
	case kActAllied:
		if (!v.locked) cmd = {Command::kSetAllied, 0, 0, !v.alliedVictory};
		break;
	case kActApply:
		cmd.kind = Command::kApply;
		break;
	case kActCancel: cmd.kind = Command::kCancel; break;
	case kActMuteChat:
	case kActMuteMarks:
		// Muting is this computer's alone: a locked diplomacy does not stop it.
		if (arg < 0 || arg >= static_cast<int>(v.cards.size()) || v.cards[arg].player < 0) break;
		cmd.kind = Command::kMute;
		cmd.row = v.cards[arg].player;
		cmd.flags = action == kActMuteChat ? 1u : 2u;
		cmd.on = action == kActMuteChat ? !v.cards[arg].mutedChat : !v.cards[arg].mutedMarks;
		break;
	case kActMuteVoice:
		if (arg < 0 || arg >= static_cast<int>(v.cards.size())) break;
		cmd.kind = Command::kMuteVoice;
		cmd.voice = v.cards[arg].voice;
		cmd.on = !v.cards[arg].mutedVoice;
		break;
	default: break;
	}
	return cmd;
}

void Run(void *dlg, const Command &cmd)
{
	switch (cmd.kind) {
	case Command::kSetMine: DiplomacyDialogSetMine(dlg, cmd.row, cmd.flags); break;
	case Command::kSetAllied: DiplomacyDialogSetAlliedVictory(dlg, cmd.on); break;
	case Command::kApply:
		LogI("ui", "diplomacy: applied from the mod's screen");
		DiplomacyDialogApply(dlg);
		break;
	case Command::kCancel: DiplomacyDialogCancel(dlg); break;
	case Command::kMute:
		if (cmd.flags == 1u) ChatSetMuted(cmd.row, cmd.on, ChatMutedMarks(cmd.row));
		else ChatSetMuted(cmd.row, ChatMutedMessages(cmd.row), cmd.on);
		break;
	case Command::kMuteVoice: VoiceSetMuted(cmd.voice, cmd.on); break;
	default: return;
	}
	std::lock_guard<std::mutex> lock(g_lock);
	g_s.lastRead = 0;
}

}

void DiplomacyUiGameTick()
{
	DiplomacyDialogState state;
	const bool open = !OtherScreenOwnsInput() && DiplomacyDialogRead(state);
	std::lock_guard<std::mutex> lock(g_lock);
	if (!open) {
		if (g_s.dlg) LogD("ui", "diplomacy screen closed");
		g_s.dlg = nullptr;
		g_s.hits.clear();
		return;
	}
	const bool changed = state.dlg != g_s.dlg;
	if (!changed && GetTickCount() - g_s.lastRead < kReadEveryMs) return;
	if (changed) {
		LogD("ui", "diplomacy screen opened with %d players", static_cast<int>(state.rows.size()));
		g_s.hits.clear();
		g_s.mouseDown = false;
		g_s.view.scroll = 0;
	}
	View fresh;
	fresh.mouseX = g_s.view.mouseX;
	fresh.mouseY = g_s.view.mouseY;
	fresh.scroll = g_s.view.scroll;
	fresh.bar = g_s.view.bar;
	fresh.alliedVictory = state.alliedVictory;
	fresh.locked = state.locked;
	for (const DiplomacyRow &row : state.rows) {
		Card c;
		c.name = row.name;
		c.rgb = row.rgb;
		c.ai = row.ai;
		c.team = row.team;
		c.mine = row.mine;
		c.theirs = row.theirs;
		c.player = row.player;
		c.mutedChat = ChatMutedMessages(row.player);
		c.mutedMarks = ChatMutedMarks(row.player);
		c.voice = VoiceMatchPlayer(row.player);
		c.mutedVoice = VoiceMuted(c.voice);
		fresh.cards.push_back(c);
	}
	fresh.scroll = std::max(0, std::min(fresh.scroll, MaxScroll(fresh)));
	g_s.dlg = state.dlg;
	g_s.view = std::move(fresh);
	g_s.lastRead = GetTickCount();
}

bool DiplomacyUiNeedsDraw()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_s.dlg != nullptr;
}

void DiplomacyUiDraw(uint32_t *buf, int w, int h)
{
	View view;
	std::vector<Hit> previous;
	bool mouseDown = false;
	void *dlg = nullptr;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		dlg = g_s.dlg;
		view = g_s.view;
		previous = g_s.hits;
		mouseDown = g_s.mouseDown;
	}
	if (!dlg) return;
	PanelRender r(g_canvas, buf, w, h);
	if (!BeginWindow(r, kPanelW, PanelHeight(view), 16, FitScale(w, h, kPanelW, PanelHeight(view, true), 16))) return;
	r.Press(previous, mouseDown, {view.mouseX, view.mouseY});
	PaintDiplomacy(r.p, view);
	r.End();
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_s.dlg == dlg) g_s.hits = std::move(r.hits);
}

bool DiplomacyUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg == WM_LBUTTONUP && g_swallowUp) {
		g_swallowUp = false;
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.mouseDown = false;
		g_s.view.bar = ScrollDrag();
		return true;
	}
	// A release another screen took leaves the flag up: it must not eat the release of a later click.
	if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) g_swallowUp = false;
	void *dlg = OpenDialog();
	if (!dlg) {
		// The screen went away with the key still down: its release is not for the game.
		if (msg == WM_KEYUP && ((wp == VK_ESCAPE && g_escArmed) || (wp == VK_RETURN && g_enterArmed))) {
			g_escArmed = g_enterArmed = false;
			return true;
		}
		return false;
	}
	const POINT at = {static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
	Command cmd;
	bool consumed = true;
	switch (msg) {
	case WM_MOUSEMOVE: {
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.view.mouseX = at.x;
		g_s.view.mouseY = at.y;
		BarMouse(msg, wp, at);
		consumed = false;
		break;
	}
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_s.dlg != dlg) break;
		g_s.mouseDown = true;
		g_swallowUp = true;
		if (BarMouse(msg, wp, at)) break;
		int arg = 0;
		const int action = HitActionAt(g_s.hits, at, arg, kActNone);
		cmd = CommandFor(g_s.view, action, arg);
		break;
	}
	case WM_MOUSEWHEEL: {
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.view.scroll = std::max(0, std::min(MaxScroll(g_s.view), g_s.view.scroll - WheelSteps(g_s.wheelRest, GET_WHEEL_DELTA_WPARAM(wp))));
		break;
	}
	case WM_KEYDOWN:
		if (wp == VK_ESCAPE) g_escArmed = true;
		else if (wp == VK_RETURN) g_enterArmed = true;
		else consumed = false;
		break;
	// On the release, as the game does: closing on the press would leave the release to the game, which opens its menu on it.
	case WM_KEYUP:
		if (wp == VK_ESCAPE && g_escArmed) {
			g_escArmed = false;
			cmd.kind = Command::kCancel;
		}
		else if (wp == VK_RETURN && g_enterArmed) {
			g_enterArmed = false;
			std::lock_guard<std::mutex> lock(g_lock);
			cmd.kind = Command::kApply;
		}
		else consumed = false;
		break;
	default:
		consumed = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
		break;
	}
	Run(dlg, cmd);
	return consumed;
}
