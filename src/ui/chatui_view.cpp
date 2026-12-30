// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/chatui_view.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <cstdint>
#include <cstring>
#include <string>
#include <tuple>
#include <vector>

#include "core/emojitext.h"
#include "core/keypixel.h"
#include "i18n/tr.h"
#include "ui/gestures.h"
#include "ui/keycaps.h"
#include "ui/leagueui.h"
#include "ui/ornaments.h"
#include "ui/patronui.h"
#include "ui/textedit.h"
#include "ui/uikit.h"
#include "ui/widgets.h"

namespace chatui {
namespace {

using namespace ui;

constexpr int kLaurel = 18, kLaurelGap = 3, kClanEmblem = 16;
constexpr int kWidth = 500, kBarH = 28, kRowH = 19, kGap = 6, kPad = 8, kIdleRows = 8, kTypingRows = 16, kIcon = 15, kIconGap = 4, kGripH = 12;
constexpr COLORREF kAllies = RGB(146, 214, 122), kPrivate = RGB(224, 156, 234);
const COLORREF &kCream = pal::text, &kClock = pal::caption, &kAll = pal::warn, &kNote = pal::body, &kPanel = pal::shadow, &kAttack = pal::redText,
			   &kDanger = pal::warn, &kMuted = pal::textDim, &kHelpKey = pal::redText, &kGameLine = pal::body;
constexpr int kHelpKeyColumn = 150;
// The league badge after a name: its pixels are 20 wide, a hair over the row, so the box it takes is a little smaller.
constexpr int kBadge = 18, kBadgeGap = 4;

struct Fonts {
	HFONT text = nullptr, name = nullptr, meta = nullptr, chip = nullptr;
	float s = 0;
	unsigned generation = 0;
};
Fonts g_f;
Canvas g_black, g_white, g_menuBlack, g_menuWhite, g_nameBlack, g_nameWhite, g_emojis;

// The share of its square each icon really covers, so the gaps on both sides of it look the same whatever its shape.
struct Extent {
	double left = 0, right = 1;
};
Extent ExtentOf(Ornament ornament)
{
	static std::map<int, Extent> cache;
	const auto it = cache.find(ornament);
	if (it != cache.end()) return it->second;
	const int n = 64;
	const std::vector<uint8_t> mask = OrnamentMask(ornament, n, n);
	int lo = n, hi = -1;
	for (int y = 0; y < n; y++) {
		for (int x = 0; x < n; x++) {
			if (mask[static_cast<size_t>(y) * n + x] < 48) continue;
			lo = std::min(lo, x);
			hi = std::max(hi, x);
		}
	}
	Extent e;
	if (hi >= lo) {
		e.left = static_cast<double>(lo) / n;
		e.right = static_cast<double>(hi + 1) / n;
	}
	cache[ornament] = e;
	return e;
}

int PingOf(const Line &l) { return l.ping >= 0 ? l.ping : l.location && l.text.empty() ? kPingHere : -1; }
constexpr COLORREF kRegroup = RGB(0x7f, 0xb2, 0xe5);
COLORREF PingColor(int type) { return type == kPingAttack ? kAttack : type == kPingDanger ? kDanger : type == kPingRegroup ? kRegroup : pal::text; }
Ornament PingOrnament(int type)
{
	return type == kPingAttack ? kOrnamentSwords : type == kPingDanger ? kOrnamentFlag : type == kPingRegroup ? kOrnamentShields : kOrnamentPin;
}
std::string PingText(const Line &l)
{
	const int type = PingOf(l);
	if (type == kPingHere && l.text.empty()) return Tr("Marked a point on the map");
	return Tr(ChatPingPhrase(type));
}

HFONT MakeFont(float s, int size, int weight, const wchar_t *face)
{
	// Grey antialiasing: ClearType's coloured fringes show over the terrain.
	return CreateFontW(-static_cast<int>(size * s + 0.5f), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
}

void EnsureChatFonts(float s)
{
	const unsigned generation = g_fontGeneration.load();
	if (g_f.text && g_f.s == s && g_f.generation == generation) return;
	// DeleteObject refuses a font still selected into a DC, and each canvas keeps the last one it drew with.
	for (const Canvas *c : {&g_black, &g_white, &g_menuBlack, &g_menuWhite, &g_nameBlack, &g_nameWhite}) {
		if (c->dc) SelectObject(c->dc, GetStockObject(SYSTEM_FONT));
	}
	for (HFONT f : {g_f.text, g_f.name, g_f.meta, g_f.chip}) {
		if (f) DeleteObject(f);
	}
	g_f.text = MakeFont(s, 15, FW_NORMAL, BodyFace());
	g_f.name = MakeFont(s, 15, FW_BOLD, BodyFace());
	g_f.meta = MakeFont(s, 12, FW_SEMIBOLD, UiFace());
	g_f.chip = MakeFont(s, 13, FW_BOLD, BodyFace());
	g_f.s = s;
	g_f.generation = generation;
}

// Dark player colours (the blue, the black) would vanish on the dark panel.
COLORREF Readable(COLORREF c)
{
	const int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c);
	const int luma = (299 * r + 587 * g + 114 * b) / 1000;
	if (luma >= 120) return c;
	const int t = std::min(150, (120 - luma) * 255 / 160);
	return RGB(r + (255 - r) * t / 255, g + (255 - g) * t / 255, b + (255 - b) * t / 255);
}

const char *TagOf(int scope) { return scope == kChatAllies ? "Allies" : scope == kChatPrivate ? "Private" : "All"; }
COLORREF TagColor(int scope) { return scope == kChatAllies ? kAllies : scope == kChatPrivate ? kPrivate : kAll; }

struct Measured {
	int clockX = 0, tagX = 0, laurelX = 0, clanX = 0, nameX = 0, badgeX = 0, toX = 0, pinX = 0, textX = 0, indent = 0;
	std::wstring clock, tag, name, to, clan;
	bool note = false;
	bool local = false;
};

struct Row {
	int line = 0;
	bool first = false;
	std::wstring text;
	// A row with gestures is as tall as they are.
	int h = kRowH;
};

int WidthOf(HDC dc, HFONT font, const std::wstring &t, float s)
{
	SelectObject(dc, font);
	return static_cast<int>(ui::LineWidth(dc, t) / s + 0.99f);
}

Measured Measure(Painter &p, const Line &l)
{
	Measured m;
	m.clock = W(l.clock);
	m.tag = W("[" + Tr(TagOf(l.scope)) + "]");
	m.name = W(l.name);
	if (!l.toName.empty()) m.to = W(" \xe2\x86\x92 " + l.toName);
	m.note = PingOf(l) >= 0;
	if (l.local) {
		m.local = true;
		m.note = false;
		m.indent = m.textX = kPad;
		if (l.localKind == kLocalGame && !m.clock.empty()) {
			m.clockX = kPad;
			m.indent = m.textX = kPad + WidthOf(p.dc, g_f.text, m.clock, p.s) + 6;
		}
		return m;
	}
	int x = kPad;
	m.clockX = x;
	if (!m.clock.empty()) x += WidthOf(p.dc, g_f.text, m.clock, p.s) + 6;
	m.indent = x;
	m.tagX = x;
	x += WidthOf(p.dc, g_f.name, m.tag, p.s) + 6;
	if (l.clan.Shown()) {
		m.clanX = x;
		x += ClanEmblemWidth(kClanEmblem) + 5;
		if (l.clan.showTag) {
			m.clan = W("[" + l.clan.tag + "]");
			x += WidthOf(p.dc, g_f.name, m.clan, p.s) + 4;
		}
	}
	if (l.patron != PatronTier::None) {
		m.laurelX = x;
		x += kLaurel + kLaurelGap;
	}
	m.nameX = x;
	x += WidthOf(p.dc, g_f.name, m.name, p.s);
	if (l.badge.Shown()) {
		m.badgeX = x + kBadgeGap;
		x += kBadgeGap + kBadge;
	}
	m.toX = x;
	if (!m.to.empty()) x += WidthOf(p.dc, g_f.name, m.to, p.s);
	if (l.location) {
		const Extent e = ExtentOf(PingOrnament(std::max(0, PingOf(l))));
		m.pinX = x + kIconGap - static_cast<int>(e.left * kIcon + 0.5);
		// Before a phrase the same gap as before the icon; before ": " a hair, so the colon stays with what it follows.
		x += kIconGap + (m.note ? kIconGap : 1) + static_cast<int>((e.right - e.left) * kIcon + 0.5);
	}
	else {
		x += m.note ? 4 : 0;
	}
	if (!m.note) x += WidthOf(p.dc, g_f.text, L": ", p.s);
	m.textX = x;
	return m;
}

// Over the bare map a line needs a full outline to read on grass, roads and snow alike; on the panel a shadow is enough.
bool g_outline = false;

void ShadowLine(Painter &p, int x, int y, const std::wstring &t, COLORREF c)
{
	RECT r = p.R(x, y, 400, kRowH);
	const bool emojis = emojitext::Any(t);
	// The letters keep their place: a gesture, taller, goes over them and under them (RowTall leaves the room).
	if (emojis) OffsetRect(&r, 0, -(LineTall(p.dc, t) - LineTall(p.dc, std::wstring())) / 2);
	const auto draw = [&](int dx, int dy, COLORREF color) {
		RECT q = r;
		OffsetRect(&q, dx, dy);
		if (emojis) {
			DrawLine(p.dc, q, t, color, dx || dy);
			return;
		}
		SetTextColor(p.dc, color);
		DrawTextW(p.dc, t.c_str(), static_cast<int>(t.size()), &q, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
	};
	if (g_outline) {
		const int around[][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}};
		for (const auto &o : around) draw(o[0], o[1], RGB(0, 0, 0));
	}
	else {
		draw(1, 1, RGB(0, 0, 0));
	}
	draw(0, 0, c);
}

// A dark rim one pixel wider all round keeps the pin readable on any ground.
void PaintPin(Painter &p, int x, int y, int size, COLORREF c, COLORREF rim = RGB(0, 0, 0))
{
	PaintOrnament(p, kOrnamentPin, x - 1, y - 1, size + 2, size + 2, rim);
	PaintOrnament(p, kOrnamentPin, x, y, size, size, c);
}

int RowTall(Painter &p, const std::wstring &t)
{
	const int letters = LineTall(p.dc, std::wstring()), tall = LineTall(p.dc, t);
	if (tall <= letters) return kRowH;
	const auto design = [&](int px) { return static_cast<int>(std::ceil(px / p.s)); };
	return std::max(kRowH + design(tall - letters), design(tall)) + 1;
}

struct Layout {
	int w = kWidth;
	bool typing = false;
	std::vector<Measured> measured;
	std::vector<Row> rows;
	int first = 0, shown = 0;
	// Where each shown row starts, and the end of the last one.
	std::vector<int> tops;
	int rowsTop = 0, barY = 0, height = 0;
	int maxScroll = 0, scroll = 0;
};

Layout Plan(Painter &p, const View &v, int widthDesign, int heightDesign)
{
	Layout L;
	L.typing = v.typing;
	L.w = widthDesign;
	const int textRight = L.w - kPad - (v.typing ? 6 : 0);
	for (size_t i = 0; i < v.lines.size(); i++) {
		const Line &l = v.lines[i];
		L.measured.push_back(Measure(p, l));
		const Measured &m = L.measured.back();
		SelectObject(p.dc, g_f.text);
		if (l.local && l.localKind != kLocalText && l.localKind != kLocalGame) {
			L.rows.push_back({static_cast<int>(i), true, W(l.text)});
			continue;
		}
		const std::string body = m.note ? PingText(l) : l.text;
		const std::vector<std::wstring> wrapped = p.WrapLines(body, m.textX - m.indent, std::max(40, textRight - m.indent));
		for (size_t k = 0; k < wrapped.size(); k++) L.rows.push_back({static_cast<int>(i), k == 0, wrapped[k], RowTall(p, wrapped[k])});
	}
	const int total = static_cast<int>(L.rows.size());
	const int room = std::max(1, (heightDesign - kBarH - kGap - 2 * kPad - 40) / kRowH);
	const int limit = std::min(v.typing ? kTypingRows : kIdleRows, room);
	const int tallest = limit * kRowH;
	// How many rows fit from `at` on, down (step 1) or up (step -1).
	const auto fit = [&](int at, int step) {
		int n = 0;
		for (int used = 0; at >= 0 && at < total; at += step, n++) {
			used += L.rows[at].h;
			if (used > tallest && n) break;
		}
		return n;
	};
	L.maxScroll = v.typing ? total - fit(0, 1) : 0;
	L.scroll = std::max(0, std::min(v.scroll, L.maxScroll));
	if (v.typing && v.topLine >= 0) {
		for (int r = 0; r < total; r++) {
			if (L.rows[r].line != v.topLine) continue;
			L.scroll = std::max(0, std::min(L.maxScroll, total - fit(r, 1) - r));
			break;
		}
	}
	L.shown = fit(total - L.scroll - 1, -1);
	L.first = total - L.scroll - L.shown;
	int rowsH = 0;
	for (int i = 0; i < L.shown; i++) rowsH += L.rows[L.first + i].h;
	// The panel keeps its height while its history is scrolled.
	const int above = L.maxScroll ? std::max(0, tallest - rowsH) : 0;
	rowsH += above;
	if (v.typing) {
		L.rowsTop = kGripH + 2;
		L.barY = L.rowsTop + rowsH + (L.shown ? kGap : 0);
		L.height = L.barY + kBarH + kPad;
	}
	else {
		// Idle lines stay where they are while typing, so nothing moves when the bar opens.
		L.rowsTop = 0;
		L.height = rowsH + kGap + kBarH + kPad;
	}
	L.tops.push_back(L.rowsTop + above);
	for (int i = 0; i < L.shown; i++) L.tops.push_back(L.tops.back() + L.rows[L.first + i].h);
	return L;
}

// The help as a small table: a heading over a rule, section titles, and rows with the command (red) or its keys (caps) on the
// left and a short description in a second column.
void PaintLocalRow(Painter &p, const Line &l, const Row &row, const Measured &m, int w, int y)
{
	switch (l.localKind) {
	case kLocalHeading: {
		SelectObject(p.dc, g_f.name);
		ShadowLine(p, kPad, y, W(l.text), pal::text);
		const int tw = WidthOf(p.dc, g_f.name, W(l.text), p.s);
		p.Fill(kPad + tw + 10, y + kRowH / 2, std::max(0, w - 2 * kPad - tw - 10), 1, pal::lineStrong);
		return;
	}
	case kLocalSection:
		SelectObject(p.dc, g_f.meta);
		ShadowLine(p, kPad, y + 4, W(l.text), pal::caption);
		return;
	case kLocalRow: {
		int right = kPad + 8;
		p.fonts[4] = g_f.meta;
		if (l.click && !l.keys.empty()) {
			// The modifier's cap, "+" and a mouse with its left button pressed.
			const unsigned short vk = l.keys[0].vk;
			const std::string cap = Tr(vk == VK_CONTROL ? "Ctrl" : vk == VK_SHIFT ? "Shift" : "Alt");
			p.Font(4);
			const int cw = CapWidth(p, cap), capH = kRowH - 3;
			DrawCap(p, right, y + 2, cw, capH, cap, vk, pal::edgeHot, pal::body);
			right += cw;
			p.Text(right, y + 2, 12, capH - 2, "+", pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			right += 12;
			const int icon = capH;
			PaintOrnament(p, kOrnamentMouse, right - 1, y + 1, icon + 2, icon + 2, RGB(0, 0, 0));
			PaintOrnament(p, kOrnamentMouse, right, y + 2, icon, icon, pal::text);
			right += icon;
		}
		else if (!l.keys.empty()) {
			DrawKeys(p, right, y + 2, kRowH - 3, l.keys);
			right += KeysWidth(p, l.keys);
		}
		else if (!l.key.empty()) {
			SelectObject(p.dc, g_f.chip);
			ShadowLine(p, right, y + 1, W(l.key), kHelpKey);
			right += WidthOf(p.dc, g_f.chip, W(l.key), p.s);
			if (!l.keyHint.empty()) {
				SelectObject(p.dc, g_f.text);
				ShadowLine(p, right + 4, y, W(l.keyHint), kMuted);
				right += 4 + WidthOf(p.dc, g_f.text, W(l.keyHint), p.s);
			}
		}
		// Every row's text in the second column, also the ones with nothing on the left.
		const int col = std::max(kPad + kHelpKeyColumn, right + 10);
		SelectObject(p.dc, g_f.text);
		ShadowLine(p, col, y, W(l.text), kMuted);
		return;
	}
	case kLocalGame:
		if (row.first && !m.clock.empty()) {
			SelectObject(p.dc, g_f.text);
			ShadowLine(p, m.clockX, y, m.clock, kClock);
		}
		SelectObject(p.dc, g_f.text);
		ShadowLine(p, row.first ? m.textX : m.indent, y, row.text, l.error ? kAttack : kGameLine);
		return;
	default:
		SelectObject(p.dc, g_f.text);
		ShadowLine(p, row.first ? m.textX : m.indent, y, row.text, kMuted);
		return;
	}
}

int GestureClock() { return static_cast<int>(GetTickCount() & 0xffffff); }

void PaintRow(Painter &p, const View &v, const Layout &L, int r, int y)
{
	const Row &row = L.rows[r];
	const Line &l = v.lines[row.line];
	const Measured &m = L.measured[row.line];
	if (m.local) {
		PaintLocalRow(p, l, row, m, L.w, y);
		return;
	}
	SetGestureLook(static_cast<uint32_t>(GetRValue(l.color)) << 16 | static_cast<uint32_t>(GetGValue(l.color)) << 8 | GetBValue(l.color), GestureClock());
	if (!row.first) {
		SelectObject(p.dc, g_f.text);
		ShadowLine(p, m.indent, y, row.text, m.note ? (PingOf(l) == kPingHere ? kNote : PingColor(PingOf(l))) : kCream);
		return;
	}
	// As tall as the name and the text, so the whole line is level.
	SelectObject(p.dc, g_f.text);
	if (!m.clock.empty()) ShadowLine(p, m.clockX, y, m.clock, kClock);
	SelectObject(p.dc, g_f.name);
	ShadowLine(p, m.tagX, y, m.tag, TagColor(l.scope));
	if (l.patron != PatronTier::None) DrawPatron(p, m.laurelX, y + (kRowH - kLaurel) / 2, kLaurel, m.laurelX, y, 0, 0, std::string(), l.patron, DT_LEFT);
	SelectObject(p.dc, g_f.name);
	if (l.clan.Shown()) {
		DrawClanEmblem(p, m.clanX, y + (kRowH - kClanEmblem) / 2, kClanEmblem, l.clan.emblem);
		if (!m.clan.empty()) ShadowLine(p, m.clanX + ClanEmblemWidth(kClanEmblem) + 4, y, m.clan, kClock);
	}
	const COLORREF nameColor = Readable(l.color);
	ShadowLine(p, m.nameX, y, m.name, nameColor);
	if (l.badge.Shown()) DrawLeagueBadge(p, m.badgeX, y + (kRowH - kBadge) / 2, kBadge, l.badge);
	if (!m.to.empty()) ShadowLine(p, m.toX, y, m.to, kPrivate);
	// With the chat open, the mark and its line's text take the view to its place: lit and underlined under the mouse.
	const bool goTo = l.location && L.typing && l.atX >= 0 && l.atY >= 0 && l.atX < 0x8000 && l.atY < 0x10000;
	const int textEnd = m.textX + WidthOf(p.dc, g_f.text, row.text, p.s);
	const bool goToHot = goTo && p.Hover(m.pinX - 4, y, textEnd - m.pinX + 4, kRowH, v.mouseX, v.mouseY);
	if (l.location) {
		const int type = std::max(0, PingOf(l));
		if (goToHot) p.Fill(m.pinX - 2, y + 1, kIcon + 4, kRowH - 2, pal::buttonHover);
		PaintOrnament(p, PingOrnament(type), m.pinX - 1, y + 1, kIcon + 2, kIcon + 2, RGB(0, 0, 0));
		PaintOrnament(p, PingOrnament(type), m.pinX, y + 2, kIcon, kIcon, PingColor(type));
		if (goTo) p.AddHit(m.pinX - 4, y, textEnd - m.pinX + 4, kRowH, kActGoTo, l.atX << 16 | l.atY);
	}
	SelectObject(p.dc, g_f.text);
	if (!m.note) ShadowLine(p, m.textX - WidthOf(p.dc, g_f.text, L": ", p.s), y, L": ", kCream);
	SelectObject(p.dc, g_f.text);
	const COLORREF textColor = m.note ? (PingOf(l) == kPingHere ? kNote : PingColor(PingOf(l))) : kCream;
	ShadowLine(p, m.textX, y, row.text, textColor);
	if (goToHot) {
		p.Line(m.textX, y + kRowH - 3, textEnd, y + kRowH - 3, RGB(0, 0, 0), 1);
		p.Line(m.textX, y + kRowH - 4, textEnd, y + kRowH - 4, textColor, 1);
	}
}

void PaintChip(Painter &p, const View &v, int x, int y, int w, int h)
{
	const bool hot = p.Hover(x, y, w, h, v.mouseX, v.mouseY);
	if (v.targetScope == kChatAllies) p.Fill(x, y, w, h, hot ? RGB(64, 110, 54) : RGB(52, 92, 44));
	else p.Fill(x, y, w, h, hot ? pal::buttonHover : pal::button);
	const COLORREF edge = v.targetScope == kChatAllies ? kAllies : v.targetScope == kChatAll ? pal::edgeHot : Readable(v.targetColor);
	p.Frame(x, y, w, h, hot ? pal::text : edge);
	SelectObject(p.dc, g_f.chip);
	const std::string label = v.targetScope == kChatPrivate ? v.targetName : Tr(TagOf(v.targetScope));
	const COLORREF text = v.targetScope == kChatPrivate ? Readable(v.targetColor) : v.targetScope == kChatAll ? pal::text : RGB(236, 248, 226);
	p.Text(x + 8, y, w - 22, h, label, text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	PaintOrnament(p, kOrnamentChevron, x + w - 15, y + h / 2 - 5, 10, 10, v.targetScope == kChatAll ? pal::textDim : edge);
	p.AddHit(x, y, w, h, kActChip);
}

void PaintPinButton(Painter &p, const View &v, int x, int y, int size)
{
	const bool hot = p.Hover(x, y, size, size, v.mouseX, v.mouseY);
	if (v.withLocation) p.Fill(x, y, size, size, hot ? pal::redPressed : pal::red);
	else p.Fill(x, y, size, size, hot ? pal::buttonHover : pal::button);
	p.Frame(x, y, size, size, v.withLocation ? (hot ? pal::redPressed : pal::red) : hot ? pal::edgeHot : pal::edge);
	const int icon = size - 8;
	if (v.withLocation) PaintPin(p, x + (size - icon) / 2, y + 4, icon, pal::onRed, pal::redPressed);
	else PaintPin(p, x + (size - icon) / 2, y + 4, icon, pal::textDim);
	p.AddHit(x, y, size, size, kActPin);
}

// Inside the field, clear of its border.
void PaintEmojiButton(Painter &p, const View &v, int x, int y, int size)
{
	const bool hot = p.Hover(x, y, size, size, v.mouseX, v.mouseY);
	if (v.emojis.open || hot) p.Fill(x + 3, y + 3, size - 6, size - 6, v.emojis.open ? pal::wellOn : pal::wellHover);
	PaintEmojiButtonFace(p, x, y, size, size, size - 9);
	p.AddHit(x, y, size, size, kActEmojiOpen);
}

// Lit once there is something to send: a message, or the camera's place the bar was opened with.
void PaintSendButton(Painter &p, const View &v, int x, int y, int size)
{
	const bool ready = v.withLocation || v.text.find_first_not_of(' ') != std::string::npos;
	const COLORREF fill = !ready ? pal::button : p.Hover(x, y, size, size, v.mouseX, v.mouseY) ? pal::redPressed : pal::red;
	p.Fill(x, y, size, size, fill);
	p.Frame(x, y, size, size, ready ? fill : pal::edge);
	const int icon = size - 12;
	PaintOrnament(p, kOrnamentSend, x + (size - icon) / 2, y + (size - icon) / 2, icon, icon, ready ? pal::onRed : pal::disabled);
	p.AddHit(x, y, size, size, ready ? kActSend : kActNone);
}

int SendButtonX(const Layout &L) { return L.w - kPad - kBarH; }
int PinButtonX(const Layout &L) { return SendButtonX(L) - 4 - kBarH; }
int EmojiButtonX(const Layout &L) { return PinButtonX(L) - 4 - kBarH; }

void PaintBar(Painter &p, const View &v, const Layout &L)
{
	const int y = L.barY;
	SelectObject(p.dc, g_f.chip);
	const std::string label = v.targetScope == kChatPrivate ? v.targetName : Tr(TagOf(v.targetScope));
	const int chipW = std::min(150, std::max(64, p.TextWidth(label) + 26));
	PaintChip(p, v, kPad, y, chipW, kBarH);
	const int emojiX = EmojiButtonX(L), fieldX = kPad + chipW + 4, fieldW = emojiX + kBarH - fieldX;
	SetGestureLook(v.ownRgb, GestureClock());
	p.fonts[0] = g_f.text;
	PaintEditField(p, fieldX, y, fieldW, kBarH, v.text, "", true, false, v.edit, kActField, kBarH);
	if (v.text.empty()) {
		p.Font(0);
		p.Text(fieldX + 12, y, fieldW - kBarH - 16, kBarH, Tr("Type a message\xe2\x80\xa6"), pal::disabled, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	PaintEmojiButton(p, v, emojiX, y, kBarH);
	PaintPinButton(p, v, PinButtonX(L), y, kBarH);
	PaintSendButton(p, v, SendButtonX(L), y, kBarH);
}

void PaintPass(Painter &p, const View &v, const Layout &L, int pw, int ph, bool white)
{
	RECT all = {0, 0, pw, ph};
	HBRUSH bg = CreateSolidBrush(white ? RGB(255, 255, 255) : RGB(0, 0, 0));
	FillRect(p.dc, &all, bg);
	DeleteObject(bg);
	g_outline = !L.typing;
	if (L.typing) {
		p.Fill(0, 0, L.w, 1, pal::redText);
		p.Fill(0, L.height - 1, L.w, 1, pal::hairline);
		// The strip the panel is dragged by.
		const bool hot = v.dragging || p.Hover(0, 0, L.w, kGripH, v.mouseX, v.mouseY);
		if (hot) p.Fill(1, 1, L.w - 2, kGripH - 1, pal::selected);
		p.Fill(L.w / 2 - 24, 4, 48, 3, hot ? pal::text : pal::edgeHot);
		p.AddHit(0, 0, L.w, kGripH, kActGrip);
	}
	for (int i = 0; i < L.shown; i++) PaintRow(p, v, L, L.first + i, L.tops[i] + (L.rows[L.first + i].h - kRowH) / 2);
	if (L.typing && L.maxScroll > 0) {
		// The newest row is at the bottom, so the scroll counts up from the end of the track.
		ScrollbarLook look;
		look.width = 4;
		look.trackWidth = 2;
		look.minThumb = 10;
		look.grip = 3;
		PaintScrollbar(p, kBarHistory, L.w - 7, L.rowsTop, L.tops.back() - L.rowsTop, {L.maxScroll - L.scroll, L.maxScroll, L.shown}, v.bar, v.mouseX, v.mouseY, look);
	}
	if (L.typing) PaintBar(p, v, L);
}

// Each pass painted the same thing over black and over white: where a pixel came out the same it is solid, where it moved
// with the background it lets the game through, exactly in the share GDI blended it. Fade multiplies that share.
void Composite(uint32_t *buf, int w, int h, int ox, int oy, const RECT &r, int alpha, const Canvas &onBlack = g_black, const Canvas &onWhite = g_white)
{
	if (alpha <= 0) return;
	const int cw = onBlack.w;
	for (int y = std::max<int>(0, r.top); y < std::min<int>(onBlack.h, r.bottom); y++) {
		const int ty = oy + y;
		if (ty < 0 || ty >= h) continue;
		const uint32_t *a = onBlack.bits + static_cast<size_t>(y) * cw, *b = onWhite.bits + static_cast<size_t>(y) * cw;
		uint32_t *d = buf + static_cast<size_t>(ty) * w;
		for (int x = std::max<int>(0, r.left); x < std::min<int>(cw, r.right); x++) {
			const int tx = ox + x;
			if (tx < 0 || tx >= w) continue;
			const uint32_t A = a[x] & 0xffffff, B = b[x] & 0xffffff;
			if (A == 0 && B == 0xffffff) continue;
			const uint32_t D = d[tx];
			uint32_t out = 0;
			int through = 255;
			for (int sh = 0; sh <= 16; sh += 8) {
				const int ac = (A >> sh) & 255, bc = std::max<int>(ac, (B >> sh) & 255), dc = (D >> sh) & 255;
				through = std::min(through, bc - ac);
				const int blended = ac + dc * (bc - ac) / 255;
				const int c = dc + (blended - dc) * alpha / 255;
				out |= static_cast<uint32_t>(std::max(0, std::min(255, c))) << sh;
			}
			const int opacity = ((255 - through) * alpha + 254) / 255;
			if (opacity > 0) d[tx] = OpacityOver(D, static_cast<unsigned>(opacity)) | out;
		}
	}
}

void Darken(uint32_t *buf, int w, int h, int x0, int y0, int x1, int y1, int opacity)
{
	const int pr = GetRValue(kPanel), pg = GetGValue(kPanel), pb = GetBValue(kPanel);
	for (int y = std::max(0, y0); y < std::min(h, y1); y++) {
		uint32_t *row = buf + static_cast<size_t>(y) * w;
		for (int x = std::max(0, x0); x < std::min(w, x1); x++) {
			const uint32_t c = row[x];
			const int r = (((c >> 16) & 255) * (255 - opacity) + pr * opacity) / 255;
			const int g = (((c >> 8) & 255) * (255 - opacity) + pg * opacity) / 255;
			const int b = ((c & 255) * (255 - opacity) + pb * opacity) / 255;
			row[x] = OpacityOver(c, static_cast<unsigned>(opacity)) | (r << 16) | (g << 8) | b;
		}
	}
}

// Where the panel of emojis goes: over the bar, its right side on the button's; with no room over it, beside the chat.
RECT EmojiPlace(const Layout &L, const RECT &chat, float s, int w, int h)
{
	const int pw = static_cast<int>(kEmojiPanelW * s + 0.5f), ph = static_cast<int>(kEmojiPanelH * s + 0.5f), gap = static_cast<int>(6 * s + 0.5f);
	int x = chat.left + static_cast<int>((EmojiButtonX(L) + kBarH) * s + 0.5f) - pw;
	int y = chat.top + static_cast<int>(L.barY * s + 0.5f) - gap - ph;
	if (y < 4) {
		x = chat.right + gap + pw <= w - 4 ? chat.right + gap : chat.left - gap - pw;
		y = chat.bottom - ph;
	}
	x = std::max(4, std::min(x, w - 4 - pw));
	y = std::max(4, std::min(y, h - 4 - ph));
	return {x, y, x + pw, y + ph};
}

// A ring of a sector per ping round a hub that names the one under the mouse, which stands out by kRingHot.
constexpr int kRingOuter = 92, kRingInner = 50, kRingHot = 6, kHub = 46, kMenuSize = 2 * (kRingOuter + kRingHot) + 8;
const char *const kMenuLabels[kPingTypes] = {"On my way", "Attack here", "Danger", "Regroup"};
constexpr double kPi = 3.14159265358979;

// Over the pass's own ground, black or white, so that Composite lets the game through in the rest of the pixel.
COLORREF Glass(COLORREF c, int alpha, bool white)
{
	const int ground = white ? 255 * (255 - alpha) : 0;
	return RGB((GetRValue(c) * alpha + ground) / 255, (GetGValue(c) * alpha + ground) / 255, (GetBValue(c) * alpha + ground) / 255);
}

// Dark enough for the cream icon to read on it.
COLORREF SectorFill(int type)
{
	return type == kPingAttack ? pal::red : type == kPingDanger ? RGB(0x9a, 0x72, 0x22) : type == kPingRegroup ? RGB(0x2c, 0x4a, 0x6b) : pal::edgeHot;
}

// Made once for each size: the menu repaints every frame it is open.
HBITMAP PingIconBitmap(int type, int w, int h)
{
	static std::map<std::tuple<int, int, int>, HBITMAP> cache;
	const auto key = std::make_tuple(type, w, h);
	const auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	const PingIcon icon = type == kPingAttack ? kPingIconSwords : type == kPingDanger ? kPingIconVexillum : type == kPingRegroup ? kPingIconShields : kPingIconPin;
	const std::vector<uint32_t> pixels = PingIconPixels(icon, w, h);
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (!bmp || !bits || pixels.size() != static_cast<size_t>(w) * h) {
		if (bmp) DeleteObject(bmp);
		return nullptr;
	}
	memcpy(bits, pixels.data(), pixels.size() * sizeof(uint32_t));
	if (cache.size() > 48) {
		for (const auto &e : cache) DeleteObject(e.second);
		cache.clear();
	}
	return cache[key] = bmp;
}

void PaintPingIcon(Painter &p, int type, int x, int y, int size)
{
	const RECT r = p.R(x, y, size, size);
	const int w = r.right - r.left, h = r.bottom - r.top;
	HBITMAP bmp = w > 0 && h > 0 ? PingIconBitmap(type, w, h) : nullptr;
	if (!bmp) return;
	HDC mem = CreateCompatibleDC(p.dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
	GdiAlphaBlend(p.dc, r.left, r.top, w, h, mem, 0, 0, w, h, blend);
	SelectObject(mem, old);
	DeleteDC(mem);
}

// A ping's share of the ring, centred `angle` degrees round (as ChatPingMenuOffset turns), over a box `box` pixels square centred on the
// ring, half a gap in from each line it shares with a neighbour. The distance to its nearest edge changes by at most a pixel per
// pixel, so only pixels that close to an edge are sampled. Kept, as it changes only with the scale and with standing out.
std::vector<uint8_t> SectorMask(int angle, int box, float outer, float inner, float gap)
{
	static std::mutex lock;
	static std::map<std::tuple<int, int, int, int, int>, std::vector<uint8_t>> cache;
	std::lock_guard<std::mutex> guard(lock);
	const auto key = std::make_tuple(angle, box, static_cast<int>(outer * 8), static_cast<int>(inner * 8), static_cast<int>(gap * 8));
	const auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	if (cache.size() > 64) cache.clear();
	const double half = 180.0 / kPingTypes, a1 = (angle - half) * kPi / 180, a2 = (angle + half) * kPi / 180;
	const double s1 = std::sin(a1), c1 = std::cos(a1), s2 = std::sin(a2), c2 = std::cos(a2), mid = box / 2.0;
	const auto depth = [&](double x, double y) {
		const double r = std::sqrt(x * x + y * y);
		return std::min(std::min(outer - r, r - inner), std::min(c1 * y - s1 * x, s2 * x - c2 * y) - gap / 2);
	};
	std::vector<uint8_t> mask(static_cast<size_t>(box) * box);
	for (int y = 0; y < box; y++) {
		for (int x = 0; x < box; x++) {
			const double px = x + 0.5 - mid, py = y + 0.5 - mid, d = depth(px, py);
			int share = d >= 0.75 ? 16 : 0;
			if (d > -0.75 && d < 0.75) {
				for (int sy = 0; sy < 4; sy++)
					for (int sx = 0; sx < 4; sx++) share += depth(px + (sx - 1.5) / 4, py + (sy - 1.5) / 4) >= 0;
			}
			mask[static_cast<size_t>(y) * box + x] = static_cast<uint8_t>(share * 255 / 16);
		}
	}
	return cache[key] = mask;
}

void PaintMenuPass(Painter &p, const PingMenuView &v, int size, bool white)
{
	RECT all = {0, 0, p.S(size), p.S(size)};
	HBRUSH bg = CreateSolidBrush(white ? RGB(255, 255, 255) : RGB(0, 0, 0));
	FillRect(p.dc, &all, bg);
	DeleteObject(bg);
	g_outline = true;
	const int c = size / 2, cp = p.S(c);
	// The mark goes where the button went down, which the menu may have moved away from.
	const int px = c + static_cast<int>((v.pressX - v.x) / p.s), py = c + static_cast<int>((v.pressY - v.y) / p.s);
	for (int t = 0; t < kPingTypes; t++) {
		int dx = 0, dy = 0;
		ChatPingMenuOffset(t, 1000, dx, dy);
		const int angle = static_cast<int>(std::lround(std::atan2(static_cast<double>(dy), static_cast<double>(dx)) * 180 / kPi));
		const bool hot = v.hover == t;
		const float outer = (kRingOuter + (hot ? kRingHot : 0)) * p.s, inner = kRingInner * p.s, gap = 4 * p.s, line = std::max(1.0f, p.s);
		const int half = static_cast<int>(std::ceil(outer + line)) + 1;
		const RECT r = {cp - half, cp - half, cp + half, cp + half};
		BlendCoverage(p.dc, r, SectorMask(angle, 2 * half, outer + line, inner - line, gap - 2 * line), hot ? PingColor(t) : pal::lineStrong);
		BlendCoverage(p.dc, r, SectorMask(angle, 2 * half, outer, inner, gap), Glass(hot ? SectorFill(t) : pal::panel, hot ? 235 : 215, white));
		const int icon = hot ? 32 : 28;
		ChatPingMenuOffset(t, (kRingInner + kRingOuter + (hot ? kRingHot : 0)) / 2, dx, dy);
		PaintPingIcon(p, t, c + dx - icon / 2, c + dy - icon / 2, icon);
	}
	p.Ellipse(c - kHub - 1, c - kHub - 1, 2 * kHub + 2, 2 * kHub + 2, pal::lineStrong);
	p.Ellipse(c - kHub, c - kHub, 2 * kHub, 2 * kHub, Glass(pal::bg, 230, white));
	const bool picked = v.hover >= 0 && v.hover < kPingTypes;
	if (picked) {
		const int icon = 24;
		PaintPingIcon(p, v.hover, c - icon / 2, c - 26, icon);
		const std::wstring label = W(Tr(kMenuLabels[v.hover]));
		const int lw = WidthOf(p.dc, g_f.meta, label, p.s);
		ShadowLine(p, c - lw / 2, c + 1, label, PingColor(v.hover));
	}
	// In the hub the mark would cover the picked ping's icon; outside it, where the menu was moved from, it shows anyway.
	if (!picked || (px - c) * (px - c) + (py - c) * (py - c) > kHub * kHub) {
		p.Diamond(px, py, 6, RGB(0, 0, 0));
		p.Diamond(px, py, 5, pal::redText);
	}
}

}

// Solid, so once on one ground is enough.
void PaintEmojis(uint32_t *buf, int w, int h, const View &v, float s, Painted &out)
{
	const RECT &r = out.emojis;
	const int pw = r.right - r.left, ph = r.bottom - r.top;
	if (!g_emojis.Ensure(pw, ph)) return;
	Painter p{g_emojis.dc, s, static_cast<int>(r.left), static_cast<int>(r.top), &out.hits};
	p.raw = true;
	p.fonts[0] = g_f.text;
	p.panes = &out.panes;
	p.Font(0);
	SetBkMode(p.dc, TRANSPARENT);
	EmojiPanelSpec spec;
	spec.mx = v.mouseX;
	spec.my = v.mouseY;
	spec.scroll = v.emojiScroll;
	spec.bar = v.bar;
	spec.blankAction = kActEmojiBlank;
	spec.tabAction = kActEmojiTab;
	spec.pickAction = kActEmojiPick;
	spec.forgetAction = kActEmojiForget;
	SetGestureLook(v.ownRgb, GestureClock());
	PaintEmojiPanel(p, v.emojis, spec);
	GdiFlush();
	Composite(buf, w, h, r.left, r.top, {0, 0, pw, ph}, 255, g_emojis, g_emojis);
}

int IdleRoom() { return kGap + kBarH + kPad; }

float Scale(int, int h) { return std::max(0.85f, std::min(1.3f, h / 880.0f)); }

int ChatWidth(int w, int h, int maxWidth)
{
	const float s = Scale(w, h);
	const int widthDesign = std::max(220, std::min(kWidth, static_cast<int>((maxWidth > 0 ? maxWidth : w) / s)));
	return static_cast<int>(widthDesign * s + 0.5f);
}

void PaintChat(uint32_t *buf, int w, int h, const View &v, Painted &out)
{
	out = Painted();
	if (!v.typing && v.lines.empty()) return;
	const float s = v.scale > 0 ? v.scale : Scale(w, h);
	EnsureChatFonts(s);
	const int widthDesign = std::max(220, std::min(kWidth, static_cast<int>((v.maxWidth > 0 ? v.maxWidth : w) / s)));
	const int pw = static_cast<int>(widthDesign * s + 0.5f);
	const int maxPh = static_cast<int>(std::max(80.0f, static_cast<float>(v.bottom)) + 0.5f);
	if (!g_black.Ensure(pw, std::max(1, maxPh)) || !g_white.Ensure(pw, std::max(1, maxPh))) return;
	Painter p{g_black.dc, s, 0, 0, &out.hits};
	p.raw = true;
	p.fonts[0] = g_f.text;
	Layout L = Plan(p, v, widthDesign, static_cast<int>(v.bottom / s));
	out.maxScroll = L.maxScroll;
	out.scroll = L.scroll;
	out.pageRows = std::max(1, L.shown - 1);
	const int ph = std::min(maxPh, static_cast<int>(L.height * s + 0.5f));
	const int oy = v.bottom - ph, ox = v.left;
	FieldsBeginFrame();
	View under;
	const bool emojis = v.typing && v.emojis.open;
	if (emojis) {
		out.emojis = EmojiPlace(L, {ox, oy, ox + pw, oy + ph}, s, w, h);
		if (PtInRect(&out.emojis, {v.mouseX, v.mouseY})) {
			// Nothing of the chat lights up behind the panel.
			under = v;
			under.mouseX = under.mouseY = -10000;
		}
	}
	const View &shown = under.typing ? under : v;
	Painter first{g_black.dc, s, ox, oy, &out.hits};
	first.raw = true;
	first.fonts[0] = g_f.text;
	std::vector<Hit> ignored;
	Painter second{g_white.dc, s, ox, oy, &ignored};
	second.raw = true;
	second.fonts[0] = g_f.text;
	// Under the history's scroll bar, which PaintPass puts in the hits after it.
	if (L.typing && L.shown) first.AddHit(0, L.rowsTop, L.w, L.tops.back() - L.rowsTop, kActHistory);
	if (L.typing) WarmEmojiPanel(first);
	PaintPass(first, shown, L, pw, ph, false);
	PaintPass(second, shown, L, pw, ph, true);
	GdiFlush();
	if (L.typing) {
		out.panel = {ox, oy, ox + pw, oy + ph};
		Darken(buf, w, h, ox, oy, ox + pw, oy + ph, 196);
		Composite(buf, w, h, ox, oy, {0, 0, pw, ph}, 255);
		if (emojis) PaintEmojis(buf, w, h, v, s, out);
		return;
	}
	for (int i = 0; i < L.shown; i++) {
		const RECT r = first.R(0, L.tops[i], L.w, L.tops[i + 1] - L.tops[i]);
		Composite(buf, w, h, ox, oy, r, v.lines[L.rows[L.first + i].line].alpha);
	}
}


int PingMenuDeadZone(int w, int h) { return static_cast<int>(16 * Scale(w, h) + 0.5f); }

POINT PingMenuPlace(POINT at, const int *area, int w, int h)
{
	const float s = Scale(w, h);
	const int reach = static_cast<int>((kRingOuter + kRingHot + 2) * s + 0.5f);
	POINT c = at;
	if (area[2] - area[0] > 2 * reach) c.x = std::max<LONG>(area[0] + reach, std::min<LONG>(c.x, area[2] - reach));
	if (area[3] - area[1] > 2 * reach) c.y = std::max<LONG>(area[1] + reach, std::min<LONG>(c.y, area[3] - reach));
	return c;
}

void PaintPingMenu(uint32_t *buf, int w, int h, const PingMenuView &v)
{
	const float s = Scale(w, h);
	EnsureChatFonts(s);
	const int px = static_cast<int>(kMenuSize * s + 0.5f);
	if (!g_menuBlack.Ensure(px, px) || !g_menuWhite.Ensure(px, px)) return;
	std::vector<Hit> ignored;
	Painter a{g_menuBlack.dc, s, 0, 0, &ignored}, b{g_menuWhite.dc, s, 0, 0, &ignored};
	a.raw = b.raw = true;
	PaintMenuPass(a, v, kMenuSize, false);
	PaintMenuPass(b, v, kMenuSize, true);
	GdiFlush();
	Composite(buf, w, h, v.x - px / 2, v.y - px / 2, {0, 0, px, px}, 255, g_menuBlack, g_menuWhite);
}

void PaintMarkName(uint32_t *buf, int w, int h, int x, int y, const std::string &name, COLORREF color)
{
	if (name.empty()) return;
	const float s = Scale(w, h);
	EnsureChatFonts(s);
	const std::wstring t = W(name);
	// The canvases only grow: names of other lengths reuse them.
	if (!g_nameBlack.dc && !g_nameBlack.Ensure(128, 32)) return;
	SelectObject(g_nameBlack.dc, g_f.name);
	SIZE size = {};
	size = ui::TextExtent(g_nameBlack.dc, t);
	// A pixel of outline all round.
	const int cw = size.cx + 4, ch = size.cy + 4;
	const int nw = std::max(cw, g_nameBlack.w), nh = std::max(ch, g_nameBlack.h);
	if (!g_nameBlack.Ensure(nw, nh) || !g_nameWhite.Ensure(nw, nh)) return;
	const COLORREF fill = Readable(color);
	for (const Canvas *c : {&g_nameBlack, &g_nameWhite}) {
		const bool white = c == &g_nameWhite;
		RECT all = {0, 0, cw, ch};
		HBRUSH bg = CreateSolidBrush(white ? RGB(255, 255, 255) : RGB(0, 0, 0));
		FillRect(c->dc, &all, bg);
		DeleteObject(bg);
		SelectObject(c->dc, g_f.name);
		SetBkMode(c->dc, TRANSPARENT);
		const auto draw = [&](int dx, int dy, COLORREF col) {
			RECT q = {2 + dx, 2 + dy, cw, ch};
			SetTextColor(c->dc, col);
			DrawTextW(c->dc, t.c_str(), static_cast<int>(t.size()), &q, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
		};
		const int around[][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}};
		for (const auto &o : around) draw(o[0], o[1], RGB(0, 0, 0));
		draw(0, 0, fill);
	}
	GdiFlush();
	Composite(buf, w, h, x - cw / 2, y - ch, {0, 0, cw, ch}, 255, g_nameBlack, g_nameWhite);
}

const char *ScopeLabel(int scope) { return TagOf(scope); }
COLORREF ScopeInk(int scope) { return TagColor(scope); }

}
