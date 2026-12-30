// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <map>
#include <string>
#include <tuple>
#include <vector>
#include <cstdint>

#include "ui/listbox.h"
#include "ui/ornaments.h"
#include "ui/screenscale.h"
#include "ui/textedit.h"
#include "ui/uikit.h"

namespace ui {

// Half as bright. Where the picture is see-through (the world of the continuous zoom shows there) it becomes as much of a shade over it.
inline void DimBackdrop(uint32_t *buf, int w, int h)
{
	for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; i++) buf[i] = (255 - (255 - (buf[i] >> 24)) / 2) << 24 | ((buf[i] >> 1) & 0x7f7f7f);
}

struct PanelRender {
	Canvas &canvas;
	uint32_t *buf;
	int w, h;
	float s = 1.0f;
	int ox = 0, oy = 0, pw = 0, ph = 0;
	int designW = 0, designH = 0;
	std::vector<Hit> hits;
	std::vector<PaneArea> panes;
	Painter p{};

	PanelRender(Canvas &c, uint32_t *b, int bw, int bh) : canvas(c), buf(b), w(bw), h(bh) {}
	PanelRender(const PanelRender &) = delete;
	PanelRender &operator=(const PanelRender &) = delete;

	bool Begin(int designW, int designH, int margin = 24, bool dim = true, float forceScale = 0.0f)
	{
		s = forceScale > 0.0f ? forceScale : FitScale(w, h, designW, designH, margin);
		if (dim) DimBackdrop(buf, w, h);
		pw = static_cast<int>(designW * s + 0.5f);
		ph = static_cast<int>(designH * s + 0.5f);
		ox = (w - pw) / 2;
		oy = (h - ph) / 2;
		this->designW = designW;
		this->designH = designH;
		if (!canvas.Ensure(pw, ph)) return false;
		EnsureFonts(s);
		FieldsBeginFrame();
		p = Painter{canvas.dc, s, ox, oy, &hits};
		p.panes = &panes;
		std::copy(std::begin(g_fonts), std::end(g_fonts), std::begin(p.fonts));
		return true;
	}

	void Focus(int action, int arg)
	{
		p.focusAction = action;
		p.focusArg = arg;
	}

	void Press(const std::vector<Hit> &previous, bool mouseDown, POINT mouse)
	{
		if (!mouseDown) return;
		for (auto it = previous.rbegin(); it != previous.rend(); ++it) {
			if (PtInRect(&it->r, mouse)) {
				p.pressAction = it->action;
				p.pressArg = it->arg;
				return;
			}
		}
	}

	void End(int alpha = 255)
	{
		GdiFlush();
		Blend(buf, w, h, canvas, ox, oy, alpha);
	}
};

inline void PaintWindowFrame(Painter &p, int w, int h)
{
	p.Fill(0, 0, w, h, pal::panel);
	p.Frame(0, 0, w, h, pal::hairline);
}

// Premultiplied 32-bit bitmaps for GdiAlphaBlend, one per ornament, size, side and colour; there are only a handful.
inline HBITMAP OrnamentBitmap(Ornament ornament, int w, int h, bool flip, COLORREF color)
{
	static std::map<std::tuple<Ornament, int, int, bool, COLORREF>, HBITMAP> cache;
	const auto key = std::make_tuple(ornament, w, h, flip, color);
	const auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (bmp && bits) {
		const std::vector<uint8_t> mask = OrnamentMask(ornament, w, h);
		uint32_t *px = static_cast<uint32_t *>(bits);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const uint32_t a = mask[static_cast<size_t>(y) * w + (flip ? w - 1 - x : x)];
				px[static_cast<size_t>(y) * w + x] = (a << 24) | ((GetRValue(color) * a / 255) << 16) | ((GetGValue(color) * a / 255) << 8) | (GetBValue(color) * a / 255);
			}
		}
	}
	cache[key] = bmp;
	return bmp;
}

