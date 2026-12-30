// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>
#include <cmath>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <emmintrin.h>
#include <map>
#include <set>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

#include "core/keypixel.h"
#include "core/log.h"
#include "core/palette.h"
#include "i18n/tr.h"
#include "ui/emoji.h"
#include "ui/ornaments.h"

namespace ui {

// A scroll in the caller's own units, rows or pixels: `pos` is the first one shown, `max` the furthest `pos` goes and `page` how many fit
// at once.
struct ScrollSpan {
	int pos = 0, max = 0, page = 1;
};

// A thumb inside its track: its top below the track's top and its length, in pixels.
struct ThumbSpan {
	int top = 0, len = 0;
};

inline int ScrollClamp(int pos, int max) { return std::max(0, std::min(pos, max)); }

// The thumb is as long as the share of the content in view, and never shorter than `minLen`.
inline ThumbSpan ScrollThumb(const ScrollSpan &s, int trackLen, int minLen)
{
	if (trackLen <= 0) return {};
	if (s.max <= 0) return {0, trackLen};
	const long long page = std::max(1, s.page);
	const int len = std::min(trackLen, std::max(std::min(minLen, trackLen), static_cast<int>(trackLen * page / (s.max + page))));
	return {static_cast<int>(static_cast<long long>(trackLen - len) * ScrollClamp(s.pos, s.max) / s.max), len};
}

// The scroll that puts the thumb's top `thumbTop` pixels below the track's top: where a drag takes the content.
inline int ScrollAtThumb(int max, int trackLen, int thumbLen, int thumbTop)
{
	const int travel = trackLen - thumbLen;
	if (max <= 0 || travel <= 0) return 0;
	const long long top = std::max(0, std::min(thumbTop, travel));
	return static_cast<int>((top * max + travel / 2) / travel);
}

// One page up (dir < 0) or down from where the scroll is.
inline int ScrollPaged(const ScrollSpan &s, int dir) { return ScrollClamp(s.pos + (dir < 0 ? -1 : 1) * std::max(1, s.page), s.max); }

// The notches of a WM_MOUSEWHEEL delta. Touchpads and free-spinning wheels send steps smaller than WHEEL_DELTA, which a plain division
// drops: they add up in `rest` until they make a notch, and a turn the other way starts again from nothing.
inline int WheelSteps(int &rest, int delta)
{
	if ((rest > 0 && delta < 0) || (rest < 0 && delta > 0)) rest = 0;
	rest += delta;
	const int steps = rest / WHEEL_DELTA;
	rest -= steps * WHEEL_DELTA;
	return steps;
}

// A hit with this action is a scroll bar: `arg` is the id its screen gave it, `r` its track and the rest where its thumb was painted.
constexpr int kHitScrollbar = -0x5c0;

struct Hit {
	RECT r;
	int action;
	int arg;
	ScrollSpan span = {};
	int thumbTop = 0, thumbLen = 0;
};

// A part of a screen whose content scrolls (ScrollPane): where it showed in the last frame, in the screen's pixels, and how far it goes,
// in design units. The screen keeps them with its hits, so the wheel and the bar know which pane is under the mouse.
struct PaneArea {
	RECT r = {};
	int id = -1;
	int max = 0, page = 0;
	// A table with pages (ui/pager.h) goes here too, and does not scroll: the action that turns them, and its argument for the page before
	// and the next, -1 where there is none.
	int turn = -1, back = -1, on = -1;
};

inline std::wstring W(const std::string &s)
{
	if (s.empty()) return L"";
	int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), -1, nullptr, 0);
	UINT cp = n > 0 ? CP_UTF8 : CP_ACP;
	DWORD flags = n > 0 ? MB_ERR_INVALID_CHARS : 0;
	n = MultiByteToWideChar(cp, flags, s.c_str(), -1, nullptr, 0);
	std::wstring w(n > 0 ? n - 1 : 0, L'\0');
	if (n > 1) MultiByteToWideChar(cp, flags, s.c_str(), -1, &w[0], n);
	return w;
}

// The one place that defines the colours of the interface. They are variables, not constants, so a theme (ui/theme.h) can change them without
// touching the places that use them. Only the render thread writes them, at the start of a frame (theme::Apply); a colour another thread reads
// at that moment is one frame old or new, never torn (an aligned 32-bit store).
namespace pal {
#define IMPERIVM_PAL_VAR(name, r, g, b) inline COLORREF name = RGB(r, g, b);
IMPERIVM_PALETTE(IMPERIVM_PAL_VAR)
#undef IMPERIVM_PAL_VAR

// Every colour by name, with the value it has when no theme is chosen.
struct Token {
	const char *name;
	COLORREF *value;
	COLORREF fallback;
};
inline const std::vector<Token> &Tokens()
{
	static const std::vector<Token> list = {
#define IMPERIVM_PAL_TOKEN(name, r, g, b) {#name, &name, RGB(r, g, b)},
		IMPERIVM_PALETTE(IMPERIVM_PAL_TOKEN)
#undef IMPERIVM_PAL_TOKEN
	};
	return list;
}
inline void ResetColors()
{
	for (const Token &t : Tokens()) *t.value = t.fallback;
}

// Every typeface of the interface; a different family only needs to change here. The brand's ship in
// imperivm-resurrected\typefaces (LoadBrandFonts); the second of each pair is Windows' own, for when they are missing.
// Archivo's static SemiBold is a family of its own for GDI ("Archivo SemiBold", regular weight). A theme may swap the first of each pair
// (theme::Apply, the render thread, followed by FontsChanged()); the strings it points at are never freed.
inline const wchar_t *kFontBody = L"Archivo", *kFontUi = L"Archivo", *kFontUiStrong = L"Archivo SemiBold", *kFontDisplay = L"League Gothic";
// The weight kFontUiStrong is asked in: a family of its own (Archivo SemiBold) is regular; a theme that only gives a UI family has its strong text semibold.
inline int kFontUiStrongWeight = FW_NORMAL;
constexpr const wchar_t *kFontBodyFallback = L"Georgia", *kFontUiFallback = L"Segoe UI", *kFontDisplayFallback = L"Georgia";
constexpr const wchar_t *kBrandFontFiles[] = {L"LeagueGothic.ttf", L"Archivo-Regular.ttf", L"Archivo-Medium.ttf", L"Archivo-SemiBold.ttf", L"Archivo-Bold.ttf"};
}

// A token as a pixel of the frame buffers (0xRRGGBB), for screens that paint them directly.
constexpr uint32_t PixelOf(COLORREF c) { return ((c & 0xff) << 16) | (c & 0xff00) | ((c >> 16) & 0xff); }

constexpr int kFontCount = 6;

inline bool InUnitEllipse(double x, double y) { return (x - 0.5) * (x - 0.5) + (y - 0.5) * (y - 0.5) <= 0.25; }
inline bool InUnitDiamond(double x, double y) { return std::fabs(x - 0.5) + std::fabs(y - 0.5) <= 0.5; }

