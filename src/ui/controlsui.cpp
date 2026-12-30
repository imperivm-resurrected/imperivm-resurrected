// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>
#include <mutex>
#include <string>
#include <vector>

#include "addr/state.h"
#include "game/controls.h"
#include "ui/controlsui.h"
#include "ui/emptystate.h"
#include "ui/optionsui.h"
#include "ui/optionpreview.h"
#include "ui/fullscreen.h"
#include "ui/keycaps.h"
#include "ui/screenkit.h"
#include "core/config.h"
#include "core/log.h"
#include "core/winpath.h"
#include "mods/pak.h"
#include "ui/gamesprites.h"
#include "ui/widgets.h"
#include "i18n/tr.h"

using namespace ui;

namespace {

const int kW = 880, kH = 580;
// As the options' tab over a running game: their window, so it takes its place and not one over it.
const int kOptionsW = 1100, kOptionsH = 680, kOptionsMargin = 16;
const COLORREF &kSpecial = pal::text;
const DWORD kUndoMs = 15000;

// The sizes of the rows, the cells and the controls: the window's, and the larger ones of the full screen.
struct Metrics {
	int rowH, hintRowH, headerH, navItemH, navLabelH, colsH;
	int cellW, cellH, cellGap, resetW, bannerH, controlH, keyUnit, itemH;
	// Where a row with a hint puts its name and the hint under it.
	int nameY, nameH, hintY, hintH;
};
constexpr Metrics kWindowMetrics = {34, 46, 30, 30, 30, 24, 132, 30, 8, 26, 132, 28, 36, 26, 5, 20, 25, 16};
constexpr Metrics kScreenMetrics = {46, 62, 40, 40, 38, 32, 190, 36, 10, 32, 150, 34, 74, 32, 8, 24, 34, 20};

const Metrics &MetricsFor(bool full)
{
	return full ? kScreenMetrics : kWindowMetrics;
}

// Where the parts go. Over a running game the screen stays a window, of kW x kH or the options' size; over the menus it fills the screen, in the units of
// ScreenView, and its parts are glass cards (`pad` is how far a card reaches past its content).
struct Layout {
	bool full = false;
	int w = kW, h = kH, pad = 0;
	int top = 72, navTop = 72;
	int navX = 16, navW = 182;
	int listX = 212, listW = kW - 212 - 16, listBottom = kH - 60 - 8;
	// The toasts sit above footerY.
	int footerY = kH - 60, buttonY = kH - 48, buttonH = 34;
	int kbX = 16, kbW = kW - 32;
};

Layout LayoutFor(bool full, int w, int h, bool inOptions = false)
{
	Layout l;
	if (!full) {
		l.w = w;
		l.h = h;
		l.listW = w - l.listX - 16;
		l.listBottom = h - 60 - 8;
		l.footerY = h - 60;
		l.buttonY = h - 48;
		l.kbW = w - 32;
		// As the options' tab, their heading, content and foot (optionsui_view.cpp); their tabs take the heading's width, so the search goes
		// over the pages.
		if (inOptions) {
			l.top = 100;
			l.navTop = l.top + 44;
			l.footerY = h - 58;
			l.listBottom = l.footerY - 12;
			l.buttonY = h - 48;
			l.buttonH = 36;
			l.navX = 24;
			l.listW = w - l.listX - 24;
		}
		return l;
	}
	const ScreenLayout s = ScreenLayoutFor(w, h);
	const int m = s.margin, contentW = w - 2 * m, navCardW = s.roomy ? 300 : 260, gap = 24;
	l.full = true;
	l.w = w;
	l.h = h;
	l.pad = 16;
	l.top = s.top;
	l.navTop = l.top + 12;
	l.buttonH = 48;
	l.buttonY = h - m - l.buttonH;
	l.footerY = l.buttonY - 12;
	l.listBottom = l.buttonY - gap - l.pad;
	l.navX = m + l.pad;
	l.navW = navCardW - 2 * l.pad;
	l.listX = m + navCardW + gap + l.pad;
	l.listW = m + contentW - l.pad - l.listX;
	l.kbX = m;
	l.kbW = contentW;
	return l;
}

enum Action {
	kNone = 0, kClose, kNav, kCell, kRowReset, kSearchField, kClearSearch, kSwap, kAssignAnyway,
	kCancelPending, kModeLetter, kModePosition, kUndo, kViewList, kViewKeys, kKbKey, kKbLayer, kKbGo,
	kBarLetters, kCopyConfig, kPasteConfig, kPingMode, kWayMode, kResetAll, kResetAllYes, kOptionsTab, kWayPick, kWaySkip,
	kApply, kAccept,
};
// What the options do after a click here, as their tab: nothing, Back, Apply, OK, or the tab of that page.
const int kNoAfter = -1, kAfterBack = -2, kAfterApply = -3, kAfterAccept = -4;
const int kSearchAction = 7301;

struct Ref {
	int row = -1, slot = 0;
};

struct State {
	bool open = false;
	// The screen of the way of playing, shown once, before the rest.
	bool choice = false;
	std::vector<ControlInfo> rows;
	std::vector<Ref> clash;
	bool grid = false;
	bool barLetters = true;
	int pingMode = 0;
	bool modern = true;
	int page = kPageCamera;
	ListState list;
	ListGeom listGeom;
	std::string search;
	EditState edit;
	bool searchFocus = false;
	Ref capture;
	Ref pend;
	bool pendReset = false;
	bool confirmResetAll = false;
	ControlKey pendKey;
	std::vector<Ref> pendWith;
	int view = 0;
	int layer = 0;
	int kbSel = -1;
	ListState kbList;
	ListGeom kbGeom;
	int kbScrollKey = -1;
	RECT kbBox = {};
	int flashRow = -1;
	DWORD flashAt = 0;
	std::string undo;
	DWORD undoAt = 0;
	std::string status;
	bool statusBad = false;
	DWORD statusAt = 0;
	int mx = -1, my = -1;
	int tabAction = -1, tabArg = 0;
	bool escArmed = false, eatChar = false;
	std::vector<Hit> hits;
	RECT panel = {};
	// As the last frame was drawn: the rows' heights, and so the scroll, follow it.
	bool full = false;
	// Opened as the last tab of the options: their header and tabs, and what they do after it closes.
	bool inOptions = false;
	std::vector<std::string> optionTabs;
	int after = kNoAfter;
};

std::mutex g_lock;
State g_s;
Canvas g_canvas;

bool Asking(const State &st)
{
	return st.pend.row >= 0 || st.confirmResetAll;
}

ControlKey KeyOf(const ControlInfo &r, int slot)
{
	return slot ? r.key2 : r.key;
}

bool IsDefault(const ControlInfo &r)
{
	return r.key == r.def && r.key2 == r.def2;
}

bool ClashKeys(const ControlInfo &a, ControlKey ka, const ControlInfo &b, ControlKey kb, bool grid)
{
	if (!ka.vk || ka.vk != kb.vk) return false;
	if (grid && (a.order || b.order)) return false;
	if (IsDefault(a) && IsDefault(b)) return false;
	if (a.context == -1 || b.context == -1) return ka == kb;
	if (!a.order && !b.order) return ka.mods == kb.mods;
	if (a.order && b.order) return a.context == b.context && (ka.mods == kb.mods || !ka.mods || !kb.mods);
	const bool aGeneral = !a.order;
	const ControlInfo &g = aGeneral ? a : b;
	const ControlKey kg = aGeneral ? ka : kb, ko = aGeneral ? kb : ka;
	if (g.withOrders && kg == g.def) return false;
	return kg.mods == 0 || kg.mods == ko.mods;
}

std::vector<Ref> ClashesFor(const State &st, int row, int slot, ControlKey k)
{
	std::vector<Ref> out;
	ControlInfo probe = st.rows[row];
	(slot ? probe.key2 : probe.key) = k;
	for (int i = 0; i < static_cast<int>(st.rows.size()); i++) {
		if (i == row) continue;
		for (int s = 0; s < 2; s++) {
			if (ClashKeys(probe, k, st.rows[i], KeyOf(st.rows[i], s), st.grid)) out.push_back({i, s});
		}
	}
	return out;
}

// As the options' tab: the controls as they were kept last (empty while nothing waits for them), what they said, and whether they are
// others now.
std::string g_kept, g_keptText;
std::atomic<bool> g_changed{false};

// What the player can change here, except the way of playing, which is kept at once.
std::string TextOf(const State &st)
{
	std::string text = std::to_string(st.grid) + std::to_string(st.barLetters) + std::to_string(st.pingMode);
	for (const ControlInfo &r : st.rows) {
		text += "\n" + r.id;
		for (const ControlKey &k : {r.key, r.key2}) text += " " + std::to_string(k.vk) + "+" + std::to_string(k.mods);
	}
	return text;
}

void Refresh(State &st)
{
	st.rows = ControlsList();
	st.grid = ControlsGridMode();
	st.barLetters = ControlsBarLetters();
	st.pingMode = ControlsPingClickMode();
	st.modern = ControlsModern();
	st.clash.assign(st.rows.size() * 2, Ref());
	for (size_t i = 0; i < st.rows.size(); i++) {
		for (int s = 0; s < 2; s++) {
			const ControlKey k = KeyOf(st.rows[i], s);
			if (!k.vk) continue;
			for (size_t j = 0; j < st.rows.size() && st.clash[i * 2 + s].row < 0; j++) {
				if (i == j) continue;
				for (int t = 0; t < 2; t++) {
					if (ClashKeys(st.rows[i], k, st.rows[j], KeyOf(st.rows[j], t), st.grid)) {
						st.clash[i * 2 + s] = {static_cast<int>(j), t};
						break;
					}
				}
			}
		}
	}
	g_changed = !g_kept.empty() && TextOf(st) != g_keptText;
}

void KeepNow(const State &st)
{
	g_kept = ControlsSnapshot();
	g_keptText = TextOf(st);
	g_changed = false;
}

// The way of playing changes at once and for good, also in what Back would go back to.
void SetWay(State &st, bool modern)
{
	const bool changed = g_changed;
	const std::string now = changed ? ControlsSnapshot() : std::string();
	if (changed) ControlsRestore(g_kept);
	ControlsSetModern(modern);
	Refresh(st);
	if (!g_kept.empty()) KeepNow(st);
	if (changed) {
		ControlsRestore(now);
		ControlsSetModern(modern);
		Refresh(st);
	}
	// What could be undone was of the other way.
	st.undo.clear();
}

// What the screen does not show by itself: a key that cannot be, a clash, what went to the clipboard or came from it.
void SetStatus(State &st, const std::string &text, bool bad)
{
	st.status = text;
	st.statusBad = bad;
	st.statusAt = GetTickCount();
}

std::string KeyText(ControlKey k)
{
	return Tr(k.vk ? ControlsKeyLabel(k) : "no key");
}

// The names come in English, or as the game's own files have them.
std::string Shown(const std::string &text) { return text.empty() ? text : Tr(text); }

std::string Where(const ControlInfo &r)
{
	return Shown(r.section.empty() ? ControlsPageName(r.page) : r.section);
}

void SetRowKey(const ControlInfo &r, int slot, ControlKey k)
{
	if (r.order && !r.ids.empty()) {
		for (const std::string &id : r.ids) ControlsSetKey(id, true, slot, k);
	}
	else {
		ControlsSetKey(r.id, r.order, slot, k);
	}
}

// A command's alternative key uses Ctrl just like its main key, so a new main key with other modifiers drops it.
void AssignKey(const ControlInfo &r, int slot, ControlKey k)
{
	SetRowKey(r, slot, k);
	if (r.order && slot == 0 && r.key2.vk && k.vk && r.key2.mods != k.mods) SetRowKey(r, 1, ControlKey());
}

void ResetRow(const ControlInfo &r)
{
	if (r.order && !r.ids.empty()) {
		for (const std::string &id : r.ids) ControlsResetRow(id, true);
	}
	else {
		ControlsResetRow(r.id, r.order);
	}
}

// Before a change: what Back goes back to.
void KeepFirst(const State &st)
{
	if (st.inOptions && g_kept.empty()) KeepNow(st);
}

void BeginChange(State &st)
{
	KeepFirst(st);
	st.undo = ControlsSnapshot();
	st.undoAt = GetTickCount();
}

// The row comes as a copy: Refresh replaces the rows before its name is shown.
void ResetToGame(State &st, const ControlInfo r)
{
	BeginChange(st);
	ResetRow(r);
	Refresh(st);
}

void ClearSearch(State &st)
{
	st.search.clear();
	st.edit = EditState();
	st.list.scroll = 0;
}

void Commit(State &st, Ref at, ControlKey k)
{
	const ControlInfo r = st.rows[at.row];
	BeginChange(st);
	AssignKey(r, at.slot, k);
	Refresh(st);
}

void TryAssign(State &st, Ref at, ControlKey k)
{
	st.capture = Ref();
	if (at.row < 0 || at.row >= static_cast<int>(st.rows.size())) return;
	const ControlInfo &r = st.rows[at.row];
	std::string why;
	if (k.vk && !ControlsKeyAllowed(r.rule, k, why)) {
		SetStatus(st, Tr("You can't use ") + KeyText(k) + ": " + Tr(why) + ".", true);
		return;
	}
	if (k.vk && k == KeyOf(r, 1 - at.slot)) {
		SetStatus(st, KeyText(k) + Tr(" is already the other key for this action."), true);
		return;
	}
	if (r.order && at.slot == 1 && k.vk && r.key.vk && k.mods != r.key.mods) {
		SetStatus(st, Tr("A command's alternative key uses Ctrl just like the main one (") + KeyText(r.key) + ").", true);
		return;
	}
	if (k == KeyOf(r, at.slot)) return;
	std::vector<Ref> with = ClashesFor(st, at.row, at.slot, k);
	if (!with.empty()) {
		st.pend = at;
		st.pendKey = k;
		st.pendWith = with;
		return;
	}
	const std::string name = Shown(r.name);
	const bool general = !r.order;
	Commit(st, at, k);
	if (st.grid && general && k.vk && !k.mods) {
		const std::string grid = ControlsGridKeys();
		const size_t pos = grid.find(static_cast<char>(k.vk));
		if (k.vk < 128 && pos != std::string::npos) {
			SetStatus(st, Tr("Heads up: with commands by position, ") + KeyText(k) + Tr(" was button ") + std::to_string(pos + 1) +
				Tr(" on the bar; now it does «") + name + "».", true);
		}
	}
}

bool CanSwap(const State &st)
{
	if (st.pend.row < 0 || st.pendWith.size() != 1) return false;
	const ControlKey old = KeyOf(st.rows[st.pend.row], st.pend.slot);
	const ControlInfo &o = st.rows[st.pendWith[0].row];
	std::string why;
	if (!old.vk || !ControlsKeyAllowed(o.rule, old, why) || old == KeyOf(o, 1 - st.pendWith[0].slot)) return false;
	if (o.order && st.pendWith[0].slot == 1 && o.key.vk && old.mods != o.key.mods) return false;
	return true;
}

std::string ClipboardText()
{
	std::string out;
	if (!OpenClipboard(nullptr)) return out;
	if (HANDLE hData = GetClipboardData(CF_UNICODETEXT)) {
		if (const wchar_t *w = static_cast<const wchar_t *>(GlobalLock(hData))) {
			const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
			if (n > 1) {
				out.resize(n - 1);
				WideCharToMultiByte(CP_UTF8, 0, w, -1, &out[0], n, nullptr, nullptr);
			}
			GlobalUnlock(hData);
		}
	}
	CloseClipboard();
	std::string clean;
	size_t from = 0;
	while (from <= out.size()) {
		size_t to = out.find('\n', from);
		if (to == std::string::npos) to = out.size();
		std::string line = out.substr(from, to - from);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (line.rfind("```", 0) != 0) clean += line + "\r\n";
		from = to + 1;
	}
	return clean;
}

std::wstring Fold(const std::string &s)
{
	std::wstring w = W(s);
	if (!w.empty()) CharLowerBuffW(&w[0], static_cast<DWORD>(w.size()));
	for (wchar_t &c : w) {
		switch (c) {
		case L'á': c = L'a'; break;
		case L'é': c = L'e'; break;
		case L'í': c = L'i'; break;
		case L'ó': c = L'o'; break;
		case L'ú': case L'ü': c = L'u'; break;
		}
	}
	return w;
}

struct Item {
	bool header;
	int row;
	std::string label;
};

std::vector<Item> BuildView(const State &st)
{
	std::vector<Item> view;
	std::string lastHeader;
	auto header = [&](const std::string &h) {
		if (h != lastHeader) view.push_back({true, -1, h});
		lastHeader = h;
	};
	if (!st.search.empty()) {
		const std::wstring q = Fold(st.search);
		for (int i = 0; i < static_cast<int>(st.rows.size()); i++) {
			const ControlInfo &r = st.rows[i];
			const std::wstring haystack = Fold(Shown(r.name) + " | " + Shown(r.hint) + " | " + Shown(r.section) + " | " +
				Shown(ControlsPageName(r.page)) + " | " + ControlsKeyLabel(r.key) + " | " + ControlsKeyLabel(r.key2) + " | " + Shown(r.gesture));
			if (haystack.find(q) == std::wstring::npos) continue;
			header(r.section.empty() ? Where(r) : Shown(ControlsPageName(r.page)) + " · " + Where(r));
			view.push_back({false, i, ""});
		}
		return view;
	}
	for (int i = 0; i < static_cast<int>(st.rows.size()); i++) {
		const ControlInfo &r = st.rows[i];
		if (r.page != st.page) continue;
		if (!r.section.empty()) header(r.section);
		view.push_back({false, i, ""});
	}
	return view;
}

bool LongName(const ControlInfo &r)
{
	int chars = 0;
	for (unsigned char c : r.name) chars += (c & 0xC0) != 0x80;
	return chars > 40;
}

int RowHeight(const Metrics &m, const ControlInfo &r)
{
	return r.hint.empty() && !LongName(r) ? m.rowH : m.hintRowH;
}

int ItemHeight(const State &st, const Item &it)
{
	const Metrics &m = MetricsFor(st.full);
	return it.header ? m.headerH : RowHeight(m, st.rows[it.row]);
}

int ViewHeight(const State &st, const std::vector<Item> &view)
{
	int h = 0;
	for (const Item &it : view) h += ItemHeight(st, it);
	return h;
}

int ChangedOnPage(const State &st, int page)
{
	int n = 0;
	for (const ControlInfo &r : st.rows) {
		if (r.page == page && !IsDefault(r)) n++;
	}
	return n;
}

// An arrow that turns back, in a box of 1 x 1: three quarters of a ring and, at its top, the head that points to the left.
bool InTurnBack(double x, double y)
{
	const double dx = x - 0.5, dy = y - 0.57, from = std::sqrt(dx * dx + dy * dy);
	if (std::fabs(from - 0.335) <= 0.06 && !(dx < 0 && dy < 0)) return true;
	const double along = (x - 0.22) / 0.32;
	return along >= 0 && along <= 1 && std::fabs(y - 0.235) <= 0.205 * along;
}

void ResetGlyph(Painter &p, int cx, int cy, COLORREF c)
{
	p.Shape(cx - 9, cy - 10, 18, 18, InTurnBack, c);
}

HFONT KeyFont(float s);

bool PageShown(const State &st, int page)
{
	if (page != kPageModOrders) return true;
	for (const ControlInfo &r : st.rows) {
		if (r.page == page) return true;
	}
	return false;
}

void DrawNav(Painter &p, const State &st, const Layout &l, int mx, int my)
{
	const Metrics &m = MetricsFor(l.full);
	const int x = l.navX, w = l.navW;
	int y = l.navTop;
	for (int page = 0; page < kPageCount; page++) {
		if (!PageShown(st, page)) continue;
		if (page == kPageCamera || page == kPageUnits) {
			if (page == kPageUnits) y += 10;
			const char *name = page == kPageCamera ? "GENERAL" : "COMMANDS";
			p.Font(2);
			p.Text(x + 14, y, w - 28, m.navLabelH - 8, name, pal::text);
			p.Fill(x + 14, y + m.navLabelH - 7, std::min(w - 28, p.TextWidth(name)), 2, pal::red);
			y += m.navLabelH;
		}
		const bool sel = st.search.empty() && st.page == page;
		const bool hov = p.Hover(x, y, w, m.navItemH, mx, my);
		if (sel) {
			p.Fill(x, y, w, m.navItemH, pal::raised);
			p.Fill(x, y, 3, m.navItemH, pal::red);
		}
		else if (hov) {
			p.Fill(x, y, w, m.navItemH, pal::field);
		}
		p.Font(sel ? 1 : 0);
		p.Text(x + 14, y, w - 50, m.navItemH, ControlsPageName(page), sel ? pal::text : pal::textDim);
		const int changed = ChangedOnPage(st, page);
		if (changed) {
			p.Font(4);
			p.Text(x + w - 44, y, 34, m.navItemH, std::to_string(changed), kSpecial, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
		}
		p.AddHit(x, y, w, m.navItemH, kNav, page);
		y += m.navItemH;
	}
}

struct Columns {
	int name, cell0, cell1, reset, right;
};

Columns Cols(const Layout &l)
{
	const Metrics &m = MetricsFor(l.full);
	Columns c;
	c.right = l.listX + l.listW - 18;
	c.reset = c.right - m.resetW;
	c.cell1 = c.reset - 6 - m.cellW;
	c.cell0 = c.cell1 - m.cellGap - m.cellW;
	c.name = l.listX + 10;
	return c;
}

RECT g_captureCell = {};

unsigned char HeldMods()
{
	unsigned char m = 0;
	if (GetAsyncKeyState(VK_CONTROL) & 0x8000) m |= kKeyCtrl;
	if (GetAsyncKeyState(VK_SHIFT) & 0x8000) m |= kKeyShift;
	if (GetAsyncKeyState(VK_MENU) & 0x8000) m |= kKeyAlt;
	return m;
}

void DrawRow(Painter &p, const State &st, const Layout &l, int row, int y, int listTop, int listBottom, int mx, int my)
{
	const Metrics &m = MetricsFor(l.full);
	const ControlInfo &r = st.rows[row];
	const int rowH = RowHeight(m, r);
	if (y + rowH <= listTop || y >= listBottom) return;
	const Columns c = Cols(l);
	const int cellW = m.cellW, resetW = m.resetW;
	const bool off = st.grid && r.order;
	const bool active = !Asking(st);
	const bool inList = active && my >= p.oy + p.S(listTop) && my < p.oy + p.S(listBottom);
	const bool hov = inList && p.Hover(l.listX, y, l.listW - 12, rowH, mx, my);
	if (hov) p.Fill(l.listX + 2, y, l.listW - 16, rowH, pal::selected);
	if (st.capture.row == row) {
		p.Fill(l.listX + 2, y, l.listW - 16, rowH, pal::selected);
		p.Fill(l.listX + 2, y, 3, rowH, pal::red);
	}
	if (st.flashRow == row && GetTickCount() - st.flashAt < 1600) {
		p.Fill(l.listX + 2, y, l.listW - 16, rowH, pal::edge);
		p.Fill(l.listX + 2, y, 3, rowH, pal::red);
	}
	p.Fill(c.name, y + rowH - 1, c.right - c.name, 1, pal::hairline);
	p.Font(0);
	const int nameMax = c.cell0 - c.name - 10;
	if (r.hint.empty() && LongName(r)) {
		p.TextWrapped(c.name, y + 3, nameMax, rowH - 4, r.name, off ? pal::textDim : pal::text);
	}
	else if (r.hint.empty()) {
		p.Text(c.name, y, nameMax, rowH, r.name, off ? pal::textDim : pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	else {
		p.Text(c.name, y + m.nameY, nameMax, m.nameH, r.name, off ? pal::textDim : pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.Font(3);
		p.Text(c.name, y + m.hintY, nameMax, m.hintH, r.hint, pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	auto hit = [&](int hx, int hy, int hw, int hh, int action, int arg) {
		const int top = std::max(hy, listTop), bottom = std::min(hy + hh, listBottom);
		if (bottom > top && inList) p.AddHit(hx, top, hw, bottom - top, action, arg);
	};
	if (off) {
		p.Font(3);
		p.Text(c.cell0, y, cellW, rowH, "By position", pal::edgeHot, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		return;
	}
	if (!r.gesture.empty()) {
		p.Font(3);
		p.Text(c.cell0, y, c.cell1 + cellW - c.cell0, rowH, r.gesture, pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		return;
	}
	const float beat = 0.5f + 0.5f * static_cast<float>(sin((GetTickCount() % 1400) / 1400.0 * 6.2831853));
	auto mix = [](COLORREF a, COLORREF b, float t) {
		return RGB(static_cast<int>(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t), static_cast<int>(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t),
			static_cast<int>(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t));
	};
	for (int slot = 0; slot < 2; slot++) {
		const int ch = m.cellH, cx = slot ? c.cell1 : c.cell0, cy = y + (rowH - ch) / 2;
		const ControlKey k = KeyOf(r, slot);
		const bool capturing = st.capture.row == row && st.capture.slot == slot;
		const bool chov = inList && p.Hover(cx, cy, cellW, ch, mx, my);
		const bool clash = st.clash[row * 2 + slot].row >= 0;
		if (capturing) {
			const COLORREF edge = mix(pal::red, pal::body, beat);
			p.RoundBox(cx, cy, cellW, ch, 8, edge, pal::hairline, 2);
			const unsigned char held = HeldMods();
			if (held) {
				std::vector<std::string> caps;
				if (held & kKeyCtrl) caps.push_back("Ctrl");
				if (held & kKeyShift) caps.push_back("Shift");
				if (held & kKeyAlt) caps.push_back("Alt");
				p.Font(4);
				int total = 0;
				for (const std::string &t : caps) total += CapWidth(p, t) + 12;
				total += p.TextWidth("…");
				int kx = cx + (cellW - total) / 2;
				for (const std::string &t : caps) {
					const int cw = CapWidth(p, t);
					DrawCap(p, kx, cy + 3, cw, ch - 6, t, 0, pal::edgeHot, kSpecial);
					kx += cw;
					p.Text(kx, cy, 12, ch, "+", pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
					kx += 12;
				}
				p.Text(kx, cy, 20, ch, "…", pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
			}
			else {
				p.Font(4);
				p.Text(cx, cy, cellW, ch, "Press a key", mix(pal::textDim, pal::text, beat), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			}
			if (cy + ch > listTop && cy < listBottom) g_captureCell = {cx, cy, cx + cellW, cy + ch};
		}
		else if (chov) {
			if (k.vk) {
				DrawKey(p, cx, cy - 1, cellW, ch, k, clash ? pal::bad : pal::text, clash ? pal::bad : pal::text, pal::lineStrong);
			}
			else {
				p.Font(4);
				p.Text(cx, cy, cellW, ch, slot ? "+ Add" : "+ Set key", pal::body, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			}
		}
		else if (!k.vk) {
			p.Font(3);
			p.Text(cx, cy, cellW, ch, slot ? "—" : "No key", slot ? pal::edgeHot : pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
		else {
			const bool custom = k != (slot ? r.def2 : r.def);
			DrawKey(p, cx, cy, cellW, ch, k, clash ? pal::bad : pal::edgeHot, clash ? pal::bad : custom ? kSpecial : pal::text);
		}
		hit(cx, cy, cellW, ch, kCell, row * 2 + slot);
	}
	if (!IsDefault(r)) {
		const int rs = resetW, ry = y + (rowH - rs) / 2;
		const bool rh = inList && p.Hover(c.reset, ry, resetW, rs, mx, my);
		if (rh) p.RoundRect(c.reset, ry, resetW, rs, 6, pal::edge);
		ResetGlyph(p, c.reset + resetW / 2, ry + rs / 2, rh ? pal::text : pal::redText);
		hit(c.reset, ry, resetW, rs, kRowReset, row);
	}
}

struct KbKey {
	float x, y, w, h;
	unsigned short scan;
	unsigned short vk;
	const char *label;
	bool modifier;
	float x2 = 0, y2 = 0, w2 = 0, h2 = 0;
};

// How many keys wide the keyboard is with the mouse at its right, and where the mouse is.
const float kKeyboardW = 27;
const struct { float x, y, w, h; } kMouse = {24.1f, 0.8f, 2.9f, 4.9f};

bool AnsiLayout()
{
	return HIWORD(reinterpret_cast<UINT_PTR>(ControlsLayout())) == 0x0409;
}

const std::vector<KbKey> &Keyboard()
{
	static std::vector<KbKey> k;
	static bool builtAnsi = false;
	const bool ansi = AnsiLayout();
	if (!k.empty() && builtAnsi == ansi) return k;
	k.clear();
	builtAnsi = ansi;
	auto add = [&](float x, float y, float w, float h, unsigned short scan, unsigned short vk, const char *label = nullptr, bool mod = false) {
		k.push_back({x, y, w, h, scan, vk, label, mod});
	};
	add(0, 0, 1, 1, 0, VK_ESCAPE);
	for (int i = 0; i < 12; i++) add(2 + i + (i >= 4 ? 0.5f : 0) + (i >= 8 ? 0.5f : 0), 0, 1, 1, 0, static_cast<unsigned short>(VK_F1 + i));
	add(15.5f, 0, 1, 1, 0, VK_SNAPSHOT, "Prt\nScr");
	add(16.5f, 0, 1, 1, 0, VK_SCROLL, "Scroll\nLock", true);
	add(17.5f, 0, 1, 1, 0, VK_PAUSE, "Pause");
	add(kMouse.x, kMouse.y, kMouse.w / 2 - 0.36f, kMouse.h * 0.4f, 0, VK_LBUTTON, "");
	add(kMouse.x + kMouse.w / 2 + 0.36f, kMouse.y, kMouse.w / 2 - 0.3f, kMouse.h * 0.4f, 0, VK_RBUTTON, "");
	add(kMouse.x + kMouse.w / 2 - 0.27f, kMouse.y + 0.14f, 0.6f, 0.5f, 0, kVkWheelUp, "");
	add(kMouse.x + kMouse.w / 2 - 0.27f, kMouse.y + 0.64f, 0.6f, 0.75f, 0, VK_MBUTTON, "");
	add(kMouse.x + kMouse.w / 2 - 0.27f, kMouse.y + 1.39f, 0.6f, 0.5f, 0, kVkWheelDown, "");
	add(kMouse.x - 0.12f, kMouse.y + 2.05f, 0.62f, 0.85f, 0, VK_XBUTTON2, "5");
	add(kMouse.x - 0.12f, kMouse.y + 2.95f, 0.62f, 0.85f, 0, VK_XBUTTON1, "4");
	add(0, 1.5f, 1, 1, 0x29, 0);
	for (int i = 0; i < 12; i++) add(1.0f + i, 1.5f, 1, 1, static_cast<unsigned short>(0x02 + i), 0);
	add(13, 1.5f, 2, 1, 0, VK_BACK, "Backspace");
	add(15.5f, 1.5f, 1, 1, 0, VK_INSERT, "Insert");
	add(16.5f, 1.5f, 1, 1, 0, VK_HOME, "Home");
	add(17.5f, 1.5f, 1, 1, 0, VK_PRIOR, "Page\nUp");
	add(19, 1.5f, 1, 1, 0, VK_NUMLOCK, "Num\nLock", true);
	add(20, 1.5f, 1, 1, 0, VK_DIVIDE, "/");
	add(21, 1.5f, 1, 1, 0, VK_MULTIPLY, "*");
	add(22, 1.5f, 1, 1, 0, VK_SUBTRACT, "-");
	add(0, 2.5f, 1.5f, 1, 0, VK_TAB, "Tab");
	for (int i = 0; i < 12; i++) add(1.5f + i, 2.5f, 1, 1, static_cast<unsigned short>(0x10 + i), 0);
	if (ansi) {
		add(13.5f, 2.5f, 1.5f, 1, 0x2B, 0);
	}
	else {
		add(13.5f, 2.5f, 1.5f, 1, 0, VK_RETURN, "Enter");
		k.back().x2 = 13.75f;
		k.back().y2 = 3.5f;
		k.back().w2 = 1.25f;
		k.back().h2 = 1;
	}
	add(15.5f, 2.5f, 1, 1, 0, VK_DELETE, "Del");
	add(16.5f, 2.5f, 1, 1, 0, VK_END, "End");
	add(17.5f, 2.5f, 1, 1, 0, VK_NEXT, "Page\nDown");
	for (int i = 0; i < 3; i++) add(19.0f + i, 2.5f, 1, 1, 0, static_cast<unsigned short>(VK_NUMPAD7 + i));
	add(22, 2.5f, 1, 2, 0, VK_ADD, "+");
	add(0, 3.5f, 1.75f, 1, 0, VK_CAPITAL, "Caps\nLock", true);
	for (int i = 0; i < 11; i++) add(1.75f + i, 3.5f, 1, 1, static_cast<unsigned short>(0x1E + i), 0);
	if (ansi) add(12.75f, 3.5f, 2.25f, 1, 0, VK_RETURN, "Enter");
	else add(12.75f, 3.5f, 1, 1, 0x2B, 0);
	for (int i = 0; i < 3; i++) add(19.0f + i, 3.5f, 1, 1, 0, static_cast<unsigned short>(VK_NUMPAD4 + i));
	if (ansi) {
		add(0, 4.5f, 2.25f, 1, 0, VK_SHIFT, "Shift", true);
	}
	else {
		add(0, 4.5f, 1.25f, 1, 0, VK_SHIFT, "Shift", true);
		add(1.25f, 4.5f, 1, 1, 0x56, 0);
	}
	for (int i = 0; i < 10; i++) add(2.25f + i, 4.5f, 1, 1, static_cast<unsigned short>(0x2C + i), 0);
	add(12.25f, 4.5f, 2.75f, 1, 0, VK_SHIFT, "Shift", true);
	add(16.5f, 4.5f, 1, 1, 0, VK_UP);
	for (int i = 0; i < 3; i++) add(19.0f + i, 4.5f, 1, 1, 0, static_cast<unsigned short>(VK_NUMPAD1 + i));
	add(22, 4.5f, 1, 2, 0, VK_RETURN, "Enter");
	add(0, 5.5f, 1.25f, 1, 0, VK_CONTROL, "Ctrl", true);
	add(1.25f, 5.5f, 1.25f, 1, 0, VK_LWIN, "Win", true);
	add(2.5f, 5.5f, 1.25f, 1, 0, VK_MENU, "Alt", true);
	add(3.75f, 5.5f, 6.25f, 1, 0, VK_SPACE, "Space");
	add(10, 5.5f, 1.25f, 1, 0, VK_RMENU, "AltGr", true);
	add(11.25f, 5.5f, 1.25f, 1, 0, VK_RWIN, "Win", true);
	add(12.5f, 5.5f, 1.25f, 1, 0, VK_APPS, "Menu", true);
	add(13.75f, 5.5f, 1.25f, 1, 0, VK_CONTROL, "Ctrl", true);
	add(15.5f, 5.5f, 1, 1, 0, VK_LEFT);
	add(16.5f, 5.5f, 1, 1, 0, VK_DOWN);
	add(17.5f, 5.5f, 1, 1, 0, VK_RIGHT);
	add(19, 5.5f, 2, 1, 0, VK_NUMPAD0);
	add(21, 5.5f, 1, 1, 0, VK_DECIMAL, ".");
	return k;
}

unsigned short KbVk(const KbKey &key)
{
	if (key.vk) return key.vk;
	return static_cast<unsigned short>(MapVirtualKeyExW(key.scan, MAPVK_VSC_TO_VK_EX, ControlsLayout()));
}

std::string KbLabel(const KbKey &key)
{
	if (key.label) return key.label;
	const unsigned short vk = KbVk(key);
	if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return std::string(1, static_cast<char>('0' + vk - VK_NUMPAD0));
	return IsArrow(vk) ? "" : ControlsKeyLabel({vk, 0});
}

struct KeyUse {
	std::vector<int> general, orders;
	bool clash = false;
	int gridPos = -1;
	bool Used() const { return !general.empty() || !orders.empty() || gridPos >= 0; }
};

// Every key's uses, gathered in one pass over the rows: the keyboard asks for each of its keys up to four times on every frame.
struct KeyUses {
	std::map<std::pair<unsigned short, unsigned char>, KeyUse> byKey;
	bool grid = false;
	std::string gridKeys;
};

KeyUses UsesOf(const State &st)
{
	KeyUses uses;
	for (int i = 0; i < static_cast<int>(st.rows.size()); i++) {
		const ControlInfo &r = st.rows[i];
		if (r.order && st.grid) continue;
		for (int slot = 0; slot < 2; slot++) {
			const ControlKey k = KeyOf(r, slot);
			if (!k.vk) continue;
			KeyUse &u = uses.byKey[{k.vk, k.mods}];
			std::vector<int> &list = r.order ? u.orders : u.general;
			if (list.empty() || list.back() != i) list.push_back(i);
			if (st.clash[i * 2 + slot].row >= 0) u.clash = true;
		}
	}
	uses.grid = st.grid;
	if (st.grid) uses.gridKeys = ControlsGridKeys();
	return uses;
}

KeyUse UseOf(const KeyUses &uses, unsigned short vk, unsigned char mods)
{
	if (!vk) return KeyUse();
	const auto found = uses.byKey.find({vk, mods});
	KeyUse u = found == uses.byKey.end() ? KeyUse() : found->second;
	if (uses.grid && mods == 0 && vk >= 'A' && vk <= 'Z') {
		const size_t at = uses.gridKeys.find(static_cast<char>(vk));
		if (at != std::string::npos) u.gridPos = static_cast<int>(at);
	}
	return u;
}

// The mouse in a box of 1 x 1: its outline, a little narrower at the middle, and inside it, with a seam between them, its two buttons and
// what is left for the hand. The buttons are keys of the keyboard's, and are painted with the rest.
bool InMouseOutline(double x, double y)
{
	const double half = 0.5 - 0.025 * (1 + std::cos((y - 0.55) * 6.283185307));
	return std::pow(std::fabs(x - 0.5) / half, 2.7) + std::pow(std::fabs(y - 0.5) / 0.5, 2.7) <= 1;
}
bool InMouseFace(double x, double y) { return InMouseOutline(0.5 + (x - 0.5) * 1.022, 0.5 + (y - 0.5) * 1.013); }
double MouseSeam(double x) { return 0.40 + 0.10 * (x - 0.5) * (x - 0.5) * 4; }
bool InMouseLeft(double x, double y) { return InMouseFace(x, y) && y < MouseSeam(x) - 0.004 && x < 0.493; }
bool InMouseRight(double x, double y) { return InMouseFace(x, y) && y < MouseSeam(x) - 0.004 && x > 0.507; }
bool InMouseHand(double x, double y) { return InMouseFace(x, y) && y > MouseSeam(x) + 0.004; }

void PaintMouse(Painter &p, int x, int y, int w, int h)
{
	p.Shape(x, y + 3, w, h, InMouseOutline, pal::bg);
	p.Shape(x, y, w, h, InMouseOutline, pal::lineStrong);
	p.Shape(x, y, w, h, InMouseHand, pal::panel);
}

HFONT KeyFont(float s)
{
	static HFONT font = nullptr;
	static float scale = 0;
	if (font && scale == s) return font;
	if (font) DeleteObject(font);
	font = CreateFontW(-static_cast<int>(10 * s + 0.5f), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
		CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
	scale = s;
	return font;
}

struct KbOut {
	RECT box = {};
	int key = -1;
	ListGeom geom;
};

bool IsClick(unsigned short vk) { return vk == VK_LBUTTON || vk == VK_RBUTTON; }

void DrawKeyboardView(Painter &p, const State &st, const Layout &l, int mx, int my, int areaBottom, KbOut &out)
{
	const Metrics &m = MetricsFor(l.full);
	const int x0 = l.kbX, w0 = l.kbW, y0 = l.top, ctlH = m.controlH;
	const char *layers[] = {"No modifier", "Ctrl", "Shift", "Alt"};
	const int layerMods[] = {0, kKeyCtrl, kKeyShift, kKeyAlt};
	const int grow = l.full ? 20 : 0;
	const int lw[] = {p.ButtonWidth(layers[0], 150 + grow), p.ButtonWidth(layers[1], 70 + grow), p.ButtonWidth(layers[2], 80 + grow), p.ButtonWidth(layers[3], 70 + grow)};
	int lx = x0 + w0 - (l.full ? 0 : 10) - (lw[0] + lw[1] + lw[2] + lw[3]);
	for (int i = 0; i < 4; i++) {
		p.Button(lx, y0, lw[i], ctlH, layers[i], kKbLayer, layerMods[i], mx, my, true, st.layer == layerMods[i], 4);
		lx += lw[i];
	}
	struct Swatch {
		COLORREF face, edge;
		const char *text;
	};
	const Swatch kLegend[] = {{pal::red, pal::edgeHot, "Action"}, {RGB(62, 70, 44), RGB(120, 136, 84), "Commands"},
		{pal::selected, pal::lineStrong, "Free"}, {pal::selected, pal::bad, "Clash"}};
	int gx = x0 + (l.full ? 0 : 10);
	p.Font(3);
	for (const Swatch &sw : kLegend) {
		const int sy = y0 + (ctlH - 14) / 2;
		p.RoundBox(gx, sy, 16, 14, 4, sw.edge, sw.face);
		p.Text(gx + 22, y0, 100, ctlH, sw.text, pal::textDim);
		gx += 22 + p.TextWidth(sw.text) + 18;
	}

	const std::vector<KbKey> &keys = Keyboard();
	const KeyUses uses = UsesOf(st);
	const int ky = y0 + ctlH + (l.full ? 30 : 14);
	// As large as fits with room under it for what a key does.
	const int u = std::min({m.keyUnit, static_cast<int>((w0 - (l.full ? 32 : 8)) / kKeyboardW), static_cast<int>((areaBottom - ky - (l.full ? 180 : 0)) / 6.5f)});
	const int kx = x0 + (w0 - static_cast<int>(kKeyboardW * u)) / 2;
	const float keyFontScale = l.full ? std::min(1.4f, u / 43.0f) : std::min(1.0f, u / 35.0f);
	if (l.full) PaintGlassCard(p, x0, ky - 16, w0, static_cast<int>(6.5f * u) + 28);
	PaintMouse(p, kx + static_cast<int>(kMouse.x * u), ky + static_cast<int>(kMouse.y * u), static_cast<int>(kMouse.w * u), static_cast<int>(kMouse.h * u));
	int hover = -1;
	for (int i = 0; i < static_cast<int>(keys.size()); i++) {
		const KbKey &k = keys[i];
		const int x = kx + static_cast<int>(k.x * u), y = ky + static_cast<int>(k.y * u);
		const int w = static_cast<int>(k.w * u) - 4, h = static_cast<int>(k.h * u) - 4;
		const bool hov = !k.modifier && (p.Hover(x, y, w, h, mx, my) ||
			(k.w2 > 0 && p.Hover(kx + static_cast<int>(k.x2 * u), ky + static_cast<int>(k.y2 * u), static_cast<int>(k.w2 * u) - 4, static_cast<int>(k.h2 * u) - 4, mx, my)));
		if (hov) hover = i;
		const unsigned short vk = KbVk(k);
		const KeyUse use = k.modifier ? KeyUse() : UseOf(uses, vk, static_cast<unsigned char>(st.layer));
		bool other = false;
		for (int m : layerMods) {
			if (st.layer == 0 && m != 0 && !k.modifier && UseOf(uses, vk, static_cast<unsigned char>(m)).Used()) other = true;
		}
		COLORREF face = pal::selected, edge = pal::lineStrong, fg = pal::caption;
		if (k.modifier) {
			face = pal::panel;
			edge = pal::edge;
			fg = pal::edgeHot;
		}
		else if (!use.general.empty()) {
			face = pal::red;
			edge = pal::edgeHot;
			fg = pal::text;
		}
		else if (!use.orders.empty() || use.gridPos >= 0) {
			face = RGB(62, 70, 44);
			edge = RGB(120, 136, 84);
			fg = RGB(226, 232, 190);
		}
		if (use.clash) edge = pal::bad;
		const bool sel = st.kbSel == i;
		if (sel) edge = pal::text;
		if (hov && !sel) face = RGB(GetRValue(face) + 22, GetGValue(face) + 18, GetBValue(face) + 12);
		if (IsClick(vk)) {
			if (sel) face = RGB(GetRValue(face) + 34, GetGValue(face) + 30, GetBValue(face) + 26);
			p.Shape(kx + static_cast<int>(kMouse.x * u), ky + static_cast<int>(kMouse.y * u), static_cast<int>(kMouse.w * u), static_cast<int>(kMouse.h * u),
				vk == VK_LBUTTON ? InMouseLeft : InMouseRight, face);
			if (other) p.Ellipse(vk == VK_LBUTTON ? x + w - 12 : x + 6, y + h - 12, 5, 5, kSpecial);
			p.AddHit(x, y, w, h, kKbKey, i);
			continue;
		}
		if (sel) p.RoundBox(x - 3, y - 3, w + 6, h + 6, 9, pal::redText, pal::panel, 2);
		if (k.w2 > 0) {
			const int x2 = kx + static_cast<int>(k.x2 * u), y2 = ky + static_cast<int>(k.y2 * u);
			const int w2 = static_cast<int>(k.w2 * u) - 4, h2 = static_cast<int>(k.h2 * u) - 4;
			p.RoundRect(x, y + 2, w, h, 6, pal::bg);
			p.RoundRect(x2, y2 + 2, w2, h2, 6, pal::bg);
			p.RoundRect(x, y, w, h, 6, edge);
			p.RoundRect(x2, y2 - 8, w2, h2 + 8, 6, edge);
			p.RoundInside(x, y, w, h, 6, face);
			p.RoundInside(x2, y2 - 8, w2, h2 + 8, 6, face);
			p.RoundInside(x2, y + h - 9, w2, 12, 0, face);
		}
		else {
			const int round = vk == VK_MBUTTON ? w : 6;
			p.RoundRect(x, y + 2, w, h, round, pal::bg);
			p.RoundBox(x, y, w, h, round, edge, face);
		}
		// The ridges of the wheel.
		for (int ridge = -1; ridge <= 1 && vk == VK_MBUTTON; ridge++) p.Fill(x + w / 4, y + h / 2 + ridge * h / 6, w - w / 4 * 2, 2, fg);
		const std::string label = KbLabel(k);
		if (label.empty() && (IsArrow(vk) || vk == kVkWheelUp || vk == kVkWheelDown)) {
			ArrowGlyph(p, x + w / 2, y + h / 2, vk == kVkWheelUp ? VK_UP : vk == kVkWheelDown ? VK_DOWN : vk, fg);
		}
		else if (label.find('\n') != std::string::npos) {
			SelectObject(p.dc, KeyFont(p.s * keyFontScale));
			const size_t nl = label.find('\n');
			p.Text(x, y + 3, w, h / 2 - 2, label.substr(0, nl), fg, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);
			p.Text(x, y + h / 2 - 1, w, h / 2 - 2, label.substr(nl + 1), fg, DT_CENTER | DT_TOP | DT_SINGLELINE);
		}
		else {
			if (label.size() <= 2) p.Font(4);
			else SelectObject(p.dc, KeyFont(p.s * keyFontScale));
			p.Text(x, y, w, h, label, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		}
		const int dot = w < 24 ? 3 : 5;
		if (other) p.Ellipse(x + w - (w < 24 ? 5 : 9), y + (w < 24 ? 2 : 4), dot, dot, kSpecial);
		if (!k.modifier) {
			p.AddHit(x, y, w, h, kKbKey, i);
			if (k.w2 > 0) p.AddHit(kx + static_cast<int>(k.x2 * u), ky + static_cast<int>(k.y2 * u), static_cast<int>(k.w2 * u) - 4, static_cast<int>(k.h2 * u) - 4, kKbKey, i);
		}
	}

	const int bx = l.full ? x0 : x0 + 10, bw = l.full ? w0 : w0 - 20, dy = ky + static_cast<int>(6.5f * u) + (l.full ? 24 : 8), dh = areaBottom - dy;
	PaintGlassCard(p, bx, dy, bw, dh);
	static int lastHover = -1;
	const bool inBox = p.Hover(bx, dy, bw, dh, mx, my);
	if (hover >= 0) lastHover = hover;
	int shown = st.kbSel >= 0 ? st.kbSel : hover >= 0 ? hover : inBox && lastHover >= 0 ? lastHover : -1;
	if (shown >= static_cast<int>(keys.size())) shown = -1;
	out.box = {p.ox + p.S(bx), p.oy + p.S(dy), p.ox + p.S(bx + bw), p.oy + p.S(dy + dh)};
	out.key = shown;
	const int tx = bx + 16, tw = bw - 32;
	if (shown < 0) {
		p.Font(3);
		p.TextWrapped(tx, dy + 14, tw, dh - 20,
			"Hover over a key to see what it does, or click it to pin it. The dot in the corner means it also "
			"does something with Ctrl, Shift or Alt. Click any of its uses to jump to it in the list.", pal::textDim);
		return;
	}
	const KbKey &k = keys[shown];
	const unsigned short vk = KbVk(k);
	const KeyUse use = UseOf(uses, vk, static_cast<unsigned char>(st.layer));
	p.Font(1);
	const std::string title = ControlsKeyLabel({vk, static_cast<unsigned char>(st.layer)});
	p.Text(tx, dy + 8, tw, 26, title, pal::redText);
	const int titleW = p.TextWidth(title);
	std::string summary;
	if (!use.general.empty()) summary += std::to_string(use.general.size()) + (use.general.size() == 1 ? Tr(" action") : Tr(" actions"));
	if (!use.orders.empty()) summary += std::string(summary.empty() ? "" : "  ·  ") + std::to_string(use.orders.size()) + (use.orders.size() == 1 ? Tr(" command") : Tr(" commands"));
	if (use.gridPos >= 0) summary += std::string(summary.empty() ? "" : "  ·  ") + Tr("button ") + std::to_string(use.gridPos + 1) + Tr(" on the bar");
	p.Font(3);
	p.Text(tx + titleW + 14, dy + 8, tw - titleW - 14, 26, summary, pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	if (!use.Used()) {
		p.Text(tx, dy + 40, tw, 20, !IsClick(vk) ? "Free" : st.layer ? "On the map it is the game's: an action you give it takes its place." : "Selects and gives orders. With Ctrl, Shift or Alt it can have an action.", pal::textDim);
		return;
	}
	struct Item {
		std::string name, where;
		int row;
		COLORREF color;
	};
	std::vector<Item> items;
	for (int row : use.general) {
		const ControlInfo &r = st.rows[row];
		const bool clash = st.clash[row * 2].row >= 0 || st.clash[row * 2 + 1].row >= 0;
		items.push_back({r.name, ControlsPageName(r.page), row, clash ? pal::bad : pal::text});
	}
	for (int row : use.orders) {
		const ControlInfo &r = st.rows[row];
		items.push_back({r.name, r.section.empty() ? ControlsPageName(r.page) : r.section, row, RGB(226, 232, 190)});
	}
	const int top = dy + 40, viewH = dy + dh - 8 - top, itemH = m.itemH, colGap = 20;
	const int colW = (tw - 14 - colGap) / 2;
	const int rows = static_cast<int>((items.size() + 1) / 2), contentH = rows * itemH;
	const int maxScroll = std::max(0, contentH - viewH);
	const int scroll = st.kbScrollKey == shown ? std::max(0, std::min(st.kbList.scroll, maxScroll)) : 0;
	p.Clip(tx - 6, top, tw + 12, viewH);
	for (size_t i = 0; i < items.size(); i++) {
		const Item &it = items[i];
		const int ix = tx + static_cast<int>(i % 2) * (colW + colGap), iy = top + static_cast<int>(i / 2) * itemH - scroll;
		if (iy + itemH <= top || iy >= top + viewH) continue;
		const bool hov = p.Hover(ix - 6, std::max(iy, top), colW + 12, std::min(iy + itemH, top + viewH) - std::max(iy, top), mx, my);
		if (hov) p.Fill(ix - 6, iy, colW + 12, itemH, pal::raised);
		p.Font(0);
		const int nameW = std::min(colW - 40, p.TextWidth(it.name));
		p.Text(ix, iy, colW - 40 > 0 ? nameW : colW, itemH, it.name, hov ? pal::text : it.color, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		p.Font(3);
		p.Text(ix + nameW + 10, iy + 1, colW - nameW - 10, itemH, it.where, pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		const int ht = std::max(iy, top), hb = std::min(iy + itemH, top + viewH);
		if (hb > ht) p.AddHit(ix - 6, ht, colW + 12, hb - ht, kKbGo, it.row);
	}
	p.Unclip();
	ListState bar = st.kbList;
	bar.scroll = scroll;
	ScrollbarPaint(p, bx + bw - 12, top, viewH, contentH, viewH, bar, out.geom, mx, my);
}

void GoToRow(State &st, int row)
{
	if (row < 0 || row >= static_cast<int>(st.rows.size())) return;
	st.view = 0;
	st.search.clear();
	st.edit = EditState();
	st.page = st.rows[row].page;
	int y = 0;
	for (const Item &it : BuildView(st)) {
		if (!it.header && it.row == row) break;
		y += ItemHeight(st, it);
	}
	st.list.scroll = std::max(0, y - 80);
	st.flashRow = row;
	st.flashAt = GetTickCount();
}

}

void ControlsUiOpen()
{
	ControlsNoteLayout();
	std::lock_guard<std::mutex> lock(g_lock);
	g_s = State();
	g_s.open = true;
	Refresh(g_s);
	LogD("controls", "screen open (%d rows)", static_cast<int>(g_s.rows.size()));
}

void ControlsUiOpenInOptions()
{
	const std::vector<std::string> tabs = OptionsUiPageTitles();
	ControlsUiOpen();
	std::lock_guard<std::mutex> lock(g_lock);
	g_s.inOptions = true;
	g_s.optionTabs = tabs;
	if (g_kept.empty()) KeepNow(g_s);
}

bool ControlsUiChanged() { return g_changed; }

void ControlsUiKeep()
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_kept.empty()) return;
	// Still open after Apply, it goes on from here.
	if (g_s.open && g_s.inOptions) KeepNow(g_s);
	else g_kept.clear();
	g_changed = false;
	g_s.undo.clear();
}

void ControlsUiDiscard()
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_kept.empty()) return;
	if (g_changed) {
		ControlsRestore(g_kept);
		LogI("controls", "the changes not applied were taken away");
	}
	g_kept.clear();
	g_changed = false;
}

void ControlsUiOpenWayChoice()
{
	// The menu asks this on every tick: the file is read until it says yes.
	static bool asked = false;
	if (asked || *reinterpret_cast<void **>(addr::kGame) != nullptr) return;
	asked = ConfigWayAsked();
	if (asked) return;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_s.open) return;
	}
	ControlsUiOpen();
	std::lock_guard<std::mutex> lock(g_lock);
	g_s.choice = true;
	LogI("controls", "the way of playing's choice shown, the first time");
}

bool ControlsUiWayChoiceOpen()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_s.open && g_s.choice;
}

void ControlsUiLeaveWayChoice()
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (!g_s.open || !g_s.choice) return;
	g_s.open = g_s.choice = false;
	LogI("controls", "the way of playing's choice put off: the menu was left");
}

bool ControlsUiInOptions()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_s.open && g_s.inOptions;
}

bool ControlsUiNeedsDraw()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_s.open;
}

void ControlsUiClose()
{
	bool options = false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_s.open) return;
		g_s.open = false;
		options = g_s.inOptions;
		g_s.after = kNoAfter;
	}
	if (options) OptionsUiBack();
}

namespace {

void PaintHeader(Painter &p, const State &st, const Layout &l, int mx, int my)
{
	const bool keyboard = st.view == 1;
	std::vector<TabSpec> views = {{"List", kViewList, 0, !keyboard, true}, {"Keyboard", kViewKeys, 0, keyboard, true}};
	// As the options' last tab, the header is theirs: List and Keyboard go to the foot.
	const char *title = "Controls";
	if (st.inOptions) {
		title = "Options";
		views.clear();
		for (size_t i = 0; i < st.optionTabs.size(); i++) views.push_back({st.optionTabs[i], kOptionsTab, static_cast<int>(i), false, true});
		views.push_back({"Controls", kNone, 0, true, true});
	}
	int searchX = 0, searchY = 0, searchW = 0, searchH = 0;
	if (l.full) {
		UseScreenFonts(p);
		const ScreenLayout sl = ScreenLayoutFor(l.w, l.h);
		const int right = PaintHeaderActions(p, sl, {{"Back", kClose, true, true}}, mx, my);
		searchW = 360;
		searchH = kHeaderButtonH;
		searchX = right - 16 - searchW;
		searchY = sl.margin;
		PaintScreenTitle(p, sl, title, views, searchX - 16, mx, my);
	}
	else {
		PaintWindowCard(p, l.w, l.h);
		searchH = 30;
		if (st.inOptions) {
			searchW = l.navW;
			searchX = l.navX;
			searchY = l.top;
			PaintWindowHeading(p, l.w, title, std::string(), views, 0, mx, my);
		}
		else {
			searchW = 280;
			searchX = l.w - 24 - searchW;
			searchY = 22;
			PaintWindowHeading(p, l.w, title, std::string(), views, searchX - 12, mx, my, l.top - 6);
		}
	}
	PaintEditField(p, searchX, searchY, searchW, searchH, st.search, "Search action or key", st.searchFocus, false, st.edit, kSearchAction);
	if (!st.search.empty()) {
		const bool hov = p.Hover(searchX + searchW - 28, searchY, 28, searchH, mx, my);
		p.Font(1);
		p.Text(searchX + searchW - 28, searchY, 28, searchH, "×", hov ? pal::text : pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		p.AddHit(searchX + searchW - 28, searchY, 28, searchH, kClearSearch);
	}
}

// Where the banners over the list go: over the backdrop each one is a card as wide as the list's; in the window, a card inside its column.
struct Banner {
	int x, w, h, gap, segY, textY, textH;
	// From the top of one banner to what follows it.
	int stride;
};

const char *const kPingText = "Hold the key and click the map to mark that point for your allies.";
const char *const kClassicText = "As in the original game: the wheel goes through your heroes and Space opens the strategic map.";
const char *const kClassicLiveText = "As in the original game: the wheel goes through your heroes and Space opens the strategic map. With Ctrl, the wheel zooms in and out.";
const char *const kModernText = "The wheel zooms in and out, and Space goes to the next hero. With Shift, the wheel goes through your heroes.";
const char *const kLetterText = "Each command goes with its own letter: M to move, A to attack… Wherever its button is on the bar, the letter is the same.";
const char *const kPositionText = "Each key goes with a place on the bar: Q the first button, W the second… Whatever unit or building you have selected.";
// The example keys at the right of the command banner, and the room its text leaves them.
constexpr int kExampleKeyW = 44, kExampleKeyGap = 8, kExampleW = 5 * kExampleKeyW + 4 * kExampleKeyGap, kOrdersTextY = 46, kOrdersToggleH = 32;

// The game's own icons of the commands in the example, at rest (UI.pak: a 16-bit picture of the button at rest, lit and pressed, side by
// side), read once: stand ground, move, attack, patrol and detach, whose letters are S, M, A, P and D.
struct CommandIcon {
	std::vector<uint32_t> bgra;
	int w = 0, h = 0;
};

const std::vector<CommandIcon> &ExampleIcons()
{
	static std::vector<CommandIcon> icons;
	static bool tried = false;
	if (tried) return icons;
	tried = true;
	static const char *const kFiles[5] = {"STAND GROUND.BMP", "MOVE.BMP", "ATTACK.BMP", "PATROL.BMP", "DETACH.BMP"};
	const std::string path = winpath::GameDir() + "\\Packs\\UI.pak";
	std::vector<PakEntry> entries;
	if (!ReadPakIndex(path, entries)) {
		LogW("ui", "controls: UI.pak cannot be read, so the example has no icons");
		return icons;
	}
	GameFile pak(path);
	icons.resize(std::size(kFiles));
	for (size_t i = 0; i < std::size(kFiles); i++) {
		const PakEntry *entry = FindGameFile(entries, std::string("UI\\CMDBAR\\ACTIONS\\") + kFiles[i]);
		std::vector<uint8_t> b;
		if (!entry || !pak.Read(entry->offset, entry->size, b) || b.size() < 54 || b[0] != 'B' || b[1] != 'M') continue;
		const auto u16 = [&](size_t at) { return static_cast<uint32_t>(b[at] | b[at + 1] << 8); };
		const auto u32 = [&](size_t at) { return u16(at) | u16(at + 2) << 16; };
		const int w = static_cast<int>(u32(18)), h = static_cast<int>(u32(22)), side = std::min(w, h);
		const size_t data = u32(10), stride = (static_cast<size_t>(w) * 2 + 3) & ~static_cast<size_t>(3);
		if (u16(28) != 16 || u32(30) != 0 || side <= 0 || data + stride * h > b.size()) continue;
		CommandIcon &icon = icons[i];
		icon.w = icon.h = side;
		icon.bgra.resize(static_cast<size_t>(side) * side);
		for (int y = 0; y < side; y++) {
			// From the bottom up.
			const size_t row = data + stride * static_cast<size_t>(h - 1 - y);
			for (int x = 0; x < side; x++) {
				const uint32_t v = u16(row + 2 * static_cast<size_t>(x));
				const auto c = [&](int shift) { const uint32_t k = (v >> shift) & 31; return (k << 3) | (k >> 2); };
				icon.bgra[static_cast<size_t>(y) * side + x] = 0xff000000u | c(10) << 16 | c(5) << 8 | c(0);
			}
		}
	}
	return icons;
}

// The moving preview at the right of a banner with a choice, whose text leaves it the room.
constexpr int kWayPreviewW = 224, kWayPreviewH = 126;

int OrdersTextW(int bw) { return bw - 18 - kExampleW - 20 - 14; }

// The banners grow with their text, which is longer in some languages and wraps more on a narrow screen.
// `choice`: the text of a banner with a choice (PaintChoiceBanner), null for that of the commands.
Banner BannerFor(Painter &p, const Layout &l, const Metrics &m, const State &st, const char *choice, bool preview = false)
{
	Banner b;
	b.x = l.full ? l.listX - l.pad : l.listX + 8;
	b.w = l.full ? l.listW + 2 * l.pad : l.listW - 16;
	b.gap = l.full ? 16 : 8;
	b.h = m.bannerH - (l.full ? b.gap : 10);
	b.segY = 46;
	b.textY = b.segY + m.controlH + 8;
	p.Font(3);
	if (choice) b.h = std::max(b.h, b.textY + p.Measure(b.w - 28 - (preview ? kWayPreviewW + 20 : 0), choice) + 8);
	if (preview) b.h = std::max(b.h, kWayPreviewH + 24);
	else b.h = std::max(b.h, kOrdersTextY + p.Measure(OrdersTextW(b.w), st.grid ? kPositionText : kLetterText) + 6 + kOrdersToggleH);
	b.textH = b.h - b.textY - 6;
	b.stride = b.h + (l.full ? b.gap : 10);
	return b;
}

using ChoicePreview = void (*)(Painter &p, int x, int y, int w, int h, bool second);

// Two ways of something, one of them `chosen`: `action` with its number picks it. `preview` shows the chosen one.
void PaintChoiceBanner(Painter &p, const Layout &l, const Banner &b, const char *title, const char *const (&labels)[2], int action, int chosen,
	const char *text, int mx, int my, ChoicePreview preview)
{
	const Metrics &m = MetricsFor(l.full);
	const int bx = b.x, bw = b.w, by = l.top, bh = b.h;
	PaintGlassCard(p, bx, by, bw, bh);
	p.Font(1);
	p.Text(bx + 14, by + 8, bw - 28, 28, title, pal::text);
	int segW = l.full ? 150 : 120;
	for (const char *label : labels) segW = p.ButtonWidth(label, segW);
	segW = std::min(segW, (bw - 28) / 2);
	for (int i = 0; i < 2; i++) p.Button(bx + 14 + i * segW, by + b.segY, segW, m.controlH, labels[i], action, i, mx, my, true, chosen == i, 4);
	p.Font(3);
	const int textW = bw - 28 - (preview ? kWayPreviewW + 20 : 0);
	p.TextWrapped(bx + 14, by + b.textY, textW, b.textH, text, pal::textDim);
	if (preview) preview(p, bx + bw - 14 - kWayPreviewW, by + (bh - kWayPreviewH) / 2, kWayPreviewW, kWayPreviewH, chosen != 0);
}

void PaintPingBanner(Painter &p, const State &st, const Layout &l, const Banner &b, int mx, int my)
{
	static const char *const kLabels[kPingClickModes] = {"Alt + click", "Off"};
	PaintChoiceBanner(p, l, b, "Mark position with the mouse", kLabels, kPingMode, st.pingMode, kPingText, mx, my, optionsui::PaintPingPreview);
}

const char *WayText(const State &st) { return st.modern ? kModernText : ControlsLiveMap() ? kClassicLiveText : kClassicText; }

void PaintWayBanner(Painter &p, const State &st, const Layout &l, const Banner &b, int mx, int my)
{
	// In the order of the screen shown once (DrawWayChoice).
	static const char *const kLabels[2] = {"Modern", "Classic"};
	PaintChoiceBanner(p, l, b, "Way of playing", kLabels, kWayMode, st.modern ? 0 : 1, WayText(st), mx, my,
		[](Painter &on, int x, int y, int w, int h, bool classic) { optionsui::PaintWayPreview(on, x, y, w, h, !classic); });
}

void PaintOrdersBanner(Painter &p, const State &st, const Layout &l, const Banner &b, int mx, int my)
{
	const Metrics &m = MetricsFor(l.full);
	const int bx = b.x, bw = b.w, by = l.top, bh = b.h;
	PaintGlassCard(p, bx, by, bw, bh);
	p.Font(1);
	p.Text(bx + 14, by + 8, 220, 28, "Command keys", pal::text);
	const int seg1 = p.ButtonWidth("By letter", l.full ? 150 : 110), seg2 = p.ButtonWidth("By position on the bar", l.full ? 260 : 190);
	const int segX = bx + bw - 14 - seg1 - seg2;
	p.Button(segX, by + 8, seg1, m.controlH, "By letter", kModeLetter, 0, mx, my, true, !st.grid, 4);
	p.Button(segX + seg1, by + 8, seg2, m.controlH, "By position on the bar", kModePosition, 0, mx, my, true, st.grid, 4);
	const int bs = kExampleKeyW, gap = kExampleKeyGap, exX = bx + bw - 18 - kExampleW, exY = by + 50;
	const char *letters = st.grid ? "QWERT" : "SMAPD";
	for (int i = 0; i < 5; i++) {
		const int x = exX + i * (bs + gap);
		p.RoundBox(x, exY, bs, bs, 6, pal::lineStrong, pal::hairline);
		// As in the game: the icon, and the key on a plate at the bottom centre of the button.
		const int plateW = 16, plateH = 13, plateX = x + (bs - plateW) / 2, plateY = exY + bs - plateH;
		const std::vector<CommandIcon> &icons = ExampleIcons();
		if (static_cast<size_t>(i) < icons.size() && !icons[i].bgra.empty()) p.Image(x + 2, exY + 2, bs - 4, bs - 4, icons[i].bgra.data(), icons[i].w, icons[i].h);
		else p.Fill(x + 10, exY + 5, bs - 20, plateY - exY - 8, pal::lineStrong);
		// Without the letters on the bar, none here either.
		if (!st.barLetters) continue;
		p.RoundBox(plateX, plateY, plateW, plateH, 5, pal::edgeHot, pal::bg);
		SelectObject(p.dc, BrandFont(BrandFace::BodyBold, 10, p.s));
		p.Text(plateX, plateY, plateW, plateH, std::string(1, letters[i]), pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
	p.Font(3);
	if (st.grid) {
		for (int i = 0; i < 5; i++) {
			p.Text(exX + i * (bs + gap), exY + bs + 4, bs, 18, std::to_string(i + 1) + ".º", pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
	}
	const int tx = bx + 14, tw = OrdersTextW(bw), tgY = by + bh - kOrdersToggleH, tgW = 240;
	p.TextWrapped(tx, by + kOrdersTextY, tw, tgY - 6 - (by + kOrdersTextY), st.grid ? kPositionText : kLetterText, pal::textDim);
	const bool tgHov = p.Hover(tx, tgY, tgW, 22, mx, my);
	const int sw = Painter::kToggleW, swY = tgY + (22 - Painter::kToggleH) / 2;
	p.Toggle(tx, swY, st.barLetters, true, tgHov);
	p.Text(tx + sw + 8, tgY, tgW - sw - 8, 22, "Show the letter on each button", tgHov ? pal::text : st.barLetters ? pal::text : pal::textDim,
		DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	p.AddHit(tx, tgY, tgW, 22, kBarLetters);
}

// A question over the screen, in the dialog every screen has: as tall as its text, which is longer in some languages.
void PaintQuestion(Painter &p, const Layout &l, const std::string &title, const std::string &text, const std::string &detail,
	const std::vector<DialogButton> &answers, int mx, int my)
{
	const int w = 640, textTop = 64, gap = 10, inner = w - 2 * Dialog().pad;
	p.Font(0);
	const int textH = p.Measure(inner, text), detailH = p.Measure(inner, detail);
	const Dialog d = DialogBegin(p, l.w, l.h, w, textTop + textH + gap + detailH + 24 + 56, title);
	DialogText(p, d, textTop, text);
	DialogText(p, d, textTop + textH + gap, detail, pal::textDim);
	DialogButtons(p, d, answers, mx, my);
}

void PaintQuestions(Painter &p, const State &st, const Layout &l, int mx, int my)
{
	if (st.confirmResetAll) {
		PaintQuestion(p, l, "Reset controls", Tr("Put every key back as in the original game?"),
			Tr("Your keys and command modes go back to the game's. You can undo it for a few seconds."),
			{{"Reset", kResetAllYes, 0, true}, {"Cancel", kCancelPending}}, mx, my);
		return;
	}
	if (st.pend.row < 0 || st.pend.row >= static_cast<int>(st.rows.size()) || st.pendWith.empty()) return;
	const ControlInfo &r = st.rows[st.pend.row];
	const ControlInfo &o = st.rows[st.pendWith[0].row];
	std::string text = KeyText(st.pendKey) + Tr(" already belongs to «") + Shown(o.name) + "» (" + Where(o) + ")";
	if (st.pendWith.size() > 1) text += Tr(" and ") + std::to_string(st.pendWith.size() - 1) + Tr(" more");
	text += ".";
	std::vector<DialogButton> answers;
	if (CanSwap(st)) answers.push_back({"Swap keys", kSwap, 0, true});
	answers.push_back({"Use on both", kAssignAnyway});
	answers.push_back({"Cancel", kCancelPending});
	PaintQuestion(p, l, "Key already in use", text, Tr("For «") + Shown(r.name) + "»" + (st.pend.slot ? Tr(" as an alternative.") : "."), answers, mx, my);
}

struct ListOut {
	int maxScroll = 0;
	ListGeom geom;
};

ListOut PaintListView(Painter &p, const State &st, const Layout &l, int mx, int my)
{
	const Metrics &m = MetricsFor(l.full);
	const int listBottom = l.listBottom;
	if (l.full) PaintGlassCard(p, l.navX - l.pad, l.top, l.navW + 2 * l.pad, listBottom + l.pad - l.top);
	else p.Fill(l.listX - 8, l.top, 1, listBottom - l.top, pal::hairline);
	DrawNav(p, st, l, mx, my);

	const bool ordersBanner = st.search.empty() && ControlsPageIsOrders(st.page);
	const bool pingBanner = st.search.empty() && st.page == kPageMod;
	const bool wayBanner = st.search.empty() && st.page == kPageCamera;
	const bool banner = ordersBanner || pingBanner || wayBanner;
	const Banner b = BannerFor(p, l, m, st, pingBanner ? kPingText : wayBanner ? WayText(st) : nullptr, pingBanner || wayBanner);
	if (wayBanner) PaintWayBanner(p, st, l, b, mx, my);
	if (pingBanner) PaintPingBanner(p, st, l, b, mx, my);
	if (ordersBanner) PaintOrdersBanner(p, st, l, b, mx, my);

	const Columns cols = Cols(l);
	int colsY = l.top + (banner ? b.stride : 0);
	if (l.full) {
		const int cardTop = l.top + (banner ? b.stride : 0);
		PaintGlassCard(p, l.listX - l.pad, cardTop, l.listW + 2 * l.pad, listBottom + l.pad - cardTop);
		colsY = cardTop + 8;
	}
	p.Font(4);
	p.Text(cols.name, colsY, 200, m.colsH, "Action", pal::caption);
	p.Text(cols.cell0, colsY, m.cellW, m.colsH, "Key", pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	p.Text(cols.cell1, colsY, m.cellW, m.colsH, "Alternative", pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

	const std::vector<Item> view = BuildView(st);
	const int listTop = colsY + m.colsH;
	const int listH = listBottom - listTop;
	const int contentH = ViewHeight(st, view);
	ListOut out;
	out.maxScroll = std::max(0, contentH - listH);
	const int scroll = std::max(0, std::min(st.list.scroll, out.maxScroll));
	p.Clip(l.listX, listTop, l.listW, listH);
	int y = listTop - scroll;
	for (const Item &it : view) {
		if (it.header) {
			if (y + m.headerH > listTop && y < listBottom) {
				p.Font(4);
				p.TextCaps(l.listX + 10, y + 6, l.listW - 40, m.headerH - 6, it.label, pal::redText, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 2);
				p.Fill(l.listX + 10, y + m.headerH - 2, l.listW - 28, 1, pal::lineStrong);
			}
		}
		else {
			DrawRow(p, st, l, it.row, y, listTop, listBottom, mx, my);
		}
		y += ItemHeight(st, it);
	}
	if (view.empty()) {
		PaintEmptyState(p, l.listX, listTop, l.listW, listH,
			st.search.empty() ? Tr("The game's commands could not be read (see the log in Logs\\imperivm).") : Tr("Nothing matches «") + st.search + "».");
	}
	p.Unclip();
	ListState bar = st.list;
	bar.scroll = scroll;
	ScrollbarPaint(p, l.listX + l.listW - 8, listTop, listH, contentH, listH, bar, out.geom, mx, my);
	return out;
}

// List and Keyboard side by side, ending at right, as the options' own segments.
void PaintViewSwitch(Painter &p, const State &st, int right, int y, int h, int segW, int mx, int my)
{
	const char *const labels[] = {"List", "Keyboard"};
	const int x = right - 2 * segW;
	for (int i = 0; i < 2; i++) {
		const int bx = x + i * segW;
		const bool on = st.view == i, hot = !on && p.Hover(bx, y, segW, h, mx, my);
		p.WellSegment(bx, y, segW, h, on, hot);
		p.Font(0);
		p.Text(bx, y, segW, h, labels[i], on || hot ? pal::text : pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		if (!on) p.AddHit(bx, y, segW, h, i ? kViewKeys : kViewList, 0);
	}
}

// As the options' tab: their foot (optionsui_view.cpp), with this screen's own buttons between.
void PaintOptionsFooter(Painter &p, const State &st, const Layout &l, bool canUndo, int mx, int my)
{
	const int by = l.buttonY, bh = l.buttonH, gap = l.full ? 12 : 8;
	const bool changed = ControlsUiChanged() || OptionsUiChanged();
	int right = l.full ? l.listX + l.listW + l.pad : l.w - 24;
	const auto place = [&](int w, const char *label, int action, bool enabled, bool strong) {
		right -= w;
		p.Button(right, by, w, bh, label, action, 0, mx, my, enabled, strong);
		right -= l.full ? 12 : 10;
	};
	place(l.full ? 200 : 136, "OK", kAccept, true, true);
	place(l.full ? 170 : 112, "Apply", kApply, changed, false);
	if (!l.full) place(112, "Cancel", kClose, true, false);

	int left = l.full ? l.navX - l.pad : 24;
	// On a narrow screen everything between is narrower.
	const bool tight = right - left < 1100;
	const int least = !l.full ? 84 : tight ? 104 : 170, font = l.full && !tight ? 0 : 3;
	const std::pair<const char *, int> own[] = {{"Export", kCopyConfig}, {"Import", kPasteConfig}, {"Reset", kResetAll}};
	for (const auto &b : own) {
		const int w = p.ButtonWidth(b.first, least, font);
		p.Button(left, by, w, bh, b.first, b.second, 0, mx, my, true, false, font);
		left += w + gap;
	}
	const int segW = !l.full ? 76 : tight ? 100 : 150;
	PaintViewSwitch(p, st, left + 2 * segW, by, bh, segW, mx, my);
	left += 2 * segW + gap;
	const int undoFont = l.full && !tight ? 1 : 4, undoW = canUndo ? p.ButtonWidth("Undo", least, undoFont) : 0;
	if (changed) {
		p.Font(3);
		const int w = p.TextWidth("Changes not applied") + 4;
		// Where both do not fit, the text waits for Undo to go.
		if (right - w - 20 - (canUndo ? undoW + gap : 0) >= left) {
			p.Diamond(right - w - 12, by + bh / 2, l.full ? 5 : 4, pal::redText);
			p.Text(right - w, by, w, bh, "Changes not applied", pal::redText);
			right -= w + 20 + gap;
		}
	}
	if (canUndo) p.Button(right - undoW, by, undoW, bh, "Undo", kUndo, 0, mx, my, true, false, undoFont);
}

void PaintFooter(Painter &p, const State &st, const Layout &l, int mx, int my)
{
	const int fy = l.footerY, by = l.buttonY, bh = l.buttonH;
	const bool canUndo = !st.undo.empty() && GetTickCount() - st.undoAt < kUndoMs;
	if (st.inOptions) {
		if (!l.full) p.Fill(18, fy, l.w - 36, 1, pal::lineStrong);
		PaintOptionsFooter(p, st, l, canUndo, mx, my);
		return;
	}
	if (l.full) {
		// Back, at the top right, closes the screen.
		const int bx = l.navX - l.pad, bw = 170, gap = 12;
		p.Button(bx, by, bw, bh, "Export", kCopyConfig, 0, mx, my, true, false, 0);
		p.Button(bx + bw + gap, by, bw, bh, "Import", kPasteConfig, 0, mx, my, true, false, 0);
		p.Button(bx + (bw + gap) * 2, by, bw, bh, "Reset", kResetAll, 0, mx, my, true, false, 0);
		const int right = l.listX + l.listW + l.pad;
		if (canUndo) p.Button(right - bw, by, bw, bh, "Undo", kUndo, 0, mx, my);
	}
	else {
		p.Fill(16, fy + 2, l.w - 32, 1, pal::hairline);
		p.Button(24, by, 96, bh, "Export", kCopyConfig, 0, mx, my, true, false, 3);
		p.Button(24 + 96 + 8, by, 96, bh, "Import", kPasteConfig, 0, mx, my, true, false, 3);
		p.Button(24 + (96 + 8) * 2, by, p.ButtonWidth("Reset", 96, 3), bh, "Reset", kResetAll, 0, mx, my, true, false, 3);
		p.Button(l.w - 24 - 130, by, 130, bh, "Close", kClose, 0, mx, my, true, true);
		const int right = l.w - 24 - 130 - 12;
		const int undoW = p.ButtonWidth("Undo", 110);
		if (canUndo) p.Button(right - undoW, by, undoW, bh, "Undo", kUndo, 0, mx, my, true, false, 4);
	}
}

std::string HoverStatus(const State &st, const std::vector<Hit> &hits, int mx, int my, COLORREF &color)
{
	std::string status;
	if (st.capture.row >= 0 || Asking(st)) return status;
	const POINT pt = {mx, my};
	for (const Hit &hh : hits) {
		if (!PtInRect(&hh.r, pt)) continue;
		if (hh.action == kCell && hh.arg >= 0 && hh.arg < static_cast<int>(st.clash.size()) && st.clash[hh.arg].row >= 0) {
			const ControlInfo &o = st.rows[st.clash[hh.arg].row];
			status = Tr("Clashes with «") + Shown(o.name) + "» (" + Where(o) + Tr("): only one of the two will work.");
			color = pal::bad;
		}
		else if (hh.action == kCell && hh.arg >= 0 && hh.arg / 2 < static_cast<int>(st.rows.size()) && KeyOf(st.rows[hh.arg / 2], hh.arg % 2).vk) {
			status = "Click: change  ·  Right-click: remove";
		}
		else if (hh.action == kCopyConfig) {
			status = "Copies your controls as text so you can pass them to another player.";
		}
		else if (hh.action == kPasteConfig) {
			status = "Loads the controls you copied from another player.";
		}
		else if (hh.action == kResetAll) {
			status = "Puts every key back as in the original game.";
		}
		else if (hh.action == kRowReset && hh.arg >= 0 && hh.arg < static_cast<int>(st.rows.size())) {
			status = Tr("Back to the game's key: ") + KeyText(st.rows[hh.arg].def) + ".";
		}
	}
	return status;
}

// The tip waits until the mouse has rested half a second on the same control.
bool HoverSettled(const std::vector<Hit> &hits, int mx, int my)
{
	static int lastAction = -1, lastArg = 0;
	static DWORD since = 0;
	const Hit *top = TopHit(hits, {mx, my});
	const int action = top ? top->action : -1, arg = top ? top->arg : 0;
	if (action != lastAction || arg != lastArg) {
		lastAction = action;
		lastArg = arg;
		since = GetTickCount();
	}
	return GetTickCount() - since >= 500;
}

void PaintStatus(Painter &p, const State &st, const Layout &l)
{
	if (st.status.empty() || GetTickCount() - st.statusAt >= 5000) return;
	p.Font(3);
	const int maxW = 600;
	const int tw = std::min(maxW - 40, p.TextWidth(st.status));
	const int th = p.Measure(tw, st.status);
	const int bw = tw + 40, bh = th + 20, bx = (l.w - bw) / 2, by = l.footerY - 8 - 12 - bh;
	p.Fill(bx, by, bw, bh, pal::panel);
	p.Frame(bx, by, bw, bh, st.statusBad ? pal::bad : pal::edge);
	p.TextWrapped(bx + 20, by + 10, tw + 4, th + 2, st.status, st.statusBad ? pal::body : pal::text);
}

void PaintHoverTip(Painter &p, const Layout &l, const std::string &status, COLORREF color, int mx, int my, int ox, int oy, float s)
{
	const int x = static_cast<int>((mx - ox) / s) + 14, y = static_cast<int>((my - oy) / s) + 20;
	PaintTipBox(p, x, y, 28, std::string(), pal::redText, {{status, color == pal::bad ? pal::body : pal::text}}, l.w, l.h);
}

void PaintCaptureTip(Painter &p, const Layout &l)
{
	const std::string tip = "Key or mouse button  ·  Esc cancels";
	p.Font(3);
	const int bw = p.TextWidth(tip) + 24, bh = 26;
	const int right = g_captureCell.right;
	const int bx = std::min(right, l.w - 12) - bw;
	const bool below = g_captureCell.bottom + 8 + bh < l.listBottom;
	const int by = below ? g_captureCell.bottom + 8 : g_captureCell.top - 8 - bh;
	p.Fill(bx, by, bw, bh, pal::panel);
	p.Frame(bx, by, bw, bh, pal::edge);
	p.Text(bx, by, bw, bh, tip, pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

}

namespace {

// The first time: the two ways of playing side by side, each moving, the one in use lit; a click on one keeps it.
constexpr int kChoiceW = 900, kChoiceH = 500, kChoicePad = 28, kChoiceGap = 20, kChoiceTop = 84, kChoiceFooterH = 64;
const char *const kChoiceModernLine = "The mouse wheel zooms the camera in and out, and Space takes you from one hero to the next.";
const char *const kChoiceClassicLine = "As in the original game: the mouse wheel takes you from one hero to the next, and Space opens the strategic map.";

void DrawWayChoice(PanelRender &r, const State &st)
{
	if (!BeginWindow(r, kChoiceW, kChoiceH)) return;
	Painter &p = r.p;
	const int mx = st.mx, my = st.my;
	PaintWindowCard(p, kChoiceW, kChoiceH);
	PaintWindowTitle(p, kChoicePad, 18, kChoiceW - 2 * kChoicePad, 50, "Way of playing");
	const int cardW = (kChoiceW - 2 * kChoicePad - kChoiceGap) / 2, cardH = kChoiceH - kChoiceTop - kChoiceFooterH;
	const int shotW = cardW - 24, shotH = shotW * 9 / 16;
	for (int i = 0; i < 2; i++) {
		const bool zoom = i == 0;
		const int x = kChoicePad + i * (cardW + kChoiceGap), y = kChoiceTop;
		const bool hover = p.Hover(x, y, cardW, cardH, mx, my), current = st.modern == zoom;
		p.RoundBox(x, y, cardW, cardH, 8, hover ? pal::redText : current ? pal::red : pal::edge, hover ? pal::raised : pal::panel);
		optionsui::PaintWayPreview(p, x + 12, y + 12, shotW, shotH, zoom);
		p.Font(1);
		p.Text(x + 14, y + 12 + shotH + 10, cardW - 28, 28, zoom ? "Modern" : "Classic", current || hover ? pal::text : pal::textDim);
		p.Font(3);
		p.TextWrapped(x + 14, y + 12 + shotH + 40, cardW - 28, cardH - shotH - 56, zoom ? kChoiceModernLine : kChoiceClassicLine, pal::textDim);
		p.AddHit(x, y, cardW, cardH, kWayPick, zoom ? 1 : 0);
	}
	// Leaves it as it is, as Esc does.
	const int skipW = p.ButtonWidth("Skip", 140);
	p.Font(3);
	p.Text(kChoicePad, kChoiceH - kChoiceFooterH + 14, kChoiceW - 2 * kChoicePad - skipW - 20, 38, "You can change it whenever you want in Options > Controls.", pal::textDim);
	p.Button(kChoiceW - kChoicePad - skipW, kChoiceH - kChoiceFooterH + 14, skipW, 38, "Skip", kWaySkip, 0, mx, my, true, false, 4);
}

}

void ControlsUiDraw(uint32_t *buf, int w, int h)
{
	State st;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_s.open) return;
		st = g_s;
	}
	PanelRender r(g_canvas, buf, w, h);
	if (st.choice) {
		DrawWayChoice(r, st);
		r.End();
		std::lock_guard<std::mutex> lock(g_lock);
		g_s.hits = std::move(r.hits);
		g_s.panel = {r.ox, r.oy, r.ox + r.pw, r.oy + r.ph};
		return;
	}
	// Over a running game the screen stays a window, so the map shows around it.
	Layout l;
	if (*reinterpret_cast<void **>(addr::kGame) == nullptr) {
		const ScreenView view = ScreenViewFor(w, h);
		if (!BeginFullScreen(r, view, "controls")) return;
		l = LayoutFor(true, view.w, view.h);
	}
	else if (st.inOptions) {
		if (!BeginWindow(r, kOptionsW, kOptionsH, kOptionsMargin)) return;
		l = LayoutFor(false, kOptionsW, kOptionsH, true);
	}
	else if (!BeginWindow(r, kW, kH)) return;
	st.full = l.full;
	r.Focus(st.tabAction, st.tabArg);
	Painter &p = r.p;
	std::vector<Hit> &hits = r.hits;
	const int mx = st.mx, my = st.my;

	// Nothing under a question lights up with the mouse.
	p.noHover = Asking(st);
	PaintHeader(p, st, l, mx, my);
	g_captureCell = {};
	ListOut list;
	KbOut kb;
	if (st.view == 1) DrawKeyboardView(p, st, l, mx, my, l.listBottom + l.pad, kb);
	else list = PaintListView(p, st, l, mx, my);
	PaintFooter(p, st, l, mx, my);
	COLORREF statusColor = pal::text;
	std::string status = HoverStatus(st, hits, mx, my, statusColor);
	if (Asking(st)) PaintQuestions(p, st, l, mx, my);
	else PaintStatus(p, st, l);
	if (!HoverSettled(hits, mx, my)) status.clear();
	if (!status.empty()) PaintHoverTip(p, l, status, statusColor, mx, my, r.ox, r.oy, r.s);
	if (st.capture.row >= 0 && g_captureCell.right > g_captureCell.left) PaintCaptureTip(p, l);

	r.End();
	std::lock_guard<std::mutex> lock(g_lock);
	g_s.hits = std::move(hits);
	g_s.panel = {r.ox, r.oy, r.ox + r.pw, r.oy + r.ph};
	g_s.full = l.full;
	g_s.listGeom = list.geom;
	if (g_s.list.scroll > list.maxScroll) g_s.list.scroll = list.maxScroll;
	g_s.kbBox = kb.box;
	g_s.kbGeom = kb.geom;
	if (g_s.kbScrollKey != kb.key) {
		g_s.kbScrollKey = kb.key;
		g_s.kbList.scroll = 0;
	}
}

namespace {

int HitAt(const State &st, POINT pt, int &arg)
{
	const Hit *hit = TopHit(st.hits, pt);
	arg = hit ? hit->arg : 0;
	return hit ? hit->action : kNone;
}

unsigned char Mods()
{
	unsigned char m = 0;
	if (KeyHeld(VK_CONTROL)) m |= kKeyCtrl;
	if (KeyHeld(VK_SHIFT)) m |= kKeyShift;
	if (KeyHeld(VK_MENU)) m |= kKeyAlt;
	return m;
}

bool IsModifier(WPARAM vk)
{
	return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LCONTROL ||
		vk == VK_RCONTROL || vk == VK_LMENU || vk == VK_RMENU || vk == VK_LWIN || vk == VK_RWIN;
}

// A button of the mouse for the cell that waits for a key: alone it says why not, and the cell goes on waiting.
void TryClick(State &st, unsigned short vk)
{
	const Ref at = st.capture;
	TryAssign(st, at, {vk, Mods()});
	if (!Mods()) st.capture = at;
}

Ref CellRef(int arg)
{
	return {arg / 2, arg % 2};
}

void SetGrid(State &st, bool on)
{
	if (on == st.grid) return;
	BeginChange(st);
	ControlsSetGridMode(on);
	st.capture = Ref();
	Refresh(st);
	if (!on) return;
	const std::string keys = ControlsGridKeys();
	for (const ControlInfo &r : st.rows) {
		if (r.order || r.context != 0) continue;
		for (int s = 0; s < 2; s++) {
			const ControlKey k = KeyOf(r, s);
			if (!k.vk || k.mods || keys.find(static_cast<char>(k.vk)) == std::string::npos) continue;
			if (r.withOrders && k == r.def) continue;
			SetStatus(st, Tr("Heads up: the ") + KeyText(k) + Tr(" is «") + Shown(r.name) + "».", true);
			return;
		}
	}
}

// Closed by Back, Close or Escape: as the options' last tab, the options close with it, as their own Back does.
void Leave(State &st)
{
	st.open = false;
	if (st.inOptions) st.after = kAfterBack;
}

void Activate(State &st, int action, int arg, POINT pt)
{
	if (action == kSearchAction) action = kSearchField;
	st.status.clear();
	KeepFirst(st);
	if (action == kCopyConfig || action == kPasteConfig) {
		if (Asking(st)) return;
		if (action == kCopyConfig) {
			const std::string text = ControlsExport();
			if (text.empty()) {
				SetStatus(st, "You have the game's keys: there's nothing to export.", false);
			}
			else {
				ClipboardSet(text);
				SetStatus(st, "Controls exported: they're copied, ready to paste in Discord.", false);
			}
		}
		else {
			const std::string text = ClipboardText();
			const std::string undo = ControlsSnapshot();
			if (!ControlsImport(text)) {
				SetStatus(st, "To import, first copy the controls someone sent you.", true);
			}
			else {
				st.undo = undo;
				st.undoAt = GetTickCount();
				Refresh(st);
				SetStatus(st, "Controls imported. If you don't like them, Undo.", false);
			}
		}
		return;
	}
	if (st.pend.row >= 0 && action != kSwap && action != kAssignAnyway && action != kCancelPending) return;
	if (st.confirmResetAll && action != kResetAllYes && action != kCancelPending) return;
	if (action != kSearchField) st.searchFocus = false;
	const bool sameCell = action == kCell && CellRef(arg).row == st.capture.row && CellRef(arg).slot == st.capture.slot;
	if (st.capture.row >= 0 && !sameCell) st.capture = Ref();
	switch (action) {
	case kClose:
		Leave(st);
		break;
	case kApply:
		st.after = kAfterApply;
		break;
	case kAccept:
		st.open = false;
		st.after = kAfterAccept;
		break;
	case kOptionsTab:
		st.open = false;
		st.after = arg;
		break;
	case kNav:
		st.page = arg;
		st.list.scroll = 0;
		st.search.clear();
		st.edit = EditState();
		break;
	case kCell:
		st.capture = sameCell ? Ref() : CellRef(arg);
		st.status.clear();
		break;
	case kRowReset:
		if (arg >= 0 && arg < static_cast<int>(st.rows.size())) {
			const ControlInfo r = st.rows[arg];
			std::vector<Ref> with = ClashesFor(st, arg, 0, r.def);
			if (!with.empty() && r.def.vk) {
				st.pend = {arg, 0};
				st.pendKey = r.def;
				st.pendWith = with;
				st.pendReset = true;
				break;
			}
			ResetToGame(st, r);
		}
		break;
	case kSearchField: {
		st.view = 0;
		st.searchFocus = true;
		FieldGeom geom;
		if (FieldGet(kSearchAction, geom)) st.edit.caret = st.edit.anchor = EditIndexAt(geom, st.search, pt.x);
		else EditToEnd(st.search, st.edit);
		break;
	}
	case kClearSearch:
		ClearSearch(st);
		break;
	case kSwap: {
		const Ref at = st.pend, other = st.pendWith[0];
		const ControlKey old = KeyOf(st.rows[at.row], at.slot), k = st.pendKey;
		const ControlInfo r = st.rows[at.row], o = st.rows[other.row];
		const bool reset = st.pendReset;
		st.pend = Ref();
		st.pendReset = false;
		BeginChange(st);
		AssignKey(o, other.slot, old);
		if (reset) ResetRow(r);
		else AssignKey(r, at.slot, k);
		Refresh(st);
		break;
	}
	case kAssignAnyway: {
		const Ref at = st.pend;
		st.pend = Ref();
		if (st.pendReset) {
			st.pendReset = false;
			ResetToGame(st, st.rows[at.row]);
			break;
		}
		Commit(st, at, st.pendKey);
		break;
	}
	case kCancelPending:
		st.pend = Ref();
		st.pendReset = false;
		st.confirmResetAll = false;
		break;
	case kResetAll:
		st.confirmResetAll = true;
		break;
	case kResetAllYes:
		st.confirmResetAll = false;
		BeginChange(st);
		ControlsResetAll();
		Refresh(st);
		break;
	case kModeLetter:
	case kModePosition:
		SetGrid(st, action == kModePosition);
		break;
	case kViewList:
		st.view = 0;
		break;
	case kViewKeys:
		st.view = 1;
		st.capture = Ref();
		break;
	case kKbLayer:
		st.layer = arg;
		break;
	case kKbKey:
		st.kbSel = st.kbSel == arg ? -1 : arg;
		break;
	case kKbGo:
		GoToRow(st, arg);
		break;
	case kPingMode:
		ControlsSetPingClickMode(arg);
		Refresh(st);
		break;
	case kWayMode:
		if ((arg == 0) == st.modern) break;
		SetWay(st, arg == 0);
		st.capture = Ref();
		break;
	case kBarLetters:
		ControlsSetBarLetters(!st.barLetters);
		Refresh(st);
		break;
	case kUndo:
		if (!st.undo.empty()) {
			ControlsRestore(st.undo);
			st.undo.clear();
			Refresh(st);
		}
		break;
	default:
		break;
	}
}

void Click(State &st, POINT pt)
{
	int arg = 0;
	const int action = HitAt(st, pt, arg);
	Activate(st, action, arg, pt);
}

bool TabAllowed(const State &st, int a)
{
	if (a == kNone) return false;
	if (st.pend.row >= 0) return a == kSwap || a == kAssignAnyway || a == kCancelPending;
	if (st.confirmResetAll) return a == kResetAllYes || a == kCancelPending;
	return true;
}

void TabStep(State &st, bool back)
{
	FocusItem cur = {st.tabAction, st.tabArg};
	if (st.searchFocus) cur = {kSearchAction, 0};
	const FocusItem next = FocusStep(FocusOrder(st.hits, [&](int a) { return !TabAllowed(st, a); }), cur, back);
	if (next.action < 0) return;
	st.searchFocus = false;
	st.tabAction = next.action;
	st.tabArg = next.arg;
	if (next.action == kSearchAction) {
		st.searchFocus = true;
		st.tabAction = -1;
		EditSelectAll(st.search, st.edit);
	}
}

void MoveRow(State &st, int delta)
{
	const bool cell = st.tabAction == kCell;
	if (!cell && st.tabAction != kRowReset) return;
	const int row = cell ? st.tabArg / 2 : st.tabArg, slot = cell ? st.tabArg % 2 : 0;
	std::vector<std::pair<int, int>> rows;
	int y = 0;
	for (const Item &it : BuildView(st)) {
		if (it.header) {
			y += MetricsFor(st.full).headerH;
			continue;
		}
		// The mouse's own have no cell to stop at.
		if (st.rows[it.row].gesture.empty()) rows.push_back({it.row, y});
		y += ItemHeight(st, it);
	}
	int at = -1;
	for (size_t i = 0; i < rows.size(); i++) {
		if (rows[i].first == row) at = static_cast<int>(i);
	}
	if (at < 0) return;
	const int to = std::max(0, std::min(static_cast<int>(rows.size()) - 1, at + delta));
	const int newRow = rows[to].first, top = rows[to].second, height = RowHeight(MetricsFor(st.full), st.rows[newRow]);
	st.tabArg = cell ? newRow * 2 + slot : newRow;
	if (top < st.list.scroll) st.list.scroll = top;
	else if (top + height > st.list.scroll + st.listGeom.visible) st.list.scroll = top + height - st.listGeom.visible;
	st.list.scroll = std::max(0, std::min(st.list.scroll, st.listGeom.maxScroll));
}

void KeyActivate(State &st, bool space)
{
	for (const Hit &h : st.hits) {
		if (h.action != st.tabAction || h.arg != st.tabArg) continue;
		const POINT center = {(h.r.left + h.r.right) / 2, (h.r.top + h.r.bottom) / 2};
		const int action = st.tabAction, arg = st.tabArg;
		Activate(st, action, arg, center);
		if (space) st.eatChar = true;
		return;
	}
}

}

static bool HandleLocked(UINT msg, WPARAM wp, LPARAM lp)
{
	std::lock_guard<std::mutex> lock(g_lock);
	State &st = g_s;
	if (!st.open) return false;
	if (st.choice) {
		// Nothing under it takes the mouse or the keys; Esc leaves it as it is.
		switch (msg) {
		case WM_MOUSEMOVE: {
			const POINT at = PointOf(lp);
			st.mx = at.x;
			st.my = at.y;
			return false;
		}
		case WM_LBUTTONDOWN: {
			int arg = 0;
			const int hit = HitAt(st, PointOf(lp), arg);
			if (hit == kWaySkip) {
				ConfigSetWayAsked();
				st.open = st.choice = false;
				LogI("controls", "the way of playing's choice skipped, as it was");
				return true;
			}
			if (hit != kWayPick) return true;
			ControlsSetModern(arg != 0);
			ConfigSetWayAsked();
			st.open = st.choice = false;
			LogI("controls", "the way of playing chosen at the start: %s", arg ? "modern" : "classic");
			return true;
		}
		case WM_KEYDOWN:
			if (wp == VK_ESCAPE) {
				ConfigSetWayAsked();
				st.open = st.choice = false;
				LogI("controls", "the way of playing's choice closed, as it was");
			}
			return true;
		case WM_LBUTTONUP:
		case WM_LBUTTONDBLCLK:
		case WM_RBUTTONDOWN:
		case WM_RBUTTONUP:
		case WM_MBUTTONDOWN:
		case WM_MBUTTONUP:
		case WM_MOUSEWHEEL:
		case WM_KEYUP:
		case WM_CHAR:
			return true;
		default:
			return false;
		}
	}
	switch (msg) {
	case WM_MOUSEMOVE: {
		const POINT at = PointOf(lp);
		st.mx = at.x;
		st.my = at.y;
		ListMove(st.list, st.listGeom, at);
		ListMove(st.kbList, st.kbGeom, at);
		if (st.edit.dragging && st.searchFocus) {
			FieldGeom geom;
			if (FieldGet(kSearchAction, geom)) st.edit.caret = EditIndexAt(geom, st.search, st.mx);
		}
		return false;
	}
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
		{
			const POINT at = PointOf(lp);
			st.tabAction = -1;
			int cell = 0;
			if (st.capture.row >= 0 && (Mods() || (HitAt(st, at, cell) == kCell && CellRef(cell).row == st.capture.row && CellRef(cell).slot == st.capture.slot))) {
				TryClick(st, VK_LBUTTON);
				return true;
			}
			if (!Asking(st) && st.capture.row < 0 &&
				(st.view == 1 ? ListDown(st.kbList, st.kbGeom, at) : ListDown(st.list, st.listGeom, at))) {
				return true;
			}
			int hitArg = 0;
			const bool onSearch = HitAt(st, at, hitArg) == kSearchAction && !Asking(st);
			Click(st, at);
			if (onSearch && st.searchFocus) {
				if (msg == WM_LBUTTONDBLCLK) EditSelectWord(st.search, st.edit);
				else st.edit.dragging = true;
			}
		}
		return true;
	case WM_LBUTTONUP:
		st.edit.dragging = false;
		ListUp(st.list);
		ListUp(st.kbList);
		return true;
	case WM_RBUTTONDOWN: {
		int arg = 0;
		if (st.capture.row >= 0) {
			TryClick(st, VK_RBUTTON);
			return true;
		}
		if (!Asking(st) && HitAt(st, PointOf(lp), arg) == kCell) TryAssign(st, CellRef(arg), ControlKey());
		return true;
	}
	case WM_MOUSEWHEEL:
		if (st.capture.row >= 0) {
			TryAssign(st, st.capture, {GET_WHEEL_DELTA_WPARAM(wp) > 0 ? kVkWheelUp : kVkWheelDown, Mods()});
			return true;
		}
		if (st.view == 1) {
			// The question of the reset lies over the list.
			if (Asking(st)) return true;
			st.kbList.scroll -= GET_WHEEL_DELTA_WPARAM(wp) * 52 / WHEEL_DELTA;
			st.kbList.scroll = std::max(0, std::min(st.kbList.scroll, st.kbGeom.maxScroll));
			return true;
		}
		if (!Asking(st)) {
			st.list.scroll -= GET_WHEEL_DELTA_WPARAM(wp) * 64 / WHEEL_DELTA;
			st.list.scroll = std::max(0, std::min(st.list.scroll, st.listGeom.maxScroll));
		}
		return true;
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
		if (st.capture.row >= 0) {
			if ((lp & (1 << 30)) || IsModifier(wp) || wp == VK_CAPITAL || wp == VK_NUMLOCK) return true;
			if (wp == VK_ESCAPE) {
				st.capture = Ref();
				return true;
			}
			TryAssign(st, st.capture, {static_cast<unsigned short>(wp), Mods()});
			st.eatChar = true;
			return true;
		}
		if (wp == VK_ESCAPE) {
			st.escArmed = true;
			return true;
		}
		if (wp == VK_TAB && !KeyHeld(VK_CONTROL)) {
			TabStep(st, KeyHeld(VK_SHIFT));
			return true;
		}
		if (Asking(st)) {
			if (st.tabAction >= 0 && !(lp & (1 << 30)) && (wp == VK_RETURN || wp == VK_SPACE)) KeyActivate(st, wp == VK_SPACE);
			return true;
		}
		if (st.searchFocus) {
			if (wp == VK_RETURN) st.searchFocus = false;
			else if (EditKey(st.search, st.edit, wp, 60) == 2) st.list.scroll = 0;
			return true;
		}
		if (st.tabAction >= 0) {
			if (wp == VK_RETURN || wp == VK_SPACE) {
				if (!(lp & (1 << 30))) KeyActivate(st, wp == VK_SPACE);
			}
			else if (wp == VK_UP || wp == VK_DOWN) MoveRow(st, wp == VK_UP ? -1 : 1);
			else if (st.tabAction == kCell && (wp == VK_DELETE || wp == VK_BACK)) TryAssign(st, CellRef(st.tabArg), ControlKey());
		}
		return true;
	case WM_KEYUP:
	case WM_SYSKEYUP:
		if (wp == VK_SNAPSHOT && st.capture.row >= 0) {
			TryAssign(st, st.capture, {VK_SNAPSHOT, Mods()});
			return true;
		}
		if (wp == VK_ESCAPE && st.escArmed) {
			st.escArmed = false;
			if (st.pend.row >= 0) {
				st.pend = Ref();
				st.pendReset = false;
			}
			else if (st.confirmResetAll) st.confirmResetAll = false;
			else if (st.view == 1 && st.kbSel >= 0) st.kbSel = -1;
			else if (!st.search.empty()) ClearSearch(st);
			else Leave(st);
		}
		return true;
	case WM_CHAR:
		if (st.eatChar) {
			st.eatChar = false;
			return true;
		}
		if (st.capture.row >= 0 || Asking(st)) return true;
		if (!st.searchFocus && wp >= 32 && wp != 127) {
			st.view = 0;
			st.searchFocus = true;
			EditToEnd(st.search, st.edit);
		}
		if (st.searchFocus && EditChar(st.search, st.edit, wp, 60)) st.list.scroll = 0;
		return true;
	case WM_MBUTTONDOWN:
	case WM_XBUTTONDOWN:
		if (st.capture.row >= 0) {
			const unsigned short vk = msg == WM_MBUTTONDOWN ? VK_MBUTTON : HIWORD(wp) == XBUTTON2 ? VK_XBUTTON2 : VK_XBUTTON1;
			TryAssign(st, st.capture, {vk, Mods()});
		}
		return true;
	case WM_SYSCHAR:
	case WM_RBUTTONUP:
	case WM_RBUTTONDBLCLK:
	case WM_MBUTTONUP:
	case WM_MBUTTONDBLCLK:
	case WM_XBUTTONUP:
	case WM_XBUTTONDBLCLK:
		return true;
	default:
		return false;
	}
}

bool ControlsUiHandleMessage(UINT msg, WPARAM wp, LPARAM lp)
{
	// The press that closed the screen as an options tab: its release must not reach the menu under the options.
	static bool swallowUp = false;
	if (msg == WM_LBUTTONUP && swallowUp) {
		swallowUp = false;
		return true;
	}
	if (msg == WM_INPUTLANGCHANGE) ControlsNoteLayout();
	const bool consumed = HandleLocked(msg, wp, lp);
	int after = kNoAfter;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		after = g_s.after;
		g_s.after = kNoAfter;
	}
	if (after == kNoAfter) return consumed;
	if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) swallowUp = true;
	if (after == kAfterBack) OptionsUiBack();
	else if (after == kAfterApply) OptionsUiApply();
	else if (after == kAfterAccept) OptionsUiAccept();
	else OptionsUiShowPage(after);
	return true;
}