inline void PaintOrnament(Painter &p, Ornament ornament, int x, int y, int w, int h, COLORREF color, bool flip = false)
{
	const RECT r = p.R(x, y, w, h);
	const int pw = r.right - r.left, ph = r.bottom - r.top;
	HBITMAP bmp = pw > 0 && ph > 0 ? OrnamentBitmap(ornament, pw, ph, flip, color) : nullptr;
	if (!bmp) return;
	HDC mem = CreateCompatibleDC(p.dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
	GdiAlphaBlend(p.dc, r.left, r.top, pw, ph, mem, 0, 0, pw, ph, blend);
	SelectObject(mem, old);
	DeleteDC(mem);
}

constexpr int kWindowHeaderH = 84;

// The screen title, big and uppercase, over a hairline. Returns where the content can start.
inline int PaintWindowHeader(Painter &p, int w, const std::string &title, int letterSpacing = 3)
{
	constexpr int margin = 24;
	p.Font(5);
	p.TextCaps(margin, 12, w - 2 * margin, 48, title, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE, letterSpacing);
	p.Fill(margin, 66, w - 2 * margin, 1, pal::hairline);
	return kWindowHeaderH;
}

inline void PaintCard(Painter &p, int x, int y, int w, int h)
{
	p.Fill(x, y, w, h, pal::panel);
	p.Frame(x, y, w, h, pal::hairline);
}

constexpr int kBigToggleW = 44, kBigToggleH = 22;

inline void PaintBigToggle(Painter &p, int x, int y, bool on, bool enabled, bool hot)
{
	p.Fill(x, y, kBigToggleW, kBigToggleH, !enabled ? (on ? pal::redLocked : pal::field) : on ? pal::red : pal::field);
	p.Frame(x, y, kBigToggleW, kBigToggleH, !enabled ? (on ? pal::redLocked : pal::hairline) : on ? (hot ? pal::redText : pal::red) : hot ? pal::edgeHot : pal::edge);
	const int knobW = 16, kx = on ? x + kBigToggleW - knobW - 3 : x + 3;
	p.Fill(kx, y + 3, knobW, kBigToggleH - 6, !enabled ? (on ? pal::caption : pal::disabled) : on ? pal::onRed : pal::caption);
}

inline void PaintSlider(Painter &p, int x, int y, int w, int h, float fraction, bool enabled, bool hot)
{
	constexpr int trackH = 5;
	const int cy = y + h / 2, filled = static_cast<int>(w * std::max(0.0f, std::min(1.0f, fraction)));
	p.Fill(x, cy - trackH / 2, w, trackH, pal::field);
	p.Frame(x, cy - trackH / 2, w, trackH, pal::edge);
	if (filled > 0) p.Fill(x, cy - trackH / 2, filled, trackH, enabled ? pal::red : pal::disabled);
	if (!enabled) return;
	p.Fill(x + filled - 3, cy - 8, 6, 16, hot ? pal::onRed : pal::text);
}

inline void PaintTitle(Painter &p, int x, int y, int w, const std::string &title)
{
	p.Font(2);
	p.Text(x, y, w, 36, title, pal::text);
}

inline void PaintRule(Painter &p, int y, int w, COLORREF c = pal::hairline)
{
	p.Fill(16, y, w - 32, 1, c);
}

inline void PaintCombo(Painter &p, int x, int y, int w, int h, const std::string &text, bool open, bool enabled, int mx, int my, int action,
	int arg, RECT *anchor = nullptr)
{
	const bool hov = enabled && p.Hover(x, y, w, h, mx, my);
	p.Fill(x, y, w, h, enabled ? pal::field : pal::raised);
	p.Frame(x, y, w, h, !enabled ? pal::hairline : open || hov ? pal::edgeHot : pal::edge);
	p.Font(0);
	p.Text(x + 8, y, w - 30, h, text, enabled ? pal::text : pal::disabled, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	if (enabled) {
		p.ArrowDown(x + w - 17, y + h / 2 - 2, 10, 5, pal::textDim);
		p.AddHit(x, y, w, h, action, arg);
	}
	if (open && anchor) *anchor = {x, y, x + w, y + h};
}

// The box that says more of what is under the mouse: a patron's laurel, a badge, an option. A framed title and, under it, lines that
// wrap past kTipTextW.
struct TipLine {
	std::string text;
	COLORREF ink = pal::body;
};

constexpr int kTipTextW = 380, kTipLineH = 18;

inline SIZE TipBoxSize(Painter &p, const std::string &title, const std::vector<TipLine> &lines)
{
	int w = 0;
	if (!title.empty()) {
		p.Font(1);
		w = p.TextWidth(title);
	}
	p.Font(3);
	for (const TipLine &l : lines) w = std::max(w, std::min(kTipTextW, p.TextWidth(l.text)));
	int h = title.empty() ? 9 : 31;
	for (const TipLine &l : lines) h += std::max(kTipLineH, p.Measure(w + 4, l.text)) + 2;
	return {w + 24, h + 7};
}

// At (x, y), kept in the canvas; with no room under, above what it speaks of, which takes `over` from y up.
inline void PaintTipBox(Painter &p, int x, int y, int over, const std::string &title, COLORREF ink, const std::vector<TipLine> &lines, int canvasW,
	int canvasH)
{
	const SIZE size = TipBoxSize(p, title, lines);
	const int w = size.cx, h = size.cy;
	x = std::max(4, std::min(x, canvasW - w - 4));
	if (y + h > canvasH - 4) y = std::max(4, y - over - h);
	p.Fill(x, y, w, h, pal::panel);
	p.Frame(x, y, w, h, ink);
	if (!title.empty()) {
		p.Font(1);
		p.Text(x + 12, y + 5, w - 20, 26, title, ink, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	}
	p.Font(3);
	int ly = y + (title.empty() ? 9 : 31);
	for (const TipLine &l : lines) {
		const int lh = std::max(kTipLineH, p.Measure(w - 20, l.text));
		p.TextWrapped(x + 12, ly, w - 20, lh, l.text, l.ink);
		ly += lh + 2;
	}
}

struct DropItem {
	std::string text;
	COLORREF color = pal::text;
	bool disabled = false;
	std::string tip;
};

inline std::vector<DropItem> ToDropItems(const std::vector<std::string> &texts)
{
	std::vector<DropItem> out;
	out.reserve(texts.size());
	for (const std::string &t : texts) out.push_back({t});
	return out;
}

struct DropLayout {
	int x = 0, y = 0, w = 0, h = 0;
	int rows = 0, count = 0, scroll = 0;
};

constexpr int kMenuRowH = 24, kMenuMaxRows = 12;

inline int DropMaxScroll(int count, int rows) { return std::max(0, count - rows); }

inline DropLayout DropMenuLayout(const RECT &anchor, int count, int scroll, int canvasW, int canvasH, int minW = 200)
{
	DropLayout d;
	d.count = count;
	d.rows = std::min(count, kMenuMaxRows);
	d.w = std::max<int>(anchor.right - anchor.left, minW);
	d.h = d.rows * kMenuRowH + 4;
	d.x = std::max(8, std::min<int>(anchor.left, canvasW - 16 - d.w));
	d.y = anchor.bottom + 2;
	if (d.y + d.h > canvasH - 8) d.y = std::max<int>(8, anchor.top - 2 - d.h);
	d.scroll = std::max(0, std::min(scroll, DropMaxScroll(count, d.rows)));
	return d;
}

// The item of the menu under the mouse, or -1.
inline int DropMenuItemAt(const Painter &p, const DropLayout &d, int mx, int my)
{
	for (int r = 0; r < d.rows; r++) {
		if (p.Hover(d.x + 2, d.y + 2 + r * kMenuRowH, d.w - 4, kMenuRowH, mx, my)) return d.scroll + r;
	}
	return -1;
}

// The bar of a long menu goes into the hits with this id.
constexpr int kDropMenuBar = 900;

inline DropLayout PaintDropMenu(Painter &p, const RECT &anchor, const std::vector<DropItem> &items, int selected, int scroll, int canvasW,
	int canvasH, int pickAction, int closeAction, int mx, int my, int minW = 200, const ScrollDrag &drag = ScrollDrag())
{
	const int count = static_cast<int>(items.size());
	const DropLayout d = DropMenuLayout(anchor, count, scroll, canvasW, canvasH, minW);
	if (!count) return d;
	p.hits->clear();
	// The menu takes the wheel and every click until it closes.
	if (p.panes) p.panes->clear();
	p.AddHit(0, 0, canvasW, canvasH, closeAction, 0);
	p.Fill(d.x + 4, d.y + 4, d.w, d.h, pal::shadow);
	p.Fill(d.x, d.y, d.w, d.h, pal::panel);
	p.Frame(d.x, d.y, d.w, d.h, pal::edge);
	p.Font(0);
	const int textW = d.w - 26;
	int tipRow = -1;
	for (int r = 0; r < d.rows; r++) {
		const int i = d.scroll + r;
		const int ry = d.y + 2 + r * kMenuRowH;
		const DropItem &it = items[i];
		const bool hov = !it.disabled && p.Hover(d.x + 2, ry, d.w - 4, kMenuRowH, mx, my);
		if (i == selected) p.Fill(d.x + 2, ry, d.w - 4, kMenuRowH, pal::selected);
		else if (hov) p.Fill(d.x + 2, ry, d.w - 4, kMenuRowH, pal::raised);
		const COLORREF c = it.disabled ? pal::disabled : i == selected ? pal::text : it.color;
		p.Text(d.x + 10, ry, textW, kMenuRowH, it.text.empty() ? "—" : it.text, c);
		if (!it.disabled) p.AddHit(d.x + 2, ry, d.w - 4, kMenuRowH, pickAction, i);
		if (!it.tip.empty() && p.Hover(d.x + 2, ry, d.w - 4, kMenuRowH, mx, my)) tipRow = r;
	}
	if (tipRow >= 0) {
		const DropItem &it = items[d.scroll + tipRow];
		const std::vector<TipLine> lines = {{it.tip, pal::body}};
		const SIZE size = TipBoxSize(p, it.text, lines);
		int tx = d.x + d.w + 8;
		if (tx + size.cx > canvasW - 8) tx = d.x - 8 - size.cx;
		const int ty = std::max(8, std::min<int>(d.y + 2 + tipRow * kMenuRowH, canvasH - 8 - size.cy));
		PaintTipBox(p, tx, ty, 0, it.text, pal::redText, lines, canvasW, canvasH);
		p.Font(0);
	}
	if (count > d.rows) {
		ScrollbarLook look;
		look.width = 5;
		look.minThumb = 16;
		look.grip = 3;
		look.track = pal::bg;
		PaintScrollbar(p, kDropMenuBar, d.x + d.w - 8, d.y + 2, d.h - 4, {d.scroll, DropMaxScroll(count, d.rows), d.rows}, drag, mx, my, look);
	}
	return d;
}

struct TabSpec {
	std::string label;
	int action = 0;
	int arg = 0;
	bool active = false;
	bool enabled = true;
	// A red dot after its name: something in it waits for an answer.
	bool dot = false;
};

constexpr int kTabH = 46;
constexpr int kTabsY = 56, kTabsH = 34;

// Text tabs: the active one is bright with a red underline. The hairline under the whole row is the caller's.
inline void PaintTabs(Painter &p, int x, int y, const std::vector<TabSpec> &tabs, int mx, int my, int tabW = 190, int h = kTabH, int font = 1)
{
	for (const TabSpec &t : tabs) {
		const bool hov = t.enabled && p.Hover(x, y, tabW, h, mx, my);
		p.Font(font);
		p.TextCaps(x, y, tabW, h - 3, t.label, !t.enabled ? pal::disabled : t.active || hov ? pal::text : pal::caption,
			DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
		if (t.dot) p.Ellipse(std::min(x + tabW - 9, x + (tabW + p.CapsWidth(t.label, 1)) / 2 + 5), y + h / 2 - 14, 8, 8, pal::red);
		if (t.active) p.Fill(x, y + h - 3, tabW, 3, pal::red);
		if (t.enabled && !t.active) p.AddHit(x, y, tabW, h, t.action, t.arg);
		x += tabW + 6;
	}
}

struct Dialog {
	int x = 0, y = 0, w = 0, h = 0;
	int pad = 24;
	int BodyX() const { return x + pad; }
	int BodyW() const { return w - pad * 2; }
	int BodyTop() const { return y + 60; }
	int FooterTop() const { return y + h - 56; }
};

constexpr int kDialogBtnH = 40;

inline Dialog DialogBegin(Painter &p, int canvasW, int canvasH, int w, int h, const std::string &title, COLORREF titleColor = pal::text,
	int titleIndent = 0)
{
	Dialog d;
	d.w = w;
	d.h = h;
	d.x = (canvasW - w) / 2;
	d.y = (canvasH - h) / 2;
	p.hits->clear();
	if (p.panes) p.panes->clear();
	p.noHover = false;
	p.Fill(d.x + 6, d.y + 6, w, h, pal::shadow);
	p.Fill(d.x, d.y, w, h, pal::panel);
	p.Frame(d.x, d.y, w, h, pal::hairline);
	p.Font(2);
	p.TextCaps(d.x + d.pad + titleIndent, d.y + 16, w - d.pad * 2 - titleIndent, 32, title, titleColor, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 2);
	p.Fill(d.x + d.pad, d.y + 52, w - d.pad * 2, 1, pal::hairline);
	return d;
}

inline int DialogText(Painter &p, const Dialog &d, int yOffset, const std::string &text, COLORREF c = pal::text, int font = 0)
{
	p.Font(font);
	const int top = d.y + yOffset;
	return p.TextWrapped(d.BodyX(), top, d.BodyW(), std::max(20, d.FooterTop() - top - 8), text, c);
}

struct DialogButton {
	std::string label;
	int action = 0;
	int arg = 0;
	bool strong = false;
	bool enabled = true;
};

inline void DialogButtons(Painter &p, const Dialog &d, const std::vector<DialogButton> &buttons, int mx, int my, bool center = false)
{
	constexpr int gap = 12;
	// Long labels in a narrow dialog: the buttons first lose their spare width, then take the small type.
	const int room = d.w - 2 * d.pad;
	std::vector<int> widths;
	int total = 0, font = 1;
	for (const auto &look : {std::make_tuple(1, 120, 44), std::make_tuple(1, 0, 28), std::make_tuple(4, 0, 24)}) {
		font = std::get<0>(look);
		p.Font(font);
		widths.clear();
		total = -gap;
		for (const DialogButton &b : buttons) {
			widths.push_back(std::max(std::get<1>(look), p.CapsWidth(b.label, 1) + std::get<2>(look)));
			total += widths.back() + gap;
		}
		if (total <= room) break;
	}
	int x = center ? d.x + (d.w - total) / 2 : d.x + d.w - d.pad - total;
	for (size_t i = 0; i < buttons.size(); i++) {
		const DialogButton &b = buttons[i];
		p.Button(x, d.FooterTop(), widths[i], kDialogBtnH, b.label, b.action, b.arg, mx, my, b.enabled, b.strong, font);
		x += widths[i] + gap;
	}
}

inline void PaintSwitch(Painter &p, int x, int y, bool on, const std::string &label, bool enabled, int action, int arg, int mx, int my)
{
	constexpr int h = 24;
	p.Font(0);
	const int textW = p.TextWidth(label) + 4;
	const int w = Painter::kToggleW + 10 + textW;
	const bool hov = enabled && p.Hover(x, y, w, h, mx, my);
	p.Toggle(x, y + (h - Painter::kToggleH) / 2, on, enabled, hov);
	p.Text(x + Painter::kToggleW + 10, y, textW, h, label, on && enabled ? pal::text : pal::caption);
	if (enabled) p.AddHit(x, y, w, h, action, arg);
}

inline void PaintAlertIcon(Painter &p, int x, int y, bool severe, int size = 16)
{
	p.Fill(x, y, size, size, severe ? pal::bad : pal::warn);
	p.Font(1);
	p.Text(x, y, size, size, "!", pal::bg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

inline void PaintProgress(Painter &p, int x, int y, int w, int h, float fraction)
{
	p.Fill(x, y, w, h, pal::field);
	const int filled = static_cast<int>(w * std::max(0.0f, std::min(1.0f, fraction)));
	if (filled > 0) p.Fill(x, y, filled, h, pal::red);
}

inline void PaintBusyBar(Painter &p, int x, int y, int w, int h, DWORD now)
{
	const int seg = std::max(20, w / 8);
	p.Fill(x, y, w, h, pal::field);
	p.Fill(x + static_cast<int>((now / 8) % (w - seg)), y, seg, h, pal::red);
}

inline void PaintBadge(Painter &p, int x, int y, int w, int h, const std::string &text, COLORREF bg, COLORREF fg)
{
	p.Fill(x, y, w, h, bg);
	p.Font(3);
	p.Text(x, y, w, h, text, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

}