// The coverage of a shape at a size in pixels, kept: the same few circles and lozenges are drawn on every frame.
inline std::vector<uint8_t> CachedShapeMask(bool (*inside)(double, double), int w, int h)
{
	static std::mutex lock;
	static std::map<std::tuple<bool (*)(double, double), int, int>, std::vector<uint8_t>> cache;
	std::lock_guard<std::mutex> guard(lock);
	const auto key = std::make_tuple(inside, w, h);
	const auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	if (cache.size() > 512) cache.clear();
	return cache[key] = ShapeMask(w, h, inside);
}

// Lays a colour over what the DC holds, in the share of each pixel the mask gives, as GDI's own shapes have no smooth edges. It goes
// through GdiAlphaBlend, which keeps to the DC's clip and to however its bitmap is laid out.
inline bool BlendCoverage(HDC dc, const RECT &r, const std::vector<uint8_t> &mask, COLORREF c)
{
	const int w = r.right - r.left, h = r.bottom - r.top;
	if (w <= 0 || h <= 0 || mask.size() != static_cast<size_t>(w) * h) return true;
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (!bmp || !bits) {
		if (bmp) DeleteObject(bmp);
		return false;
	}
	uint32_t *px = static_cast<uint32_t *>(bits);
	const uint32_t cr = GetRValue(c), cg = GetGValue(c), cb = GetBValue(c);
	for (size_t i = 0; i < mask.size(); i++) {
		const uint32_t a = mask[i];
		px[i] = (a << 24) | (((cr * a + 127) / 255) << 16) | (((cg * a + 127) / 255) << 8) | ((cb * a + 127) / 255);
	}
	HDC mem = CreateCompatibleDC(dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
	const bool ok = GdiAlphaBlend(dc, r.left, r.top, w, h, mem, 0, 0, w, h, blend) != FALSE;
	SelectObject(mem, old);
	DeleteDC(mem);
	DeleteObject(bmp);
	return ok;
}

// Antialiased, which GDI lines are not: the canvas is a DIB and each pixel near the line takes its share of the colour.
struct Surface {
	uint32_t *bits = nullptr;
	int w = 0, h = 0, stride = 0;
	bool Open(HDC dc)
	{
		GdiFlush();
		DIBSECTION section = {};
		if (GetObject(GetCurrentObject(dc, OBJ_BITMAP), sizeof(section), &section) != sizeof(section) || !section.dsBm.bmBits) return false;
		w = section.dsBm.bmWidth;
		h = section.dsBm.bmHeight;
		stride = section.dsBm.bmWidthBytes / 4;
		// Every Canvas is top-down; GetObject reports a positive height for those too, so it cannot say.
		bits = static_cast<uint32_t *>(section.dsBm.bmBits);
		return true;
	}
	void Blend(int x, int y, COLORREF c, float a)
	{
		if (x < 0 || y < 0 || x >= w || y >= h) return;
		uint32_t &px = bits[static_cast<ptrdiff_t>(y) * stride + x];
		const int k = static_cast<int>(a * 255);
		const int b = px & 255, g = px >> 8 & 255, r = px >> 16 & 255;
		px = (px & 0xff000000u) | ((r + (GetRValue(c) - r) * k / 255) << 16) | ((g + (GetGValue(c) - g) * k / 255) << 8) | (b + (GetBValue(c) - b) * k / 255);
	}
	void Segment(float x0, float y0, float x1, float y1, float width, COLORREF c)
	{
		const float half = width / 2, reach = half + 1;
		const int left = static_cast<int>(std::floor(std::min(x0, x1) - reach)), right = static_cast<int>(std::ceil(std::max(x0, x1) + reach));
		const int top = static_cast<int>(std::floor(std::min(y0, y1) - reach)), bottom = static_cast<int>(std::ceil(std::max(y0, y1) + reach));
		const float dx = x1 - x0, dy = y1 - y0, length2 = dx * dx + dy * dy;
		for (int y = top; y <= bottom; y++) {
			for (int x = left; x <= right; x++) {
				const float px = x + 0.5f - x0, py = y + 0.5f - y0;
				const float t = length2 > 0 ? std::max(0.0f, std::min(1.0f, (px * dx + py * dy) / length2)) : 0.0f;
				const float ex = px - t * dx, ey = py - t * dy;
				const float cover = half + 0.5f - std::sqrt(ex * ex + ey * ey);
				if (cover > 0) Blend(x, y, c, std::min(1.0f, cover));
			}
		}
	}
};

// The size of a line as DrawTextW draws it. GetTextExtentPoint32W gives each letter the width of the selected font, but a letter the
// font lacks (the Greek, Cyrillic or symbols of a player's name) is drawn from another font, wider: what was placed after the text by
// that measure, a badge after a name, went over its last letters.
inline SIZE TextExtent(HDC dc, const wchar_t *s, int n)
{
	SIZE sz = {};
	GetTextExtentPoint32W(dc, s, n, &sz);
	if (n <= 0) return sz;
	RECT r = {0, 0, 0, 0};
	DrawTextW(dc, s, n, &r, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
	sz.cx = std::max(sz.cx, r.right - r.left);
	return sz;
}
inline SIZE TextExtent(HDC dc, const std::wstring &s) { return TextExtent(dc, s.c_str(), static_cast<int>(s.size())); }

struct Painter {
	HDC dc;
	float s;
	int ox, oy;
	std::vector<Hit> *hits;
	HFONT fonts[kFontCount] = {};
	int pressAction = -1, pressArg = 0;
	int focusAction = -1, focusArg = 0;
	bool noHover = false;
	// Names of players and texts the game already translated are drawn as they are: a player called "Spartacus" stays so.
	bool raw = false;
	// Inside a scroll pane, the canvas pixels the painting is kept to: Clip only narrows it, Unclip goes back to it, and the mouse is not
	// over anything outside it.
	bool bounded = false;
	RECT bounds = {};
	std::vector<PaneArea> *panes = nullptr;

	int S(int v) const { return static_cast<int>(v * s + 0.5f); }
	RECT R(int x, int y, int w, int h) const { return {S(x), S(y), S(x + w), S(y + h)}; }

	void Font(int i) { SelectObject(dc, fonts[i]); }
	void Fill(int x, int y, int w, int h, COLORREF c)
	{
		RECT r = R(x, y, w, h);
		// Below scale 1 a thin line can round to no width at all, and frames lose a side.
		if (w > 0 && r.right <= r.left) r.right = r.left + 1;
		if (h > 0 && r.bottom <= r.top) r.bottom = r.top + 1;
		// The DC's own brush, recoloured: the same fill without a brush made and deleted in the kernel each time.
		SetDCBrushColor(dc, c);
		FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
	}
	// A shape outlined and filled in one colour with the DC's own pen and brush, which draw as a 1 px CreatePen and a CreateSolidBrush would.
	template <class Draw> void Solid(COLORREF c, const Draw &draw)
	{
		const HGDIOBJ ob = SelectObject(dc, GetStockObject(DC_BRUSH)), op = SelectObject(dc, GetStockObject(DC_PEN));
		SetDCBrushColor(dc, c);
		SetDCPenColor(dc, c);
		draw();
		SelectObject(dc, ob);
		SelectObject(dc, op);
	}
	// A shape over a box in pixels, with smooth edges.
	bool ShapeAt(const RECT &r, bool (*inside)(double, double), COLORREF c)
	{
		return BlendCoverage(dc, r, CachedShapeMask(inside, r.right - r.left, r.bottom - r.top), c);
	}
	void Shape(int x, int y, int w, int h, bool (*inside)(double, double), COLORREF c) { ShapeAt(R(x, y, w, h), inside, c); }
	void Diamond(int cx, int cy, int radius, COLORREF c)
	{
		const int x = S(cx), y = S(cy), r = S(radius);
		if (ShapeAt({x - r, y - r, x + r + 1, y + r + 1}, InUnitDiamond, c)) return;
		POINT pts[4] = {{x, y - r}, {x + r, y}, {x, y + r}, {x - r, y}};
		Solid(c, [&] { Polygon(dc, pts, 4); });
	}
	void ArrowUp(int x, int y, int w, int h, COLORREF c)
	{
		const RECT r = R(x, y, w, h);
		POINT pts[3] = {{r.left, r.bottom}, {r.right, r.bottom}, {(r.left + r.right) / 2, r.top}};
		Solid(c, [&] { Polygon(dc, pts, 3); });
	}
	void ArrowRight(int x, int y, int w, int h, COLORREF c)
	{
		const RECT r = R(x, y, w, h);
		POINT pts[3] = {{r.left, r.top}, {r.left, r.bottom}, {r.right, (r.top + r.bottom) / 2}};
		Solid(c, [&] { Polygon(dc, pts, 3); });
	}
	void ArrowLeft(int x, int y, int w, int h, COLORREF c)
	{
		const RECT r = R(x, y, w, h);
		POINT pts[3] = {{r.right, r.top}, {r.right, r.bottom}, {r.left, (r.top + r.bottom) / 2}};
		Solid(c, [&] { Polygon(dc, pts, 3); });
	}
	void Spinner(int cx, int cy, int radius, int dot, DWORD tick)
	{
		const int n = 12;
		const int head = static_cast<int>((tick / 70) % n);
		for (int i = 0; i < n; i++) {
			const double a = i * 6.283185307 / n - 1.570796327;
			const int px = cx + static_cast<int>(std::lround(std::cos(a) * radius)), py = cy + static_cast<int>(std::lround(std::sin(a) * radius));
			const int k = std::max(0, 255 - ((head - i + n) % n) * 22);
			Ellipse(px - dot / 2, py - dot / 2, dot, dot, RGB(42 + (227 - 42) * k / 255, 39 + (71 - 39) * k / 255, 37 + (76 - 37) * k / 255));
		}
	}
	void ArrowDown(int x, int y, int w, int h, COLORREF c)
	{
		const RECT r = R(x, y, w, h);
		POINT pts[3] = {{r.left, r.top}, {r.right, r.top}, {(r.left + r.right) / 2, r.bottom}};
		Solid(c, [&] { Polygon(dc, pts, 3); });
	}
	void Line(int x1, int y1, int x2, int y2, COLORREF c, int width = 1)
	{
		LOGBRUSH lb = {BS_SOLID, c, 0};
		HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_FLAT, std::max(1, S(width)), &lb, 0, nullptr);
		HGDIOBJ old = SelectObject(dc, pen);
		MoveToEx(dc, S(x1), S(y1), nullptr);
		LineTo(dc, S(x2), S(y2));
		SelectObject(dc, old);
		DeleteObject(pen);
	}
	void Ellipse(int x, int y, int w, int h, COLORREF c)
	{
		if (ShapeAt(R(x, y, w, h), InUnitEllipse, c)) return;
		const RECT r = R(x, y, w, h);
		Solid(c, [&] { ::Ellipse(dc, r.left, r.top, r.right, r.bottom); });
	}
	void RoundRect(int x, int y, int w, int h, int radius, COLORREF c)
	{
		const RECT r = R(x, y, w, h);
		Solid(c, [&] { ::RoundRect(dc, r.left, r.top, r.right, r.bottom, S(radius), S(radius)); });
	}
	// What a border of that width leaves of the rounded box. It goes in by whole pixels, the same on the four sides: a box one unit smaller
	// can round to the same side as the one under it, and below scale 1 the border loses that side.
	void RoundInside(int x, int y, int w, int h, int radius, COLORREF c, int border = 1)
	{
		RECT r = R(x, y, w, h);
		const int in = std::max(1, S(border)), round = S(std::max(0, radius - border));
		InflateRect(&r, -in, -in);
		if (r.right <= r.left || r.bottom <= r.top) return;
		Solid(c, [&] { ::RoundRect(dc, r.left, r.top, r.right, r.bottom, round, round); });
	}
	void RoundBox(int x, int y, int w, int h, int radius, COLORREF edge, COLORREF face, int border = 1)
	{
		RoundRect(x, y, w, h, radius, edge);
		RoundInside(x, y, w, h, radius, face, border);
	}
	void Frame(int x, int y, int w, int h, COLORREF c)
	{
		Fill(x, y, w, 1, c);
		Fill(x, y + h - 1, w, 1, c);
		Fill(x, y, 1, h, c);
		Fill(x + w - 1, y, 1, h, c);
	}
	void Image(int x, int y, int w, int h, const uint32_t *bgra, int iw, int ih)
	{
		if (!bgra || iw <= 0 || ih <= 0) return;
		const RECT r = R(x, y, w, h);
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = iw;
		bi.bmiHeader.biHeight = -ih;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		const int old = SetStretchBltMode(dc, HALFTONE);
		SetBrushOrgEx(dc, 0, 0, nullptr);
		StretchDIBits(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 0, 0, iw, ih, bgra, &bi, DIB_RGB_COLORS, SRCCOPY);
		SetStretchBltMode(dc, old);
	}
	// The picture filling the box without stretching: what does not fit its shape is cut evenly from both sides (or top and bottom).
	void ImageCover(int x, int y, int w, int h, const uint32_t *bgra, int iw, int ih)
	{
		if (!bgra || iw <= 0 || ih <= 0 || w <= 0 || h <= 0) return;
		int sx = 0, sy = 0, sw = iw, sh = ih;
		if (static_cast<int64_t>(iw) * h > static_cast<int64_t>(ih) * w) {
			sw = std::max(1, static_cast<int>(static_cast<int64_t>(ih) * w / h));
			sx = (iw - sw) / 2;
		}
		else {
			sh = std::max(1, static_cast<int>(static_cast<int64_t>(iw) * h / w));
			sy = (ih - sh) / 2;
		}
		const RECT r = R(x, y, w, h);
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = iw;
		// The rows kept start the bitmap: a top-down DIB's source y is not counted from its top by StretchDIBits.
		bi.bmiHeader.biHeight = -sh;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		const int old = SetStretchBltMode(dc, HALFTONE);
		SetBrushOrgEx(dc, 0, 0, nullptr);
		StretchDIBits(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, sx, 0, sw, sh, bgra + static_cast<size_t>(sy) * iw, &bi, DIB_RGB_COLORS,
			SRCCOPY);
		SetStretchBltMode(dc, old);
	}
	// The picture over what is already there at `alpha` (0-255), for one picture fading into another.
	void ImageBlend(int x, int y, int w, int h, const uint32_t *bgra, int iw, int ih, int alpha)
	{
		if (alpha >= 255) {
			Image(x, y, w, h, bgra, iw, ih);
			return;
		}
		const RECT r = R(x, y, w, h);
		const int dw = r.right - r.left, dh = r.bottom - r.top;
		if (!bgra || iw <= 0 || ih <= 0 || alpha <= 0 || dw <= 0 || dh <= 0) return;
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, dw, dh);
		HGDIOBJ prev = SelectObject(mem, bmp);
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = iw;
		bi.bmiHeader.biHeight = -ih;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		SetStretchBltMode(mem, HALFTONE);
		SetBrushOrgEx(mem, 0, 0, nullptr);
		StretchDIBits(mem, 0, 0, dw, dh, 0, 0, iw, ih, bgra, &bi, DIB_RGB_COLORS, SRCCOPY);
		const BLENDFUNCTION blend = {AC_SRC_OVER, 0, static_cast<BYTE>(alpha), 0};
		GdiAlphaBlend(dc, r.left, r.top, dw, dh, mem, 0, 0, dw, dh, blend);
		SelectObject(mem, prev);
		DeleteObject(bmp);
		DeleteDC(mem);
	}
	// The selected font at `ratio` of its height while it is in scope (1 or more leaves it as it is): for a text that does not fit its box,
	// which a smaller letter shows whole instead of cut with "...".
	struct ShrunkFont {
		HDC dc;
		HFONT font = nullptr;
		HGDIOBJ old = nullptr;
		ShrunkFont(HDC d, float ratio) : dc(d)
		{
			LOGFONTW lf = {};
			if (ratio >= 1.0f || !GetObjectW(GetCurrentObject(dc, OBJ_FONT), sizeof(lf), &lf) || !lf.lfHeight) return;
			const LONG h = static_cast<LONG>(std::abs(lf.lfHeight) * ratio);
			lf.lfHeight = lf.lfHeight < 0 ? -std::max<LONG>(h, 1) : std::max<LONG>(h, 1);
			lf.lfWidth = 0;
			if ((font = CreateFontIndirectW(&lf)) != nullptr) old = SelectObject(dc, font);
		}
		~ShrunkFont()
		{
			if (!font) return;
			SelectObject(dc, old);
			DeleteObject(font);
		}
		ShrunkFont(const ShrunkFont &) = delete;
		ShrunkFont &operator=(const ShrunkFont &) = delete;
	};
	// How small a text may get to fit its box before it is cut.
	static constexpr float kMinShrink = 0.72f;
	static float FitRatio(LONG need, LONG avail) { return need > avail && need > 0 ? std::max(kMinShrink, static_cast<float>(avail) / need * 0.98f) : 1.0f; }
	// A text still cut with "..." in its smallest letter, once per text: the place that needs a wider or taller box.
	static void ReportCut(const std::wstring &ws, LONG need, LONG avail)
	{
		static std::mutex mx;
		static std::set<std::wstring> seen;
		{
			std::lock_guard<std::mutex> lock(mx);
			if (seen.size() >= 500 || !seen.insert(ws).second) return;
		}
		char text[512];
		const int n = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(std::min<size_t>(ws.size(), 160)), text, sizeof(text) - 1, nullptr, nullptr);
		text[n > 0 ? n : 0] = 0;
		LogW("ui", "text cut: \"%s\" needs %ld px and has %ld", text, static_cast<long>(need), static_cast<long>(avail));
	}

	void Text(int x, int y, int w, int h, const std::string &t, COLORREF c, UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE)
	{
		RECT r = R(x, y, w, h);
		SetTextColor(dc, c);
		std::wstring ws = W(raw ? t : Tr(t));
		// A line too long for its box: on the lines it needs if the box has room for more, placed as the single line would have been;
		// otherwise in a smaller letter. Only what does not fit either way is cut with "...".
		if ((fmt & DT_SINGLELINE) && !ws.empty()) {
			SIZE sz = {};
			TEXTMETRICW tm = {};
			sz = TextExtent(dc, ws);
			GetTextMetricsW(dc, &tm);
			const LONG avail = r.right - r.left, boxH = r.bottom - r.top;
			if (sz.cx > avail) {
				const auto wrapped = [&]() {
					TEXTMETRICW now = {};
					GetTextMetricsW(dc, &now);
					if (now.tmHeight <= 0 || boxH < 2 * now.tmHeight) return false;
					const UINT wrap = (fmt & ~(DT_SINGLELINE | DT_VCENTER | DT_BOTTOM)) | DT_WORDBREAK | DT_NOPREFIX;
					RECT calc = r;
					DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &calc, wrap | DT_CALCRECT);
					if (calc.bottom - calc.top > boxH) ReportCut(ws, calc.bottom - calc.top, boxH);
					const LONG th = std::min(calc.bottom - calc.top, boxH);
					RECT at = r;
					if (fmt & DT_VCENTER) at.top += (boxH - th) / 2;
					else if (fmt & DT_BOTTOM) at.top = r.bottom - th;
					DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &at, wrap | DT_END_ELLIPSIS);
					return true;
				};
				if (wrapped()) return;
				ShrunkFont shrunk(dc, FitRatio(sz.cx, avail));
				sz = TextExtent(dc, ws);
				if (sz.cx > avail && wrapped()) return;
				if (sz.cx > avail) ReportCut(ws, sz.cx, avail);
				DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &r, fmt | DT_NOPREFIX | DT_END_ELLIPSIS);
				return;
			}
		}
		DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &r, fmt | DT_NOPREFIX | DT_END_ELLIPSIS);
	}
	// Uppercase, with the letter spacing a plain DrawText cannot align on its own.
	void TextCaps(int x, int y, int w, int h, const std::string &t, COLORREF c, UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE, int spacing = 1)
	{
		std::wstring ws = W(raw ? t : Tr(t));
		if (!ws.empty()) CharUpperBuffW(&ws[0], static_cast<DWORD>(ws.size()));
		SetTextColor(dc, c);
		const int old = SetTextCharacterExtra(dc, S(spacing));
		RECT r = R(x, y, w, h);
		SIZE sz = {};
		sz = TextExtent(dc, ws);
		const int avail = r.right - r.left;
		// Too long for its box: a smaller letter first, then cut.
		ShrunkFont shrunk(dc, (fmt & DT_SINGLELINE) ? FitRatio(sz.cx, avail) : 1.0f);
		if (shrunk.font) sz = TextExtent(dc, ws);
		// DrawText's own ellipsis leaves out the letter spacing, so a spaced label was cut mid-letter: trim it here instead.
		if (sz.cx > avail && (fmt & DT_SINGLELINE) && ws.size() > 1) {
			ReportCut(ws, sz.cx, avail);
			const std::wstring dots = L"\x2026";
			std::wstring cut = ws;
			while (cut.size() > 1) {
				cut.pop_back();
				while (!cut.empty() && cut.back() == L' ') cut.pop_back();
				const std::wstring tryText = cut + dots;
				sz = TextExtent(dc, tryText);
				if (sz.cx <= avail) break;
			}
			ws = cut + dots;
		}
		if (sz.cx < avail) {
			if (fmt & DT_CENTER) r.left += (avail - sz.cx) / 2;
			else if (fmt & DT_RIGHT) r.left = r.right - sz.cx;
		}
		DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &r, ((fmt & ~(DT_CENTER | DT_RIGHT)) | DT_LEFT) | DT_NOPREFIX | DT_END_ELLIPSIS);
		SetTextCharacterExtra(dc, old);
	}
	int CapsWidth(const std::string &t, int spacing = 1)
	{
		std::wstring ws = W(raw ? t : Tr(t));
		if (!ws.empty()) CharUpperBuffW(&ws[0], static_cast<DWORD>(ws.size()));
		const int old = SetTextCharacterExtra(dc, S(spacing));
		SIZE sz = {};
		sz = TextExtent(dc, ws);
		SetTextCharacterExtra(dc, old);
		return static_cast<int>(sz.cx / s + 0.99f);
	}
	int TextWrapped(int x, int y, int w, int h, const std::string &t, COLORREF c, UINT align = DT_LEFT)
	{
		RECT r = R(x, y, w, h);
		SetTextColor(dc, c);
		std::wstring ws = W(raw ? t : Tr(t));
		RECT calc = r;
		DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &calc, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
		// Taller than its box: a smaller letter (its lines shrink with its width, so by the square root) before cutting the last line.
		const LONG need = calc.bottom - calc.top, boxH = r.bottom - r.top;
		const float ratio = need > boxH && need > 0 ? std::max(kMinShrink, std::sqrt(static_cast<float>(boxH) / need) * 0.97f) : 1.0f;
		ShrunkFont shrunk(dc, ratio);
		if (shrunk.font) {
			calc = r;
			DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &calc, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
		}
		if (calc.bottom - calc.top > boxH) ReportCut(ws, calc.bottom - calc.top, boxH);
		DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &r, align | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
		return static_cast<int>((std::min(calc.bottom, r.bottom) - r.top) / s);
	}
	int Measure(int w, const std::string &t)
	{
		RECT r = {0, 0, S(w), 0};
		std::wstring ws = W(raw ? t : Tr(t));
		DrawTextW(dc, ws.c_str(), static_cast<int>(ws.size()), &r, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
		return static_cast<int>((r.bottom - r.top) / s + 0.99f);
	}
	// How far under the top of a line its letters stand, in canvas pixels and in the font in use: two texts side by side are level when they
	// stand on the same pixel.
	int Ascent() const
	{
		TEXTMETRICW m = {};
		GetTextMetricsW(dc, &m);
		return m.tmAscent;
	}
	// Paints as if everything were `px` canvas pixels further down.
	template <class Draw> void Lowered(int px, const Draw &draw)
	{
		POINT was = {};
		OffsetViewportOrgEx(dc, 0, px, &was);
		draw();
		SetViewportOrgEx(dc, was.x, was.y, nullptr);
	}
	int TextWidth(const std::string &t)
	{
		const std::wstring ws = W(raw ? t : Tr(t));
		SIZE sz = {};
		sz = TextExtent(dc, ws);
		return static_cast<int>(sz.cx / s + 0.99f);
	}
	float TextWidthExact(const std::string &t)
	{
		const std::wstring ws = W(raw ? t : Tr(t));
		SIZE sz = {};
		sz = TextExtent(dc, ws);
		return static_cast<float>(sz.cx) / s;
	}
	std::vector<std::wstring> WrapLines(const std::string &t, int firstIndent, int width)
	{
		const std::wstring ws = W(t);
		std::vector<std::wstring> lines;
		std::wstring cur;
		auto fits = [&](const std::wstring &text, int limit) { return LineWidth(dc, text) <= S(limit); };
		auto limit = [&]() { return lines.empty() ? width - firstIndent : width; };
		size_t pos = 0;
		while (pos <= ws.size()) {
			size_t end = ws.find(L' ', pos);
			if (end == std::wstring::npos) end = ws.size();
			std::wstring word = ws.substr(pos, end - pos);
			pos = end + 1;
			if (word.empty() && end != ws.size()) {
				if (!cur.empty()) cur += L' ';
				continue;
			}
			const std::wstring joined = cur.empty() ? word : cur + L' ' + word;
			if (fits(joined, limit())) {
				cur = joined;
				continue;
			}
			if (!cur.empty()) {
				lines.push_back(cur);
				cur.clear();
			}
			while (!word.empty() && !fits(word, limit())) {
				const int count = LineFit(dc, word, S(limit()));
				lines.push_back(word.substr(0, count));
				word.erase(0, count);
			}
			cur = word;
		}
		if (!cur.empty() || lines.empty()) lines.push_back(cur);
		return lines;
	}
	void LineW(int x, int y, int w, int h, const std::wstring &ws, COLORREF c)
	{
		RECT r = R(x, y, w, h);
		DrawLine(dc, r, ws, c);
	}
	// Keeps the painting inside `r` (canvas pixels), or inside the pane's bounds without one.
	void ClipPixels(const RECT *r)
	{
		if (!r && !bounded) {
			SelectClipRgn(dc, nullptr);
			return;
		}
		RECT c = r ? *r : bounds;
		if (r && bounded && !IntersectRect(&c, r, &bounds)) c = {0, 0, 0, 0};
		HRGN g = CreateRectRgn(c.left, c.top, c.right, c.bottom);
		SelectClipRgn(dc, g);
		DeleteObject(g);
	}
	void Clip(int x, int y, int w, int h)
	{
		const RECT r = R(x, y, w, h);
		ClipPixels(&r);
	}
	void Unclip() { ClipPixels(nullptr); }
	void AddHit(int x, int y, int w, int h, int action, int arg = 0)
	{
		RECT r = R(x, y, w, h);
		if (bounded && !IntersectRect(&r, &r, &bounds)) return;
		OffsetRect(&r, ox, oy);
		hits->push_back({r, action, arg});
		if (action >= 0 && action == focusAction && arg == focusArg) {
			Frame(x, y, w, h, pal::text);
			Frame(x + 1, y + 1, w - 2, h - 2, pal::text);
		}
	}
	bool Hover(int x, int y, int w, int h, int mx, int my) const
	{
		if (noHover) return false;
		const POINT inCanvas = {mx - ox, my - oy};
		if (bounded && !PtInRect(&bounds, inCanvas)) return false;
		const RECT r = R(x, y, w, h);
		return PtInRect(&r, inCanvas) != 0;
	}
	static const int kToggleW = 26, kToggleH = 13;
	void Toggle(int x, int y, bool on, bool enabled, bool hover)
	{
		Fill(x, y, kToggleW, kToggleH, !enabled ? (on ? pal::redLocked : pal::field) : on ? (hover ? pal::redPressed : pal::red) : pal::field);
		Frame(x, y, kToggleW, kToggleH, !enabled ? (on ? pal::redLocked : pal::hairline) : on ? (hover ? pal::redPressed : pal::red) : hover ? pal::edgeHot : pal::edge);
		const int kx = on ? x + kToggleW - kToggleH + 2 : x + 2, knob = kToggleH - 4;
		Fill(kx, y + 2, knob, knob, !enabled ? (on ? pal::caption : pal::disabled) : on ? pal::onRed : pal::caption);
	}
	// How wide a Button must be for its label to show whole in `font`, and never narrower than `minW`.
	int ButtonWidth(const std::string &label, int minW, int font = 4)
	{
		Font(font);
		return std::max(minW, CapsWidth(label, 1) + 24);
	}
	void Button(int x, int y, int w, int h, const std::string &label, int action, int arg, int mx, int my,
		bool enabled = true, bool strong = false, int font = 1)
	{
		const bool hov = enabled && Hover(x, y, w, h, mx, my);
		const bool down = enabled && action == pressAction && arg == pressArg;
		const COLORREF fill = !enabled ? pal::field : strong ? (hov || down ? pal::redPressed : pal::red) : (hov || down ? pal::buttonHover : pal::button);
		Fill(x, y, w, h, fill);
		Font(font);
		// A label too long for a narrow button takes the small type before it is shortened.
		if ((font == 0 || font == 1) && CapsWidth(label, 1) > w - 16) Font(4);
		TextCaps(x, y, w, h, label, !enabled ? pal::disabled : strong ? pal::onRed : pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
		if (enabled) AddHit(x, y, w, h, action, arg);
	}
	// A secondary button's block: lit whole under the mouse or while pressed.
	void Well(int x, int y, int w, int h, bool hot) { Fill(x, y, w, h, hot ? pal::wellHover : pal::well); }
	// A tab or segment's block: the chosen one, and the one under the mouse, lit inside it, so a row of them reads as one bar.
	void WellSegment(int x, int y, int w, int h, bool on, bool hot)
	{
		Fill(x, y, w, h, pal::well);
		const int in = h >= 36 ? 4 : 2;
		if (on || hot) Fill(x + in, y + in, w - 2 * in, h - 2 * in, on ? pal::wellOn : pal::wellHover);
	}
};

inline void DrawDiscordIcon(Painter &p, int x, int y, int size)
{
	const COLORREF blurple = RGB(88, 101, 242);
	p.RoundRect(x, y + size / 8, size, size * 3 / 4, size / 3, blurple);
	p.Ellipse(x + size / 6, y + size * 3 / 4 - size / 10, size / 4, size / 4, blurple);
	p.Ellipse(x + size - size / 6 - size / 4, y + size * 3 / 4 - size / 10, size / 4, size / 4, blurple);
	const int eye = size / 5 > 3 ? size / 5 : 3;
	p.Ellipse(x + size / 4, y + size * 3 / 8, eye, eye + 1, RGB(255, 255, 255));
	p.Ellipse(x + size - size / 4 - eye, y + size * 3 / 8, eye, eye + 1, RGB(255, 255, 255));
}

inline std::string HumanBytes(uint64_t b)
{
	char buf[32];
	if (b >= 1024ull * 1024 * 1024) sprintf_s(buf, "%.1f GB", b / 1073741824.0);
	else if (b >= 1024 * 1024) sprintf_s(buf, "%.1f MB", b / 1048576.0);
	else sprintf_s(buf, "%.0f KB", b / 1024.0);
	return buf;
}

inline std::string TransferText(uint64_t done, uint64_t total, double perSecond)
{
	std::string out;
	if (total) out = std::to_string(std::min<uint64_t>(100, done * 100 / total)) + " %  ·  ";
	out += HumanBytes(done) + (total ? Tr(" of ") + HumanBytes(total) : "");
	if (perSecond > 1024) out += "  ·  " + HumanBytes(static_cast<uint64_t>(perSecond)) + "/s";
	return out;
}

// The bar a screen is dragging, kept between messages: the id it painted it with and how far below the thumb's top it was taken.
struct ScrollDrag {
	int id = -1;
	int grab = 0;
};

// Where a bar asks its screen to scroll: none when `id` is below 0.
struct ScrollTo {
	int id = -1;
	int pos = 0;
};

struct ScrollbarLook {
	int width = 6;
	// The track is centred under the thumb: -1 makes it as wide as the thumb, 0 leaves it out.
	int trackWidth = -1;
	int minThumb = 20;
	// How far to each side of the thumb the mouse still takes the bar.
	int grip = 4;
	COLORREF track = pal::field, thumb = pal::lineStrong;
};

// Draws the track and the thumb, lit while the mouse is over the bar or drags it, and returns where the thumb went.
inline ThumbSpan DrawScrollbar(Painter &p, int x, int y, int h, const ScrollSpan &span, bool dragged, int mx, int my, const ScrollbarLook &look = {})
{
	if (span.max <= 0 || h <= 0) return {};
	const ThumbSpan t = ScrollThumb(span, h, look.minThumb);
	const int trackW = look.trackWidth < 0 ? look.width : look.trackWidth;
	if (trackW > 0) p.Fill(x + (look.width - trackW) / 2, y, trackW, h, look.track);
	const bool hot = dragged || p.Hover(x - look.grip, y, look.width + 2 * look.grip, h, mx, my);
	p.Fill(x, y + t.top, look.width, t.len, hot ? pal::edgeHot : look.thumb);
	return t;
}

// A vertical bar whose thumb's left edge is at x. It goes into the hits with the screen's `id`, so ScrollbarMouse can drag and page it.
inline ThumbSpan PaintScrollbar(Painter &p, int id, int x, int y, int h, const ScrollSpan &span, const ScrollDrag &drag, int mx, int my,
	const ScrollbarLook &look = {})
{
	const ThumbSpan t = DrawScrollbar(p, x, y, h, span, id >= 0 && drag.id == id, mx, my, look);
	if (span.max <= 0 || h <= 0 || !p.hits) return t;
	// Whole, not cut to a pane around it: the drag maps the mouse along the full track.
	RECT r = p.R(x - look.grip, y, look.width + 2 * look.grip, h), shown;
	if (p.bounded && !IntersectRect(&shown, &r, &p.bounds)) return t;
	OffsetRect(&r, p.ox, p.oy);
	p.hits->push_back({r, kHitScrollbar, id});
	Hit &hit = p.hits->back();
	hit.span = {ScrollClamp(span.pos, span.max), span.max, std::max(1, span.page)};
	hit.thumbTop = p.oy + p.S(y + t.top);
	hit.thumbLen = p.S(y + t.top + t.len) - p.S(y + t.top);
	return t;
}

inline const Hit *TopHitAt(const std::vector<Hit> &hits, POINT at)
{
	for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
		if (PtInRect(&it->r, at)) return &*it;
	}
	return nullptr;
}

