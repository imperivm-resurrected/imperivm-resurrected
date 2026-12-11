// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/mainmenuui_view.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/scroll.h"
#include "hooks/displaymode.h"
#include "ui/brandart.h"
#include "ui/brandtint.h"
#include "ui/fullscreen.h"
#include "ui/screenscale.h"
#include "ui/scrim.h"
#include "ui/theme.h"

using namespace ui;

namespace mainmenuui {
namespace {

// Laid out in pixels of a 1920x1080 screen and scaled with its height.
constexpr int kLeft = 80, kLogoTop = 64, kIsoW = 212, kLogoGap = 32, kLogoW = 620, kTaglineGap = 16, kTaglineH = 18;
// The list stands halfway between the logo and the corner's icons: some 75 px clear of each with eight rows.
constexpr int kListTop = 322, kRowH = 70, kListFont = 58, kChevronGap = 16, kChevronW = 26;
// A group's rows open beside the list, behind a thin line, the first level with the group's row and clear of the rows they stand by.
constexpr int kLineGap = 48, kSubGap = 30, kSubRowH = 42, kSubFont = 30;
// They slide in from the left one after another, and close fading out.
constexpr int kOpenMs = 220, kStaggerMs = 35, kCloseMs = 140, kSlide = 24;
const char kChevron[] = "\xE2\x80\xBA";

// Where a theme's logo goes (ui/theme.h; the maintainer decides which stays). kReplace: its logo takes the place of the brand's logotype, its isotype
// the place of the brand's isotype, each fitted in the box of the one it replaces, so the list and the tagline do not move. kBeside: the brand's art stays
// and the theme's logo (its isotype when it has no logo) stands to the right of the logotype, which makes the menu's region wider.
enum class ThemeLogo { kReplace, kBeside };
constexpr ThemeLogo kThemeLogo = ThemeLogo::kReplace;
constexpr int kMarkGap = 56, kMarkW = 360, kNameGap = 8;
// Whether a theme's backdrop also covers the main menu, in the place of the game's own menu picture (the full screens show it either way). On (the
// maintainer wants a chosen theme to show on the main menu): the picture is dimmed toward the left, by this share at the
// column's width, so the list reads over any picture: the scrim of ui/scrim.h (its strength and its fade are the maintainer's constants there).
constexpr bool kThemeMenuBackdrop = true;

struct ScaledPicture {
	HBITMAP bmp = nullptr;
	int w = 0, h = 0;
};

Picture g_iso, g_logo;
std::atomic<int> g_artState{0};
std::mutex g_artLock;

// The pictures of the theme in use, read when theme::Serial changes: the render thread's own.
Picture g_themeIso, g_themeLogo;
ScaledPicture g_themeIsoScaled, g_themeLogoScaled;
unsigned g_themeSerial = 0;
// The brand's own pictures with the theme's accent in the place of the brand red (ui/brandtint.h), when the theme has an accent that is not the brand's.
// Without one they stay empty and g_iso/g_logo are drawn as they are.
Picture g_tintIso, g_tintLogo;
ScaledPicture g_tintIsoScaled, g_tintLogoScaled;
// The theme's backdrop with that shading, for the size and the column width it was made at.
std::vector<uint32_t> g_themeBackdrop;
int g_themeBackdropW = 0, g_themeBackdropH = 0, g_themeBackdropSolid = 0;
unsigned g_themeBackdropSerial = 0;
uint32_t g_themeBackdropShade = 0;
// What the still backdrop needs of the scrim (ui/scrim.h ScrimNeeds), per column of the menu's solid part, and what it was made for.
struct StillNeeds {
	std::vector<int> needs;
	int w = -1, h = -1, solid = -1;
	unsigned serial = 0;
	uint32_t shade = 0;
} g_stillNeeds;

// The theme's scrolling strip (theme.json "scroll", core/scroll.h), decoded when theme::Serial changes, and the painter's state: a ring of the strip's
// viewport (the window, or the part of it the theme's "rect" covers) holding the columns in view, scaled from the strip as they come in (a whole scaled
// strip would be 200 MB at 4K in a 32-bit game). Render thread only.
Picture g_strip;
double g_stripSpeed = 0;
// What the whole strip needs of the scrim (ScrimNeed over all of it, made once when it is first painted, and again only if the shade changes): the strip moves
// under the column, so any part of it may be there. -1 until made.
int g_stripNeed = -1;
uint32_t g_stripNeedShade = 0;
// theme.json "scroll"."rect": the part of the backdrop picture the strip moves in, when the theme has one.
bool g_stripHasRect = false;
scroll::Rect g_stripRect;
struct Scroller {
	std::vector<uint32_t> ring;
	// Per row of the ring: the strip's rows it mixes and the weight of the second, 0 to 256. Made with the ring.
	std::vector<int> row0, row1, rowWeight;
	int w = 0, h = 0;
	// Where the ring is painted in the frame, and the strip's height there (core/scroll.h Viewport); w and h are its visible size.
	scroll::Viewport vp;
	// The first column in the ring, counted without wrapping, and the strip's column it is (mod the scaled width).
	int64_t u = 0, col = 0;
	bool valid = false, started = false;
	// The strip's own clock: milliseconds it has run, and the monotonic millisecond of the last step. A strip that does not run (a screen over the menu, a
	// minimised window) loses no time and jumps nowhere when it runs again.
	double elapsed = 0, last = 0, startFrac = 0;
	// What each column keeps of the picture under the scrim of the menu's column (ScrimKeeps), and what it was made for. `scrimGen` counts the times it was made.
	std::vector<int> keeps;
	int scrimSolid = -1, scrimFade = -1, scrimW = -1, scrimH = -1, scrimNeed = -1, scrimVx = -1, scrimVw = -1;
	unsigned scrimSerial = 0, scrimGen = 0;
	uint32_t scrimShade = 0;
	bool scrimStill = false;
	// The last frame painted while the strip stood still (a screen over the menu, a minimised window, speed 0), with what made it: it is copied as a still
	// backdrop is, and the strip is not composed again until it moves.
	std::vector<uint32_t> still;
	int64_t stillU = 0;
	unsigned stillGen = 0;
} g_scroll;

// Only the render thread touches these.
ScaledPicture g_isoScaled, g_logoScaled;
Canvas g_canvas;
HDC g_measure = nullptr;
struct Fonts {
	float s = 0;
	HFONT list = nullptr, sub = nullptr;
	unsigned generation = 0;
} g_f;

// Averages the source pixels each target pixel covers, weighted by their alpha, and premultiplies the result for AlphaBlend.
HBITMAP ScaledBitmap(const Picture &pic, ScaledPicture &cache, int w, int h)
{
	if (cache.bmp && cache.w == w && cache.h == h) return cache.bmp;
	if (cache.bmp) DeleteObject(cache.bmp);
	cache = ScaledPicture();
	if (w <= 0 || h <= 0 || pic.px.empty()) return nullptr;
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (!bmp || !bits) {
		if (bmp) DeleteObject(bmp);
		return nullptr;
	}
	uint32_t *dst = static_cast<uint32_t *>(bits);
	for (int y = 0; y < h; y++) {
		const int y0 = y * pic.h / h, y1 = std::max(y0 + 1, (y + 1) * pic.h / h);
		for (int x = 0; x < w; x++) {
			const int x0 = x * pic.w / w, x1 = std::max(x0 + 1, (x + 1) * pic.w / w);
			uint64_t a = 0, r = 0, g = 0, b = 0, count = 0;
			for (int yy = y0; yy < y1 && yy < pic.h; yy++) {
				for (int xx = x0; xx < x1 && xx < pic.w; xx++) {
					const uint32_t px = pic.px[static_cast<size_t>(yy) * pic.w + xx];
					const uint32_t pa = px >> 24;
					a += pa;
					r += ((px >> 16) & 0xff) * pa;
					g += ((px >> 8) & 0xff) * pa;
					b += (px & 0xff) * pa;
					count++;
				}
			}
			uint32_t out = 0;
			if (count && a) {
				const uint64_t div = count * 255;
				out = static_cast<uint32_t>(a / count) << 24 | static_cast<uint32_t>(r / div) << 16 | static_cast<uint32_t>(g / div) << 8 |
					static_cast<uint32_t>(b / div);
			}
			dst[static_cast<size_t>(y) * w + x] = out;
		}
	}
	cache.bmp = bmp;
	cache.w = w;
	cache.h = h;
	return bmp;
}

// `pic` as large as fits in the box (w x h in 1080p pixels) with its proportions, at the left of it and centred on its height.
void DrawPictureIn(Painter &p, const Picture &pic, ScaledPicture &cache, int x, int y, int w, int h);

void DrawPicture(Painter &p, const Picture &pic, ScaledPicture &cache, int x, int y, int w)
{
	if (pic.w <= 0) return;
	const RECT r = p.R(x, y, w, w * pic.h / pic.w);
	const int pw = r.right - r.left, ph = r.bottom - r.top;
	HBITMAP bmp = ScaledBitmap(pic, cache, pw, ph);
	if (!bmp) return;
	HDC mem = CreateCompatibleDC(p.dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
	GdiAlphaBlend(p.dc, r.left, r.top, pw, ph, mem, 0, 0, pw, ph, blend);
	SelectObject(mem, old);
	DeleteDC(mem);
}

void DrawPictureIn(Painter &p, const Picture &pic, ScaledPicture &cache, int x, int y, int w, int h)
{
	if (pic.w <= 0 || pic.h <= 0 || w <= 0 || h <= 0) return;
	const int fitW = std::min(w, static_cast<int>(static_cast<int64_t>(h) * pic.w / pic.h));
	if (fitW <= 0) return;
	DrawPicture(p, pic, cache, x, y + (h - fitW * pic.h / pic.w) / 2, fitW);
}

// Milliseconds of the performance counter, as a double: the clock of the strip (GetTickCount moves in steps of 15.6 ms, which would make it jerk).
double NowMs()
{
	LARGE_INTEGER now, freq;
	QueryPerformanceCounter(&now);
	QueryPerformanceFrequency(&freq);
	return static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

// `a` and `b` (0x00RRGGBB) mixed, `t` (0 to 256) the weight of `b`; two channels at a time, which cannot spill: each lane stays under 255 * 256.
uint32_t Mix(uint32_t a, uint32_t b, uint32_t t)
{
	const uint32_t rb = (((a & 0x00ff00ffu) * (256 - t) + (b & 0x00ff00ffu) * t) >> 8) & 0x00ff00ffu;
	const uint32_t g = (((a & 0x0000ff00u) * (256 - t) + (b & 0x0000ff00u) * t) >> 8) & 0x0000ff00u;
	return rb | g;
}

// Reads the theme's pictures again when the theme changed. The cached scalings are dropped with them: they are kept by size alone.
void RefreshThemeArt()
{
	const unsigned serial = theme::Serial();
	if (serial == g_themeSerial) return;
	g_themeSerial = serial;
	for (ScaledPicture *c : {&g_themeIsoScaled, &g_themeLogoScaled, &g_tintIsoScaled, &g_tintLogoScaled}) {
		if (c->bmp) DeleteObject(c->bmp);
		*c = ScaledPicture();
	}
	g_themeIso = Picture();
	g_themeLogo = Picture();
	g_tintIso = g_tintLogo = Picture();
	g_strip = Picture();
	g_stripSpeed = 0;
	g_stripNeed = -1;
	g_stripHasRect = false;
	g_scroll = Scroller();
	double speed = 0;
	const std::wstring strip = theme::ScrollFile(speed);
	if (!strip.empty()) {
		if (LoadStrip(strip, g_strip)) {
			g_stripSpeed = speed;
			g_stripHasRect = theme::ScrollRect(g_stripRect);
			// The game starts its strip where the clock happens to be (006bfff0 Start: tick mod width); a strip that stands still shows its first column.
			if (speed != 0) g_scroll.startFrac = static_cast<double>(static_cast<int64_t>(NowMs()) % 100000) / 100000.0;
			LogI("ui", "main menu: scrolling backdrop %dx%d at %g px/s%s", g_strip.w, g_strip.h, speed, g_stripHasRect ? " inside the backdrop's rect" : "");
		}
		else {
			g_strip = Picture();
			LogW("ui", "theme scroll picture is unreadable or over the limits (16384 pixels on the long side, 4096 on the short one, 16 Mpixels); the backdrop is used");
		}
	}
	const std::wstring iso = theme::IsotypeFile(), logo = theme::LogoFile();
	if (!iso.empty() && !LoadPicture(iso, g_themeIso)) LogW("ui", "theme isotype is unreadable or over 4096 pixels; the brand's is used");
	if (!logo.empty() && !LoadPicture(logo, g_themeLogo)) LogW("ui", "theme logo is unreadable or over 4096 pixels; the brand's is used");
	// A brand picture a theme replaces is not tinted: only the ones that will show.
	uint32_t accent = 0;
	if (theme::Accent(accent) && !MakeBrandTint(accent).identity) {
		const bool replace = kThemeLogo == ThemeLogo::kReplace;
		if (!(replace && g_themeIso.w > 0)) {
			g_tintIso = g_iso;
			TintBrandArt(g_tintIso, accent);
		}
		if (!(replace && g_themeLogo.w > 0)) {
			g_tintLogo = g_logo;
			TintBrandArt(g_tintLogo, accent);
		}
	}
}

// What `map` (the still backdrop scaled to w x h) needs of the scrim over the menu's solid columns, one per column (unsmoothed): worked out again only when
// the size, the column width, the theme or the shade changes, from the picture already decoded and scaled (never from disk).
const std::vector<int> &StillScrimNeeds(const std::vector<uint32_t> &map, int w, int h, int solid, float s, uint32_t shade)
{
	StillNeeds &n = g_stillNeeds;
	if (n.w != w || n.h != h || n.solid != solid || n.serial != g_themeSerial || n.shade != shade) {
		n.needs = ScrimNeeds(map.data(), w, 0, 0, solid, h, ScrimScaled(kScrimCell, s), shade);
		n.w = w;
		n.h = h;
		n.solid = solid;
		n.serial = g_themeSerial;
		n.shade = shade;
	}
	return n.needs;
}

// Replaces the frame with the theme's backdrop, when the theme has one: the menu is painted over it as over the game's own picture. The scrim is over
// the menu's column (`solid` pixels, the widest it gets with its submenu) as strong as the picture there needs for the text to read (ui/scrim.h), none
// where it is dark, and fades out to its right, so no picture can put text on a light patch. It is made into the copy kept here, once: a frame costs a copy.
void PaintThemeBackdrop(uint32_t *buf, int w, int h, int solid, int fade, float s)
{
	const std::vector<uint32_t> *map = ThemeBackdropPixels(w, h);
	if (!map || map->size() != static_cast<size_t>(w) * h) return;
	const uint32_t shade = PixelOf(pal::bg);
	if (g_themeBackdropW != w || g_themeBackdropH != h || g_themeBackdropSolid != solid || g_themeBackdropSerial != g_themeSerial || g_themeBackdropShade != shade) {
		g_themeBackdrop = *map;
		std::vector<int> needs = StillScrimNeeds(*map, w, h, solid, s, shade);
		ScrimSmooth(needs, ScrimScaled(kScrimSmooth, s));
		ScrimShadeColumns(g_themeBackdrop.data(), w, h, ScrimKeeps(needs, w, solid, fade), shade);
		g_themeBackdropW = w;
		g_themeBackdropH = h;
		g_themeBackdropSolid = solid;
		g_themeBackdropSerial = g_themeSerial;
		g_themeBackdropShade = shade;
	}
	for (int y = 0; y < h; y++) memcpy(buf + static_cast<size_t>(y) * w, &g_themeBackdrop[static_cast<size_t>(y) * w], static_cast<size_t>(w) * sizeof(uint32_t));
}

// Scales the strip's columns [fill.first, fill.first + fill.count) (counted without wrapping) to the ring's height, mixing the four pixels around each point,
// and puts each at its place in the ring. The strip wraps: the column after its last is its first, so the seam is as smooth as the picture is seamless.
void FillStripColumns(Scroller &s, const scroll::RingRange &fill, int64_t scaledW)
{
	const int64_t stripW = g_strip.w, stripH = g_strip.h;
	if (static_cast<int>(s.row0.size()) != s.h) {
		s.row0.resize(s.h);
		s.row1.resize(s.h);
		s.rowWeight.resize(s.h);
		for (int y = 0; y < s.h; y++) {
			// Row y of the ring is row cutTop + y of the strip scaled to the viewport's whole height (the top of a rect above the window is cut).
			const double at = std::max(0.0, std::min(static_cast<double>(stripH - 1), (y + s.vp.cutTop + 0.5) * static_cast<double>(stripH) / s.vp.fullH - 0.5));
			const int y0 = static_cast<int>(at);
			s.row0[y] = y0;
			s.row1[y] = static_cast<int>(std::min<int64_t>(y0 + 1, stripH - 1));
			s.rowWeight[y] = static_cast<int>((at - y0) * 256.0);
		}
	}
	const size_t n = static_cast<size_t>(fill.count);
	std::vector<int64_t> x0(n), x1(n);
	std::vector<uint32_t> weight(n);
	std::vector<size_t> slot(n);
	for (size_t i = 0; i < n; i++) {
		const int64_t a = fill.first + static_cast<int64_t>(i);
		const double at = (static_cast<double>(scroll::FloorMod(a, scaledW)) + 0.5) * static_cast<double>(stripW) / static_cast<double>(scaledW) - 0.5;
		const double base = std::floor(at);
		x0[i] = scroll::FloorMod(static_cast<int64_t>(base), stripW);
		x1[i] = scroll::FloorMod(static_cast<int64_t>(base) + 1, stripW);
		weight[i] = static_cast<uint32_t>((at - base) * 256.0);
		slot[i] = static_cast<size_t>(scroll::FloorMod(a, s.w));
	}
	for (int y = 0; y < s.h; y++) {
		const uint32_t *top = &g_strip.px[static_cast<size_t>(s.row0[y]) * stripW], *bottom = &g_strip.px[static_cast<size_t>(s.row1[y]) * stripW];
		uint32_t *out = &s.ring[static_cast<size_t>(y) * s.w];
		for (size_t i = 0; i < n; i++) {
			const uint32_t t = Mix(top[x0[i]], top[x1[i]], weight[i]), b = Mix(bottom[x0[i]], bottom[x1[i]], weight[i]);
			out[slot[i]] = 0xff000000u | Mix(t, b, static_cast<uint32_t>(s.rowWeight[y]));
		}
	}
}

// The part of the frame the strip is painted in: all of it, or with a theme "rect" the rect of the backdrop picture as the still backdrop is placed in this
// frame (`still` set: that backdrop is painted under the strip). False when the rect is wholly outside the frame (a wide window crops the picture's top and
// bottom): the caller paints the still backdrop alone.
bool ScrollViewport(int w, int h, scroll::Viewport &vp, const std::vector<uint32_t> *&still)
{
	vp = scroll::Viewport{0, 0, w, h, h, 0, 0};
	still = nullptr;
	if (!g_stripHasRect) return true;
	int picW = 0, picH = 0;
	// A theme with a rect and no backdrop picture has no frame to keep: the strip takes the whole window.
	const std::vector<uint32_t> *map = ThemeBackdropPixels(w, h);
	if (!map || map->size() != static_cast<size_t>(w) * h || !ThemeBackdropSize(picW, picH)) return true;
	still = map;
	return scroll::ViewportFor(g_stripRect, picW, picH, w, h, vp);
}

// Paints the strip as it is now in its viewport (the whole frame, or the theme's rect over the still backdrop), with the scrim of the menu's column on it (the
// same as on a still backdrop), and moves it on when `runs`. False when the theme has none (or it did not read, or its rect is outside the frame): the caller
// paints the still backdrop. The strip's scrim is as strong as the worst part of the whole strip needs (made once, never per frame): any part may be under
// the column. Where the still backdrop shows too (a theme's rect), the column needs the most of the two, smoothed together so the strip's frame is no step.
bool PaintScrollBackdrop(uint32_t *buf, int w, int h, int solid, int fade, float s0, bool runs)
{
	if (g_strip.w <= 0 || g_strip.h <= 0 || w <= 0 || h <= 0) return false;
	Scroller &s = g_scroll;
	scroll::Viewport vp;
	const std::vector<uint32_t> *under = nullptr;
	if (!ScrollViewport(w, h, vp, under)) return false;
	const int64_t scaledW = scroll::ScaledWidth(g_strip.w, g_strip.h, vp.fullH);
	if (s.vp != vp || s.ring.empty()) {
		s.ring.assign(static_cast<size_t>(vp.w) * vp.h, 0xff000000u);
		s.row0.clear();
		std::vector<uint32_t>().swap(s.still);
		s.vp = vp;
		s.w = vp.w;
		s.h = vp.h;
		s.valid = false;
	}
	const double now = NowMs();
	if (!s.started) {
		s.started = true;
		s.last = now;
	}
	s.elapsed = scroll::Step(s.elapsed, now, s.last, runs);
	s.last = now;
	// The strip's column at the rect's own left edge, and the ring's first column that of the part of the rect inside the frame.
	const int64_t col = scroll::FloorMod(scroll::Column(s.elapsed, g_stripSpeed, vp.fullH, s.startFrac, scaledW) + vp.cutLeft, scaledW);
	const int64_t u = s.valid ? s.u + scroll::ShortestDelta(s.col, col, scaledW) : col;
	const scroll::RingRange fill = scroll::RingFill(s.u, u, s.w, s.valid);
	if (fill.count > 0) FillStripColumns(s, fill, scaledW);
	s.u = u;
	s.col = col;
	s.valid = true;
	const uint32_t shade = PixelOf(pal::bg);
	if (g_stripNeed < 0 || g_stripNeedShade != shade) {
		g_stripNeed = ScrimNeed(g_strip.px.data(), g_strip.w, 0, 0, g_strip.w, g_strip.h, std::max(1, (g_strip.h * kScrimCell + 540) / 1080), shade);
		g_stripNeedShade = shade;
		LogI("ui", "main menu: the scrolling backdrop needs a scrim of %d/256", g_stripNeed);
	}
	if (s.scrimSolid != solid || s.scrimFade != fade || s.scrimW != w || s.scrimH != h || s.scrimNeed != g_stripNeed || s.scrimVx != vp.x || s.scrimVw != vp.w ||
		s.scrimSerial != g_themeSerial || s.scrimShade != shade || s.scrimStill != (under != nullptr)) {
		std::vector<int> needs(static_cast<size_t>(std::max(0, solid)), 0);
		if (under) needs = StillScrimNeeds(*under, w, h, solid, s0, shade);
		for (int x = std::max(0, vp.x); x < std::min(solid, vp.x + vp.w); x++) needs[x] = std::max(needs[x], g_stripNeed);
		ScrimSmooth(needs, ScrimScaled(kScrimSmooth, s0));
		s.keeps = ScrimKeeps(needs, w, solid, fade);
		s.scrimSolid = solid;
		s.scrimFade = fade;
		s.scrimW = w;
		s.scrimH = h;
		s.scrimNeed = g_stripNeed;
		s.scrimVx = vp.x;
		s.scrimVw = vp.w;
		s.scrimSerial = g_themeSerial;
		s.scrimShade = shade;
		s.scrimStill = under != nullptr;
		s.scrimGen++;
	}
	if (!runs && s.still.size() == static_cast<size_t>(w) * h && s.stillU == u && s.stillGen == s.scrimGen) {
		memcpy(buf, s.still.data(), s.still.size() * sizeof(uint32_t));
		return true;
	}
	if (under) memcpy(buf, under->data(), static_cast<size_t>(w) * h * sizeof(uint32_t));
	// Column x of the viewport is column u + x: the ring from its slot for u to its end, then from its start.
	const size_t cut = static_cast<size_t>(scroll::FloorMod(u, s.w));
	for (int y = 0; y < s.h; y++) {
		const uint32_t *row = &s.ring[static_cast<size_t>(y) * s.w];
		uint32_t *to = buf + static_cast<size_t>(vp.y + y) * w + vp.x;
		memcpy(to, row + cut, (s.w - cut) * sizeof(uint32_t));
		memcpy(to + (s.w - cut), row, cut * sizeof(uint32_t));
	}
	ScrimShadeColumns(buf, w, h, s.keeps, shade);
	if (runs) {
		std::vector<uint32_t>().swap(s.still);
	}
	else {
		s.still.assign(buf, buf + static_cast<size_t>(w) * h);
		s.stillU = u;
		s.stillGen = s.scrimGen;
	}
	return true;
}

HFONT MakeFont(float s, int size, const wchar_t *face)
{
	// Grey antialiasing: ClearType's coloured fringes show over the painted background.
	return CreateFontW(-static_cast<int>(size * s + 0.5f), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
}

void EnsureMenuFonts(float s)
{
	EnsureFonts(s);
	const unsigned generation = g_fontGeneration.load();
	if (g_f.list && g_f.s == s && g_f.generation == generation) return;
	// DeleteObject refuses a font still selected into a DC: the measuring DC always holds the list's, the canvas the last one it drew with.
	for (HDC dc : {g_canvas.dc, g_measure}) {
		if (dc) SelectObject(dc, GetStockObject(SYSTEM_FONT));
	}
	for (HFONT f : {g_f.list, g_f.sub}) {
		if (f) DeleteObject(f);
	}
	// League Gothic has one weight: asking it bold would make Windows smear a fake one.
	const wchar_t *display = LoadBrandFonts() ? pal::kFontDisplay : pal::kFontDisplayFallback;
	g_f.list = MakeFont(s, kListFont, display);
	g_f.sub = MakeFont(s, kSubFont, display);
	g_f.s = s;
	g_f.generation = generation;
}

struct Layout {
	// Each row's label and how far it reaches with its chevron; the widest row of the groups; the region the menu paints.
	std::vector<int> labelW, rowW;
	int subW = 0, regionW = 0;
};

float Clamp01(float t)
{
	return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
}

float EaseOut(float t)
{
	const float u = 1.0f - t;
	return 1.0f - u * u * u;
}

// Paints with `paint` at `alpha` (0 to 1) inside the 1080p rectangle (x, y, w, h): what was there shows through.
template <typename F> void Faded(const Painter &p, int x, int y, int w, int h, float alpha, F paint)
{
	if (alpha <= 0.0f) return;
	if (alpha >= 1.0f) {
		paint();
		return;
	}
	RECT r = p.R(x, y, w, h);
	r.left = std::max<LONG>(r.left, 0);
	r.top = std::max<LONG>(r.top, 0);
	r.right = std::min<LONG>(r.right, g_canvas.w);
	r.bottom = std::min<LONG>(r.bottom, g_canvas.h);
	if (r.right <= r.left || r.bottom <= r.top) return;
	const int cw = r.right - r.left;
	std::vector<uint32_t> before(static_cast<size_t>(cw) * (r.bottom - r.top));
	for (int yy = r.top; yy < r.bottom; yy++)
		memcpy(&before[static_cast<size_t>(yy - r.top) * cw], g_canvas.bits + static_cast<size_t>(yy) * g_canvas.w + r.left, cw * sizeof(uint32_t));
	paint();
	GdiFlush();
	const uint32_t a = static_cast<uint32_t>(alpha * 256.0f), b = 256 - a;
	for (int yy = r.top; yy < r.bottom; yy++) {
		uint32_t *row = g_canvas.bits + static_cast<size_t>(yy) * g_canvas.w + r.left;
		const uint32_t *old = &before[static_cast<size_t>(yy - r.top) * cw];
		for (int xx = 0; xx < cw; xx++) {
			const uint32_t now = row[xx], was = old[xx];
			const uint32_t rb = ((now & 0xff00ff) * a + (was & 0xff00ff) * b) >> 8;
			const uint32_t g = ((now & 0x00ff00) * a + (was & 0x00ff00) * b) >> 8;
			row[xx] = (rb & 0xff00ff) | (g & 0x00ff00);
		}
	}
}

Layout Measure(const View &v, float s)
{
	Layout l;
	if (!g_measure) g_measure = CreateCompatibleDC(nullptr);
	Painter m{g_measure, s, 0, 0, nullptr};
	m.raw = true;
	SelectObject(g_measure, g_f.list);
	int widest = 0;
	for (const Item &item : v.main) {
		l.labelW.push_back(m.CapsWidth(item.label));
		l.rowW.push_back(l.labelW.back() + kChevronGap + kChevronW);
		widest = std::max(widest, l.rowW.back());
	}
	SelectObject(g_measure, g_f.sub);
	for (const std::vector<Item> *rows : {&v.subSingle, &v.subMulti}) {
		for (const Item &item : *rows) l.subW = std::max(l.subW, m.CapsWidth(item.label) + kChevronGap + kChevronW);
	}
	const int beside = kThemeLogo == ThemeLogo::kBeside && (g_themeLogo.w > 0 || g_themeIso.w > 0) ? kMarkGap + kMarkW : 0;
	l.regionW = std::max(kLeft + widest + kLineGap + kSubGap + l.subW + kSlide + 24, kLeft + kIsoW + kLogoGap + kLogoW + beside + 24);
	return l;
}

// Where a group's rows stand: the first level with the group's row, and their line clear of every row of the list beside them.
struct Flyout {
	int top = 0, line = 0;
};

Flyout Place(const View &v, const Layout &l, int row, int count)
{
	Flyout f;
	f.top = kListTop + row * kRowH + (kRowH - kSubRowH) / 2;
	const int bottom = f.top + count * kSubRowH;
	int reach = 0;
	for (int i = 0; i < static_cast<int>(v.main.size()); i++) {
		const int y = kListTop + i * kRowH;
		if (y < bottom && y + kRowH > f.top) reach = std::max(reach, l.rowW[i]);
	}
	f.line = kLeft + reach + kLineGap;
	return f;
}

int HotIndex(const Painter &p, const View &v, int keyboardIndex, int x, int top, int w, int rowH, int count)
{
	if (!v.interactive) return -1;
	if (v.keyboard) return keyboardIndex;
	for (int i = 0; i < count; i++) {
		if (p.Hover(x, top + i * rowH, w, rowH, v.mouseX, v.mouseY)) return i;
	}
	return -1;
}

void PaintLogo(Painter &p, const View &v)
{
	// The boxes are the brand's pictures' own, so the list and the tagline stand where they always did; what a theme gives is fitted into them.
	const int isoH = g_iso.w > 0 ? kIsoW * g_iso.h / g_iso.w : 0;
	const int logoH = g_logo.w > 0 ? kLogoW * g_logo.h / g_logo.w : 0;
	const int logoX = kLeft + kIsoW + kLogoGap, logoY = kLogoTop + std::max(0, (isoH - logoH - kTaglineGap - kTaglineH) / 2);
	const bool replace = kThemeLogo == ThemeLogo::kReplace;
	if (replace && g_themeIso.w > 0) DrawPictureIn(p, g_themeIso, g_themeIsoScaled, kLeft, kLogoTop, kIsoW, isoH);
	else DrawPicture(p, g_tintIso.w > 0 ? g_tintIso : g_iso, g_tintIso.w > 0 ? g_tintIsoScaled : g_isoScaled, kLeft, kLogoTop, kIsoW);
	if (replace && g_themeLogo.w > 0) DrawPictureIn(p, g_themeLogo, g_themeLogoScaled, logoX, logoY, kLogoW, logoH);
	else DrawPicture(p, g_tintLogo.w > 0 ? g_tintLogo : g_logo, g_tintLogo.w > 0 ? g_tintLogoScaled : g_logoScaled, logoX, logoY, kLogoW);
	bool markShown = replace && g_themeLogo.w > 0;
	if (!replace) {
		// The theme's mark beside the brand's logotype: its logo, or its isotype when it has no logo.
		const bool logo = g_themeLogo.w > 0;
		if (logo || g_themeIso.w > 0) {
			DrawPictureIn(p, logo ? g_themeLogo : g_themeIso, logo ? g_themeLogoScaled : g_themeIsoScaled, logoX + kLogoW + kMarkGap, kLogoTop, kMarkW, isoH);
			markShown = true;
		}
	}
	p.Font(4);
	const int taglineY = logoY + logoH + kTaglineGap;
	p.TextCaps(logoX, taglineY, kLogoW, kTaglineH, v.tagline, pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 4);
	// A theme with no logo of its own still says whose it is.
	const std::string name = theme::Name();
	if (!markShown && !name.empty()) p.TextCaps(logoX, taglineY + kTaglineH + kNameGap, kLogoW, kTaglineH, name, pal::redText, DT_LEFT | DT_VCENTER | DT_SINGLELINE, 4);
}

void PaintList(Painter &p, const View &v, const Layout &l)
{
	const int count = static_cast<int>(v.main.size());
	int hot = -1;
	if (v.interactive && v.keyboard) hot = v.subOpen && v.focusSub >= 0 ? -1 : v.focusMain;
	else if (v.interactive) {
		for (int i = 0; i < count; i++) {
			if (p.Hover(kLeft, kListTop + i * kRowH, l.rowW[i] + 16, kRowH, v.mouseX, v.mouseY)) hot = i;
		}
	}
	for (int i = 0; i < count; i++) {
		const Item &item = v.main[i];
		const int y = kListTop + i * kRowH;
		const bool open = IsGroup(item.id) && item.id == v.openGroup && v.subOpen, lit = item.enabled && (open || i == hot);
		SelectObject(p.dc, g_f.list);
		p.TextCaps(kLeft, y, l.rowW[i], kRowH, item.label, !item.enabled ? pal::disabled : lit ? pal::text : pal::textDim);
		const int after = kLeft + l.labelW[i] + kChevronGap;
		if (open) p.Text(after, y, kChevronW + 8, kRowH, kChevron, pal::redText);
		if (item.badge > 0) {
			const int dot = 9;
			p.Ellipse(after, y + (kRowH - dot) / 2, dot, dot, pal::red);
			p.Font(4);
			p.Text(after + dot + 7, y, 48, kRowH, std::to_string(item.badge), pal::redText);
		}
		if (item.enabled && v.interactive) p.AddHit(kLeft, y, l.rowW[i] + 16, kRowH, kActMain, i);
	}
}

// The open group's rows beside the list, behind a thin line that grows down with them: the one under the pointer (or the keys) white with
// the red chevron. `since`: milliseconds since the group opened or closed.
void PaintSubmenu(Painter &p, const View &v, const Layout &l, unsigned since)
{
	int row = -1;
	for (size_t i = 0; i < v.main.size(); i++) {
		if (v.main[i].id == v.openGroup) row = static_cast<int>(i);
	}
	const int count = static_cast<int>(v.sub.size());
	if (row < 0 || !count) return;
	const Flyout f = Place(v, l, row, count);
	const int x0 = f.line + kSubGap, h = count * kSubRowH;
	const float closing = 1.0f - Clamp01(static_cast<float>(since) / kCloseMs);
	auto shown = [&](int i) { return v.subOpen ? EaseOut(Clamp01((static_cast<float>(since) - i * kStaggerMs) / kOpenMs)) : closing; };
	auto slide = [&](float t) { return v.subOpen ? static_cast<int>((1.0f - t) * kSlide + 0.5f) : 0; };
	const float grow = v.subOpen ? EaseOut(Clamp01(static_cast<float>(since) / (kOpenMs + (count - 1) * kStaggerMs))) : 1.0f;
	const int lineH = static_cast<int>((h - 12) * grow + 0.5f);
	Faded(p, f.line, f.top + 6, 1, h - 12, v.subOpen ? 1.0f : closing, [&] { p.Fill(f.line, f.top + 6, 1, lineH, pal::lineStrong); });
	// The pointer finds a row from the line on, across the gap too.
	const int hitW = x0 - f.line + l.subW;
	const int hot = HotIndex(p, v, v.focusSub, f.line, f.top, hitW, kSubRowH, count);
	for (int i = 0; i < count; i++) {
		const Item &item = v.sub[i];
		const int y = f.top + i * kSubRowH;
		const bool lit = item.enabled && v.subOpen && i == hot;
		const float t = shown(i);
		const int x = x0 - slide(t);
		Faded(p, x0 - kSlide, y, l.subW + kSlide, kSubRowH, t, [&] {
			SelectObject(p.dc, g_f.sub);
			p.TextCaps(x, y, l.subW - kChevronGap - kChevronW, kSubRowH, item.label, !item.enabled ? pal::disabled : lit ? pal::text : pal::textDim);
			if (lit) p.Text(x + p.CapsWidth(item.label) + kChevronGap, y, kChevronW + 8, kSubRowH, kChevron, pal::redText);
		});
		if (item.enabled && v.interactive && v.subOpen) p.AddHit(f.line, y, hitW, kSubRowH, kActSub, i);
	}
}

}

bool LoadBrandArt()
{
	const int state = g_artState.load();
	if (state) return state > 0;
	std::lock_guard<std::mutex> lock(g_artLock);
	if (g_artState.load()) return g_artState.load() > 0;
	const bool ok = LoadPicture(BrandFile(L"isotype.png"), g_iso) && LoadPicture(BrandFile(L"logotype-light.png"), g_logo);
	if (ok) LogI("ui", "main menu: brand art %dx%d and %dx%d", g_iso.w, g_iso.h, g_logo.w, g_logo.h);
	g_artState.store(ok ? 1 : -1);
	return ok;
}

bool ScrollMoves(bool menuOnTop)
{
	return scroll::Advances(g_strip.w > 0, g_stripSpeed, menuOnTop, IsIconic(DisplayGameWindow()) != FALSE);
}

void Paint(uint32_t *buf, int w, int h, const View &v, std::vector<Hit> &hits)
{
	// Without rows too: a dialog the game has just made has none until its next tick reads them (MainMenuUiShown), and returning here showed the game's own
	// picture for those frames over a theme's backdrop. The backdrop and the logo are painted; the rows join them when they are read.
	if (g_artState.load() <= 0 || w <= 0 || h <= 0) return;
	RefreshThemeArt();
	const float s = std::max(0.5f, std::min(h / 1080.0f, w / 1440.0f));
	EnsureMenuFonts(s);
	const unsigned since = v.subChangedAt ? MenuClockMs() - v.subChangedAt : 0x40000000u;
	const float subShown = v.subOpen ? 1.0f : 1.0f - Clamp01(static_cast<float>(since) / kCloseMs);
	const Layout l = Measure(v, s);
	const int regionW = std::min(w, static_cast<int>(l.regionW * s + 0.5f));
	if (kThemeMenuBackdrop) {
		const int fade = static_cast<int>(kScrimFadeMenu * s + 0.5f);
		if (!PaintScrollBackdrop(buf, w, h, regionW, fade, s, ScrollMoves(v.interactive))) PaintThemeBackdrop(buf, w, h, regionW, fade, s);
	}
	if (regionW <= 0 || !g_canvas.Ensure(regionW, h)) return;
	for (int y = 0; y < h; y++) memcpy(g_canvas.bits + static_cast<size_t>(y) * regionW, buf + static_cast<size_t>(y) * w, regionW * sizeof(uint32_t));
	Painter p{g_canvas.dc, s, 0, 0, &hits};
	std::copy(std::begin(g_fonts), std::end(g_fonts), std::begin(p.fonts));
	p.raw = true;
	p.noHover = !v.interactive;
	PaintLogo(p, v);
	PaintList(p, v, l);
	if (!v.sub.empty() && subShown > 0.0f) PaintSubmenu(p, v, l, since);
	GdiFlush();
	for (int y = 0; y < h; y++) {
		const uint32_t *from = g_canvas.bits + static_cast<size_t>(y) * regionW;
		uint32_t *to = buf + static_cast<size_t>(y) * w;
		for (int x = 0; x < regionW; x++) to[x] = 0xff000000u | from[x];
	}
}

}
