// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cmath>
#include <cstdint>

// The arithmetic of a theme's scrolling main-menu backdrop (theme.json "scroll", sdk/themes.md), apart from the pictures and the window system so
// tests/test_scroll.cpp can try it. The mods/ side reads and bounds the theme's numbers, ui/mainmenuui_view.cpp paints with the rest.
//
// What it copies: the game's own `BmpScroll` control (CVXUIBmpScrollCtl, research repo export/decomp/006c/006c0070.c OnMessage and 006c/006c00e0.c Draw):
// the picture is drawn twice side by side, shifted left by (milliseconds since start * Speed / 1000 + a start position) mod the picture's width. Speed is
// in pixels per second of the game's 1024x768 menu, so a strip 768 pixels high is 30 pixels a second at Speed 30. Ours scales the strip to the height
// of the window and Speed with it: the motion is the same share of the screen at any size.
namespace scroll {

// The menu's design height, the one Speed is measured on.
constexpr double kDesignHeight = 768.0;
// What a strip does when theme.json gives no speed: the game's own AsvrMod/Greek main menus use 30.
constexpr double kDefaultSpeed = 30.0;
// Beyond this (more than a screen's width in two seconds at 1080p) a strip is not scenery any more: the speed is cut to it, whichever sign.
constexpr double kMaxSpeed = 1000.0;
// The strip's picture: 16384 pixels on its long side, 4096 on the short one, 16 Mpixels (64 MB decoded; the 8192x768 of the original AsvrMod VII is 6.3 Mpixels,
// 25 MB). It is kept decoded for as long as the theme is in use, so the limit is about memory (the game is a 32-bit program), not about what a card can draw.
constexpr int kMaxLongSide = 16384, kMaxShortSide = 4096;
constexpr int64_t kMaxPixels = 16ll * 1024 * 1024;
// The most of a strip's milliseconds that count: the position stays exact in a double (1e12 ms is 31 years).
constexpr double kMaxElapsedMs = 1e12;

constexpr bool PictureFits(int64_t w, int64_t h)
{
	return w > 0 && h > 0 && (w > h ? w : h) <= kMaxLongSide && (w > h ? h : w) <= kMaxShortSide && w * h <= kMaxPixels;
}

// A speed from theme.json: a number that is not one (NaN, infinity: JSON has none, but a number like 1e999 reads as one) is the default, and the rest is cut to
// +-kMaxSpeed. Negative is the other direction (the original's Speed is a signed 16 bits, whose negative values it computes with an unsigned wrap, so it has no
// useful meaning there).
inline double SafeSpeed(double v)
{
	if (!std::isfinite(v)) return kDefaultSpeed;
	return v > kMaxSpeed ? kMaxSpeed : v < -kMaxSpeed ? -kMaxSpeed : v;
}

// theme.json "scroll"."rect": the part of the backdrop picture the strip moves in (the picture inside a frame), as fractions 0..1 of the picture: x, y, w, h.
// A rect that is not usable (SafeRect) turns the scroll off: the still backdrop shows whole, frame and picture, which a strip over the whole window would hide.
struct Rect {
	double x = 0, y = 0, w = 1, h = 1;
};
// The least a side may be, as a share of the picture: below it the strip would be a line.
constexpr double kMinRectSide = 0.01;

// A rect from theme.json: what lies outside the picture is cut (`cut` says it did). False for a NaN or infinity, a width or height that is not positive, or
// less than kMinRectSide of the picture left.
inline bool SafeRect(const double (&v)[4], Rect &out, bool &cut)
{
	for (double d : v) {
		if (!std::isfinite(d)) return false;
	}
	if (v[2] <= 0 || v[3] <= 0) return false;
	const double x0 = v[0] < 0 ? 0 : v[0], y0 = v[1] < 0 ? 0 : v[1];
	const double x1 = v[0] + v[2] > 1 ? 1 : v[0] + v[2], y1 = v[1] + v[3] > 1 ? 1 : v[1] + v[3];
	if (!(x1 - x0 >= kMinRectSide) || !(y1 - y0 >= kMinRectSide)) return false;
	out = Rect{x0, y0, x1 - x0, y1 - y0};
	cut = v[0] < 0 || v[1] < 0 || v[0] + v[2] > 1 || v[1] + v[3] > 1;
	return true;
}

// Where the strip is painted in a window w x h: `x, y, w, h` the part of the rect inside the window, in pixels; `fullH` the rect's whole height (the strip is scaled
// to it, and Speed is measured on it); `cutLeft`, `cutTop` the pixels of the rect that lie left of / above the window. No rect is the whole window.
struct Viewport {
	int x = 0, y = 0, w = 0, h = 0, fullH = 0, cutLeft = 0, cutTop = 0;
	bool operator==(const Viewport &o) const
	{
		return x == o.x && y == o.y && w == o.w && h == o.h && fullH == o.fullH && cutLeft == o.cutLeft && cutTop == o.cutTop;
	}
	bool operator!=(const Viewport &o) const { return !(*this == o); }
};

// The rect of a picture picW x picH, as the still backdrop is drawn in a window winW x winH: cover-scaled and centred (ui/fullscreen.cpp ScaleBackdrop, the same
// formula), so the rect follows the picture whatever the window's shape. False when none of it is inside the window (a wide window crops the picture's top and
// bottom, a tall one its sides) or the sizes are not usable.
inline bool ViewportFor(const Rect &r, int picW, int picH, int winW, int winH, Viewport &out)
{
	if (picW <= 0 || picH <= 0 || winW <= 0 || winH <= 0) return false;
	const double scale = std::fmax(static_cast<double>(winW) / picW, static_cast<double>(winH) / picH);
	const double offX = (picW - winW / scale) / 2, offY = (picH - winH / scale) / 2;
	const double l = (r.x * picW - offX) * scale, t = (r.y * picH - offY) * scale;
	const double rr = ((r.x + r.w) * picW - offX) * scale, b = ((r.y + r.h) * picH - offY) * scale;
	const double edges[4] = {l, t, rr, b};
	for (double d : edges) {
		if (!std::isfinite(d) || d < -1e6 || d > 1e6) return false;
	}
	const int x0 = static_cast<int>(std::floor(l + 0.5)), y0 = static_cast<int>(std::floor(t + 0.5));
	const int x1 = static_cast<int>(std::floor(rr + 0.5)), y1 = static_cast<int>(std::floor(b + 0.5));
	const int cx0 = x0 < 0 ? 0 : x0, cy0 = y0 < 0 ? 0 : y0, cx1 = x1 > winW ? winW : x1, cy1 = y1 > winH ? winH : y1;
	if (y1 <= y0 || cx1 <= cx0 || cy1 <= cy0) return false;
	out = Viewport{cx0, cy0, cx1 - cx0, cy1 - cy0, y1 - y0, cx0 - x0, cy0 - y0};
	return true;
}

constexpr int64_t FloorMod(int64_t a, int64_t m)
{
	return m <= 0 ? 0 : (a % m + m) % m;
}

// The strip, scaled to the window's height h, is this many pixels wide (the window's width is covered by repeating it).
constexpr int64_t ScaledWidth(int64_t stripW, int64_t stripH, int64_t h)
{
	return stripW <= 0 || stripH <= 0 || h <= 0 ? 0 : (stripW * h + stripH / 2) / stripH < 1 ? 1 : (stripW * h + stripH / 2) / stripH;
}

// The strip's column, 0 to scaledW - 1, at the window's left edge: `startFrac` (0 to 1: where in the strip it started) plus the distance moved, mod the width.
// Whatever it is given gives a column: a time that is not a number or went back counts as 0, a speed as in SafeSpeed (a NaN is still).
inline int64_t Column(double elapsedMs, double speed, int64_t h, double startFrac, int64_t scaledW)
{
	if (scaledW <= 0) return 0;
	if (!std::isfinite(elapsedMs) || elapsedMs < 0) elapsedMs = 0;
	if (elapsedMs > kMaxElapsedMs) elapsedMs = kMaxElapsedMs;
	speed = std::isfinite(speed) ? SafeSpeed(speed) : 0.0;
	startFrac = std::isfinite(startFrac) ? startFrac - std::floor(startFrac) : 0.0;
	const double width = static_cast<double>(scaledW);
	double pos = startFrac * width + elapsedMs * speed / 1000.0 * static_cast<double>(h < 0 ? 0 : h) / kDesignHeight;
	pos = std::fmod(pos, width);
	if (pos < 0) pos += width;
	const int64_t c = static_cast<int64_t>(std::floor(pos));
	return c >= scaledW ? 0 : c;
}

// How far to move from column `prev` to `cur` of a strip `scaledW` wide, the short way round (-scaledW/2 to scaledW/2 or so): a strip that wrapped from its last column
// to its first moved one column on, not scaledW back.
constexpr int64_t ShortestDelta(int64_t prev, int64_t cur, int64_t scaledW)
{
	return scaledW <= 0 ? 0 : FloorMod(cur - prev, scaledW) > scaledW / 2 ? FloorMod(cur - prev, scaledW) - scaledW : FloorMod(cur - prev, scaledW);
}

// The painter keeps the columns [u, u + w) of the strip (counted without wrapping, so u grows without end) in a ring of w columns, column a at a mod w. Moving to
// u2, only the columns that came into view are scaled again: [first, first + count). A ring that holds nothing yet, or a move of a whole window or more, is all of it.
struct RingRange {
	int64_t first, count;
};

constexpr RingRange RingFill(int64_t u, int64_t u2, int64_t w, bool valid)
{
	return !valid || u2 - u >= w || u - u2 >= w ? RingRange{u2, w} : u2 >= u ? RingRange{u + w, u2 - u} : RingRange{u2, u - u2};
}

// The clock of a strip: `elapsed` plus the time since `last` (both milliseconds of a monotonic clock) when it runs, or `elapsed` as it was. A step is cut to
// kMaxStepMs: a clock that jumped (sleep, a debugger, a long stall of the game) moves the strip a little, not across the whole picture.
constexpr double kMaxStepMs = 250.0;
inline double Step(double elapsed, double now, double last, bool runs)
{
	const double dt = now - last;
	if (!runs || !std::isfinite(dt) || dt <= 0) return elapsed;
	return elapsed + (dt > kMaxStepMs ? kMaxStepMs : dt);
}

// Whether the strip's clock runs on this frame: the theme has a strip that moves, the menu is the screen on top (no other screen of the mod covers it, the
// game's own dialog is up) and the game's window is not minimised. Otherwise the strip stays where it is, and the painter reuses its last picture. (The
// interface is painted at 30 a second on any screen of the mod, app/render.cpp RenderThread: nothing here asks for more repaints.)
constexpr bool Advances(bool hasStrip, double speed, bool menuOnTop, bool minimised)
{
	return hasStrip && speed != 0.0 && menuOnTop && !minimised;
}

}