// Gives a mouse message to the bars of the last frame's hits. A press on a thumb drags it until the button is let go, even outside the bar,
// and keeps the point where it was taken under the mouse; a press on the track pages towards the click. True when a bar took the message,
// and then `to` says which bar scrolls and to where.
inline bool ScrollbarMouse(ScrollDrag &drag, const std::vector<Hit> &hits, UINT msg, WPARAM wp, POINT at, ScrollTo &to)
{
	to = ScrollTo();
	switch (msg) {
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		const Hit *bar = TopHitAt(hits, at);
		if (!bar || bar->action != kHitScrollbar) return false;
		if (at.y >= bar->thumbTop && at.y < bar->thumbTop + bar->thumbLen) {
			drag.id = bar->arg;
			drag.grab = at.y - bar->thumbTop;
		}
		else {
			to.id = bar->arg;
			to.pos = ScrollPaged(bar->span, at.y < bar->thumbTop ? -1 : 1);
		}
		return true;
	}
	case WM_MOUSEMOVE: {
		if (drag.id < 0) return false;
		// The release can happen where the window doesn't hear it.
		if (!(wp & MK_LBUTTON)) {
			drag = ScrollDrag();
			return false;
		}
		const Hit *bar = nullptr;
		for (auto it = hits.rbegin(); it != hits.rend() && !bar; ++it) {
			if (it->action == kHitScrollbar && it->arg == drag.id) bar = &*it;
		}
		if (!bar) {
			drag = ScrollDrag();
			return false;
		}
		to.id = drag.id;
		to.pos = ScrollAtThumb(bar->span.max, bar->r.bottom - bar->r.top, bar->thumbLen, at.y - drag.grab - bar->r.top);
		return true;
	}
	case WM_LBUTTONUP:
		if (drag.id < 0) return false;
		drag = ScrollDrag();
		return true;
	default: return false;
	}
}

struct Canvas {
	HDC dc = nullptr;
	HBITMAP bmp = nullptr;
	HGDIOBJ old = nullptr;
	uint32_t *bits = nullptr;
	int w = 0, h = 0;
	bool Ensure(int nw, int nh)
	{
		if (dc && nw == w && nh == h) return true;
		Release();
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = nw;
		bi.bmiHeader.biHeight = -nh;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		dc = CreateCompatibleDC(nullptr);
		bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void **>(&bits), nullptr, 0);
		if (!dc || !bmp) {
			Release();
			return false;
		}
		old = SelectObject(dc, bmp);
		SetBkMode(dc, TRANSPARENT);
		w = nw;
		h = nh;
		return true;
	}
	void Release()
	{
		if (dc && old) SelectObject(dc, old);
		if (bmp) DeleteObject(bmp);
		if (dc) DeleteDC(dc);
		dc = nullptr;
		bmp = nullptr;
		bits = nullptr;
		w = h = 0;
	}
};

inline HFONT g_fonts[kFontCount] = {};
inline float g_fontScale = 0;

// The fonts made so far, kept for good (see EnsureFonts): the brand faces by (face, size in pixels) and the shared sets by scale.
struct FontCaches {
	std::mutex lock;
	std::map<std::tuple<unsigned, int, int>, HFONT> brand;
	std::map<std::pair<unsigned, int>, std::vector<HFONT>> sets;
};
inline FontCaches &GetFontCaches()
{
	static FontCaches caches;
	return caches;
}
// Bumped by FontsChanged. The caches above are keyed by it, and a screen that keeps fonts of its own makes them again when this is not the number
// it made them under.
inline std::atomic<unsigned> g_fontGeneration{0};
inline unsigned g_fontsMadeUnder = 0;

// The brand's typefaces, for this process only (nothing is installed in Windows): true when all of them loaded.
inline bool LoadBrandFonts()
{
	static int loaded = -1;
	if (loaded >= 0) return loaded != 0;
	wchar_t exe[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, exe, MAX_PATH);
	std::wstring dir(exe);
	// Not "fonts", where up to 1.2.1 they were: Windows holds the files of the fonts a game has loaded, and the in-game updater of those
	// versions could not overwrite them, so a new folder lets it update.
	dir = dir.substr(0, dir.find_last_of(L'\\') + 1) + L"imperivm-resurrected\\typefaces\\";
	int ok = 0;
	for (const wchar_t *file : pal::kBrandFontFiles) ok += AddFontResourceExW((dir + file).c_str(), FR_PRIVATE, nullptr) > 0 ? 1 : 0;
	loaded = ok == static_cast<int>(sizeof(pal::kBrandFontFiles) / sizeof(pal::kBrandFontFiles[0])) ? 1 : 0;
	return loaded != 0;
}

// The text and interface families for screens that make their own fonts.
inline const wchar_t *BodyFace()
{
	return LoadBrandFonts() ? pal::kFontBody : pal::kFontBodyFallback;
}
inline const wchar_t *UiFace()
{
	return LoadBrandFonts() ? pal::kFontUi : pal::kFontUiFallback;
}

enum class BrandFace { Body, BodyBold, Ui, UiStrong, Display, BodyItalic, BodyBoldItalic };

// A brand face at a size the shared set doesn't have, for the screens laid out on the whole screen. Made once per size in pixels and
// never deleted: a frame's DC may still hold the last one, and only a change of resolution adds new ones.
inline HFONT BrandFont(BrandFace face, int size, float s)
{
	FontCaches &caches = GetFontCaches();
	std::map<std::tuple<unsigned, int, int>, HFONT> &cache = caches.brand;
	const int px = std::max(1, static_cast<int>(size * s + 0.5f));
	std::lock_guard<std::mutex> guard(caches.lock);
	const auto key = std::make_tuple(g_fontGeneration.load(), static_cast<int>(face), px);
	const auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	const bool brand = LoadBrandFonts();
	const wchar_t *name = pal::kFontBodyFallback;
	int weight = FW_NORMAL;
	switch (face) {
	case BrandFace::Body:
	case BrandFace::BodyItalic: name = brand ? pal::kFontBody : pal::kFontBodyFallback; break;
	case BrandFace::BodyBold:
	case BrandFace::BodyBoldItalic:
		name = brand ? pal::kFontBody : pal::kFontBodyFallback;
		weight = FW_BOLD;
		break;
	case BrandFace::Ui: name = brand ? pal::kFontUi : pal::kFontUiFallback; break;
	case BrandFace::UiStrong:
		name = brand ? pal::kFontUiStrong : pal::kFontUiFallback;
		weight = brand ? pal::kFontUiStrongWeight : FW_SEMIBOLD;
		break;
	// League Gothic has one weight: asking it bold would make Windows smear a fake one.
	case BrandFace::Display: name = brand ? pal::kFontDisplay : pal::kFontDisplayFallback; break;
	}
	const bool italic = face == BrandFace::BodyItalic || face == BrandFace::BodyBoldItalic;
	return cache[key] = CreateFontW(-px, 0, 0, 0, weight, italic, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
			   DEFAULT_PITCH, name);
}

// One set of fonts per scale, kept for good as BrandFont keeps its own: screens of different scales can draw in the same frame, and a
// font deleted while a canvas still has it selected is never freed, so swapping one set for another leaked a set each time.
inline void EnsureFonts(float s)
{
	const unsigned generation = g_fontGeneration.load();
	if (g_fonts[0] && g_fontScale == s && g_fontsMadeUnder == generation) return;
	std::vector<HFONT> &set = GetFontCaches().sets[{generation, static_cast<int>(s * 1000 + 0.5f)}];
	g_fontsMadeUnder = generation;
	if (set.size() == kFontCount) {
		std::copy(set.begin(), set.end(), g_fonts);
		g_fontScale = s;
		return;
	}
	auto make = [s](int size, int weight, const wchar_t *face) {
		return CreateFontW(-static_cast<int>(size * s + 0.5f), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
	};
	if (LoadBrandFonts()) {
		// League Gothic has one weight: asking it bold would make Windows smear a fake one.
		g_fonts[0] = make(15, FW_NORMAL, pal::kFontBody);
		g_fonts[1] = make(15, FW_BOLD, pal::kFontBody);
		g_fonts[2] = make(22, FW_NORMAL, pal::kFontDisplay);
		g_fonts[3] = make(13, FW_NORMAL, pal::kFontUi);
		g_fonts[4] = make(13, pal::kFontUiStrongWeight, pal::kFontUiStrong);
		g_fonts[5] = make(30, FW_NORMAL, pal::kFontDisplay);
	}
	else {
		g_fonts[0] = make(15, FW_NORMAL, pal::kFontBodyFallback);
		g_fonts[1] = make(15, FW_BOLD, pal::kFontBodyFallback);
		g_fonts[2] = make(22, FW_BOLD, pal::kFontDisplayFallback);
		g_fonts[3] = make(13, FW_NORMAL, pal::kFontUiFallback);
		g_fonts[4] = make(13, FW_SEMIBOLD, pal::kFontUiFallback);
		g_fonts[5] = make(30, FW_NORMAL, pal::kFontDisplayFallback);
	}
	set.assign(g_fonts, g_fonts + kFontCount);
	g_fontScale = s;
}

// The typefaces (pal::kFont*) changed: the fonts made from the old ones are not used again. They are not deleted, a DC may still have one
// selected (a font a theme leaves behind is a few kilobytes). The render thread only, between two frames.
inline void FontsChanged()
{
	g_fontGeneration++;
}

inline void Blend(uint32_t *buf, int w, int h, const Canvas &c, int ox, int oy, int alpha)
{
	// The rows and columns of the canvas that land on the frame, worked out once instead of for each pixel.
	const int x0 = std::max(0, -ox), x1 = std::min(c.w, w - ox), y0 = std::max(0, -oy), y1 = std::min(c.h, h - oy);
	if (x0 >= x1 || y0 >= y1) return;
	for (int y = y0; y < y1; y++) {
		const uint32_t *srow = c.bits + static_cast<size_t>(y) * c.w;
		uint32_t *drow = buf + static_cast<size_t>(oy + y) * w;
		if (alpha == 255) {
			// Opaque: the frame under it drops out, and (v * 255) >> 8 is v - 1 with 0 kept at 0 for every channel, which is a saturating
			// subtraction of 1 per byte, 4 pixels at a time. Same pixels as the general formula below.
			const __m128i one = _mm_set1_epi32(0x00010101), opaque = _mm_set1_epi32(static_cast<int>(0xff000000u));
			int x = x0;
			for (; x + 4 <= x1; x += 4) {
				const __m128i s = _mm_loadu_si128(reinterpret_cast<const __m128i *>(srow + x));
				_mm_storeu_si128(reinterpret_cast<__m128i *>(drow + (ox + x)), _mm_or_si128(_mm_subs_epu8(s, one), opaque));
			}
			for (; x < x1; x++) {
				const uint32_t src = srow[x];
				const uint32_t rb = ((src & 0xff00ff) * 255) >> 8, g = ((src & 0x00ff00) * 255) >> 8;
				drow[ox + x] = 0xff000000u | (rb & 0xff00ff) | (g & 0x00ff00);
			}
			continue;
		}
		for (int x = x0; x < x1; x++) {
			const uint32_t src = srow[x];
			uint32_t &dst = drow[ox + x];
			uint32_t rb = ((src & 0xff00ff) * alpha + (dst & 0xff00ff) * (255 - alpha)) >> 8;
			uint32_t g = ((src & 0x00ff00) * alpha + (dst & 0x00ff00) * (255 - alpha)) >> 8;
			dst = OpacityOver(dst, alpha) | (rb & 0xff00ff) | (g & 0x00ff00);
		}
	}
}

// The action of the topmost hit under `at`, with its argument in `arg`; `none` when nothing is there, and then `arg` is left as it was.
inline int HitActionAt(const std::vector<Hit> &hits, POINT at, int &arg, int none)
{
	const Hit *hit = TopHitAt(hits, at);
	if (!hit) return none;
	arg = hit->arg;
	return hit->action;
}

// Names, numbers and texts already in the player's language, drawn as they are: Text would look each one up as a key. The painter is
// left translating, whatever it was doing before.
inline void TextAsIs(Painter &p, int x, int y, int w, int h, const std::string &t, COLORREF c, UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS)
{
	p.raw = true;
	p.Text(x, y, w, h, t, c, fmt);
	p.raw = false;
}

}
