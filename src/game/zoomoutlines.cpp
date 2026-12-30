// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "game/zoomoutlines.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/zoomview.h"
#include "hooks/codepatch.h"

namespace {

// CDesktop::PaintWindowRect (00633b30) calls a window's slot 0x24 with the drawing context and the rectangle it paints.
typedef void(__fastcall *OutlineDraw_t)(void *self, void *edx, int *context, void *area);
typedef int(__fastcall *IconHitTest_t)(void *self, void *edx, int *point);
typedef int(__fastcall *ContainsPoint_t)(void *self, void *edx, short *point);
typedef void(__fastcall *SetRect_t)(void *self, void *edx, short *rect, int notify, int unused);
typedef int(__cdecl *MemLock_t)(unsigned handle);
typedef void(__cdecl *MemUnlock_t)(unsigned handle);
typedef void *(__cdecl *LockedPtr_t)(unsigned handle);
typedef unsigned short *(__fastcall *PixelPtr_t)(void *bitmap, void *edx, int x, int y);
typedef void *(__fastcall *ContextBitmap_t)(int *context, void *edx);

OutlineDraw_t g_origOutline = nullptr;
bool g_failed = false;

// CBitmap: +4 its memory handle, +8 width, +0xc height, +0x10 bits per pixel; slot 0x10 the address of a pixel.
const size_t kBitmapHandle = 4, kBitmapWidth = 8, kBitmapHeight = 0xc, kBitmapBits = 0x10;
// CVXZoomMapOutlineIcon (OnDraw 00610ed0): +0x58/+0x5c its centre on the screen's picture, +0x70/+0x74 its two masks (the outline's
// colour and its dark edge, 0 to 0x1000 a pixel, both centred there), +0x88 its settlement, whose +0x90 is its owner, whose +8 is the
// player's number; the player's colour is at g_pGame + (number + 7) * 800.
const size_t kIconX = 0x58, kIconY = 0x5c, kIconMaskA = 0x70, kIconMaskB = 0x74, kIconSettlement = 0x88, kSettlementOwner = 0x90, kOwnerNumber = 8;
const int kMaxMask = 256;

struct Rgb {
	float r, g, b;
};

unsigned short To555(const Rgb &c)
{
	auto ch = [](float v) { return static_cast<unsigned>(std::clamp(v, 0.0f, 255.0f)) >> 3; };
	return static_cast<unsigned short>((ch(c.r) << 10) | (ch(c.g) << 5) | ch(c.b));
}

Rgb From555(unsigned v)
{
	auto ch = [](unsigned x) { return static_cast<float>((x << 3) | (x >> 2)); };
	return {ch((v >> 10) & 31), ch((v >> 5) & 31), ch(v & 31)};
}

unsigned short *Row(void *bitmap, int y) { return reinterpret_cast<PixelPtr_t>((*reinterpret_cast<void ***>(bitmap))[0x10 / 4])(bitmap, nullptr, 0, y); }

struct Mask {
	int w = 0, h = 0;
	std::vector<float> v;
};

bool ReadMaskLocked(void *bitmap, Mask &m)
{
	for (int y = 0; y < m.h; y++) {
		const unsigned short *row = Row(bitmap, y);
		if (!row) return false;
		for (int x = 0; x < m.w; x++) m.v[static_cast<size_t>(y) * m.w + x] = std::min(1.0f, row[x] / 4096.0f);
	}
	return true;
}

// A mask's values, locked for the read only when the game has not.
bool ReadMask(void *bitmap, Mask &m)
{
	if (!bitmap || At<short>(bitmap, kBitmapBits) != 16) return false;
	m.w = At<int>(bitmap, kBitmapWidth);
	m.h = At<int>(bitmap, kBitmapHeight);
	if (m.w <= 0 || m.h <= 0 || m.w > kMaxMask || m.h > kMaxMask) return false;
	m.v.assign(static_cast<size_t>(m.w) * m.h, 0.0f);
	const unsigned handle = At<unsigned>(bitmap, kBitmapHandle);
	const bool lock = !reinterpret_cast<LockedPtr_t>(addr::kMemLockedPtr)(handle);
	if (lock) reinterpret_cast<MemLock_t>(addr::kMemLock)(handle);
	const bool ok = ReadMaskLocked(bitmap, m);
	if (lock) reinterpret_cast<MemUnlock_t>(addr::kMemUnlock)(handle);
	return ok;
}

std::vector<float> Blur(const std::vector<float> &v, int w, int h, int r)
{
	std::vector<float> out(v.size());
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			float s = 0;
			for (int dy = -r; dy <= r; dy++) {
				const int yy = y + dy;
				if (yy < 0 || yy >= h) continue;
				for (int dx = -r; dx <= r; dx++) {
					const int xx = x + dx;
					if (xx >= 0 && xx < w) s += v[static_cast<size_t>(yy) * w + xx];
				}
			}
			out[static_cast<size_t>(y) * w + x] = s / static_cast<float>((2 * r + 1) * (2 * r + 1));
		}
	}
	return out;
}

float Smooth(float a, float b, float v)
{
	const float t = std::clamp((v - a) / (b - a), 0.0f, 1.0f);
	return t * t * (3 - 2 * t);
}

// The outline: the colour mask's ring smoothed into a thin even line of the owner's colour and the dark mask as a soft shadow, on the
// screen's picture inside the big map.
enum Drawn { kDrawn, kGame, kError };

// The outline of a building at one size: how much of the line (owner's colour) and of the shadow each pixel takes, and the building's
// own pixels, of which only the outermost take the line.
struct Contour {
	int sw = 0, sh = 0, w = 0, h = 0;
	std::vector<float> line, shade;
	std::vector<unsigned char> inside;
};
std::map<void *, Contour> g_contours;

// The icon's window rect (+0x10: left, top, right, bottom, shorts), which the game sizes from the dark mask.
const size_t kWindowRect = 0x10;

// The contour an icon was last drawn with, with its corner on the picture: the click follows it too. The game's masks are made for its
// picture's size (outlines/zoomN of the world's width), so on the sharp big map they are half the building and the click with them.
struct Fitted {
	void *cls = nullptr;
	int x0 = 0, y0 = 0;
};
std::map<void *, Fitted> g_fitted;

// The icon's rect grown to its contour (never shrunk), through its SetRect (slot +8) as the game's UpdateRect does.
void FitRect(void *self, void *cls, int x0, int y0, const Contour &c)
{
	const int edge = 2;
	short want[4] = {static_cast<short>(x0 + edge), static_cast<short>(y0 + edge), static_cast<short>(x0 + c.w - 1 - edge), static_cast<short>(y0 + c.h - 1 - edge)};
	const short *now = reinterpret_cast<const short *>(static_cast<char *>(self) + kWindowRect);
	short rect[4] = {std::min(now[0], want[0]), std::min(now[1], want[1]), std::max(now[2], want[2]), std::max(now[3], want[3])};
	g_fitted[self] = {cls, x0, y0};
	if (rect[0] == now[0] && rect[1] == now[1] && rect[2] == now[2] && rect[3] == now[3]) return;
	reinterpret_cast<SetRect_t>((*reinterpret_cast<void ***>(self))[8 / 4])(self, nullptr, rect, 1, 0);
}

// The building's picture, softened by a pixel and cut at half, and the distance of each pixel to its edge: the line sits on the edge
// itself (its last pixel inside and the first outside), the shadow fades outside after it.
void BuildContour(Contour &c, const std::vector<float> &shape)
{
	const int pad = 6, W = c.sw + 2 * pad, H = c.sh + 2 * pad;
	c.w = W;
	c.h = H;
	std::vector<float> a(static_cast<size_t>(W) * H, 0.0f);
	for (int y = 0; y < c.sh; y++)
		for (int x = 0; x < c.sw; x++) a[static_cast<size_t>(y + pad) * W + x + pad] = shape[static_cast<size_t>(y) * c.sw + x];
	const std::vector<float> smooth = Blur(a, W, H, 1);
	c.inside.assign(a.size(), 0);
	for (size_t i = 0; i < a.size(); i++) c.inside[i] = smooth[i] >= 0.5f;
	std::vector<unsigned char> outside(a.size(), 0);
	std::vector<int> stack;
	for (int x = 0; x < W; x++) stack.insert(stack.end(), {x, (H - 1) * W + x});
	for (int y = 0; y < H; y++) stack.insert(stack.end(), {y * W, y * W + W - 1});
	while (!stack.empty()) {
		const int i = stack.back();
		stack.pop_back();
		if (outside[i] || c.inside[i]) continue;
		outside[i] = 1;
		const int x = i % W, y = i / W;
		if (x > 0) stack.push_back(i - 1);
		if (x < W - 1) stack.push_back(i + 1);
		if (y > 0) stack.push_back(i - W);
		if (y < H - 1) stack.push_back(i + W);
	}
	for (size_t i = 0; i < a.size(); i++) c.inside[i] = !outside[i];
	c.line.assign(a.size(), 0.0f);
	c.shade.assign(a.size(), 0.0f);
	const int reach = 5;
	for (int y = 0; y < H; y++) {
		for (int x = 0; x < W; x++) {
			const size_t i = static_cast<size_t>(y) * W + x;
			const bool in = c.inside[i] != 0;
			float best = 99.0f;
			for (int dy = -reach; dy <= reach; dy++) {
				const int yy = y + dy;
				if (yy < 0 || yy >= H) continue;
				for (int dx = -reach; dx <= reach; dx++) {
					const int xx = x + dx;
					if (xx < 0 || xx >= W || (c.inside[static_cast<size_t>(yy) * W + xx] != 0) == in) continue;
					best = std::min(best, std::sqrt(static_cast<float>(dx * dx + dy * dy)));
				}
			}
			if (in) {
				c.line[i] = best <= 1.0f ? 0.8f : 0.0f;
				continue;
			}
			c.line[i] = std::clamp(2.6f - best, 0.0f, 1.0f);
			c.shade[i] = best < 99.0f ? std::clamp((4.6f - best) / 2.2f, 0.0f, 1.0f) : 0.0f;
		}
	}
}

// The outline against the settlement's building: the shape of its picture on the big map (the same the game blended there), a thin
// line of the owner's colour just outside it and a soft shadow beyond. False when the shape is not known.
bool DrawAgainstBuilding(void *self, void *dst, char *settlement, const Rgb &own, const Rgb &edgeColor, float edgeStrength)
{
	const unsigned short handle = At<unsigned short>(settlement, 0x8c);
	const char *building = reinterpret_cast<const char *const *>(addr::kHandleTable)[handle];
	if (!building) return false;
	void *cls = At<void *>(building, 0x3c);
	std::vector<float> shape;
	int sw = 0, sh = 0;
	if (!ZoomViewSilhouette(cls, shape, sw, sh)) return false;
	Contour &c = g_contours[cls];
	if (c.sw != sw || c.sh != sh || c.line.empty()) {
		c.sw = sw;
		c.sh = sh;
		BuildContour(c, shape);
	}
	const int W = c.w, H = c.h;
	const int dw = At<int>(dst, kBitmapWidth), dh = At<int>(dst, kBitmapHeight);
	int clip[4] = {0, 0, dw, dh};
	if (ZoomViewBitmap(clip)) clip[0] = std::max(clip[0], 0), clip[1] = std::max(clip[1], 0), clip[2] = std::min(clip[2], dw), clip[3] = std::min(clip[3], dh);
	const int x0 = At<int>(self, kIconX) - W / 2, y0 = At<int>(self, kIconY) - H / 2;
	FitRect(self, cls, x0, y0, c);
	for (int y = 0; y < H; y++) {
		const int sy = y0 + y;
		if (sy < clip[1] || sy >= clip[3]) continue;
		unsigned short *row = Row(dst, sy);
		if (!row) return false;
		for (int x = 0; x < W; x++) {
			const int sx = x0 + x;
			const size_t i = static_cast<size_t>(y) * W + x;
			if (sx < clip[0] || sx >= clip[2]) continue;
			const float l = c.line[i], s = c.shade[i] * edgeStrength;
			if (s <= 0 && l <= 0) continue;
			Rgb p = From555(row[sx]);
			p = {p.r + (edgeColor.r - p.r) * s, p.g + (edgeColor.g - p.g) * s, p.b + (edgeColor.b - p.b) * s};
			p = {p.r + (own.r - p.r) * l, p.g + (own.g - p.g) * l, p.b + (own.b - p.b) * l};
			row[sx] = To555(p);
		}
	}
	return true;
}

Drawn DrawOutline(void *self, void *dst)
{
	const int dw = At<int>(dst, kBitmapWidth), dh = At<int>(dst, kBitmapHeight);
	if (At<short>(dst, kBitmapBits) != 16 || dw <= 0 || dh <= 0) return kError;
	Mask a, b;
	const bool hasA = ReadMask(At<void *>(self, kIconMaskA), a), hasB = ReadMask(At<void *>(self, kIconMaskB), b);
	if (!hasA && !hasB) return kGame;
	// A settlement has both masks and an owner; the inn, the oracle's cave and the teleports only a dark one, and maybe no owner.
	char *settlement = At<char *>(self, kIconSettlement);
	char *owner = settlement ? At<char *>(settlement, kSettlementOwner) : nullptr;
	char *game = *reinterpret_cast<char **>(addr::kGame);
	const int number = owner ? At<int>(owner, kOwnerNumber) : -1;
	const bool owned = game && number >= 0 && number < 16;
	const bool single = !hasA || !hasB;
	if (!owned && !single) return kGame;
	Rgb own = {0, 0, 0};
	if (owned) {
		const unsigned color = *reinterpret_cast<unsigned *>(game + (number + 7) * 800);
		// What the game's OnDraw keeps of the owner (+0x78 the number, +0x7c the colour as 0xBBGGRR) before it draws.
		At<int>(self, 0x78) = number;
		At<unsigned>(self, 0x7c) = (((color & 0x1f) << 0xd | (color & 0x3e0)) << 6) | ((color >> 7) & 0xf8);
		own = From555(color & 0x7fff);
	}
	// The game's OnDraw blends the colour mask towards the owner's colour and the dark one towards black, white under the mouse (+0x80)
	// and grey (0xa0) pressed (+0x84).
	const bool hover = At<int>(self, 0x80) != 0, pressed = At<int>(self, 0x84) != 0;
	const Rgb edgeColor = hover ? Rgb{255, 255, 255} : pressed ? Rgb{160, 160, 160} : Rgb{0, 0, 0};
	// Caves, ruins, inns and teleports have no colour mask: their line is their owner's colour when they have one, else light stone.
	const Rgb lineColor = single && !owned ? Rgb{208, 200, 184} : own;
	if (settlement && DrawAgainstBuilding(self, dst, settlement, lineColor, edgeColor, hover || pressed ? 0.9f : 0.45f)) return kDrawn;
	// The dark edge's mask is the larger of the two (it rings the colour's from outside).
	Mask &ring = single ? (hasA ? a : b) : (a.w * a.h <= b.w * b.h ? a : b);
	Mask *edge = single ? nullptr : (&ring == &a ? &b : &a);
	const int pad = 4, W = std::max(ring.w, edge ? edge->w : 0) + 2 * pad, H = std::max(ring.h, edge ? edge->h : 0) + 2 * pad;
	const int cx = At<int>(self, kIconX), cy = At<int>(self, kIconY), x0 = cx - W / 2, y0 = cy - H / 2;
	std::vector<float> line(static_cast<size_t>(W) * H, 0.0f), dark(line.size(), 0.0f);
	auto place = [&](const Mask &m, std::vector<float> &to) {
		const int ox = (W - m.w) / 2, oy = (H - m.h) / 2;
		for (int y = 0; y < m.h; y++)
			for (int x = 0; x < m.w; x++) to[static_cast<size_t>(oy + y) * W + ox + x] = m.v[static_cast<size_t>(y) * m.w + x];
	};
	place(ring, line);
	if (edge) place(*edge, dark);
	if (single) {
		// One mask with marks inside it too (the cave's): only its outer edge, what touches the outside, as a line in the colour of
		// stone, with the dark of the outside along it.
		std::vector<unsigned char> outside(line.size(), 0);
		std::vector<int> stack;
		for (int x = 0; x < W; x++) stack.insert(stack.end(), {x, (H - 1) * W + x});
		for (int y = 0; y < H; y++) stack.insert(stack.end(), {y * W, y * W + W - 1});
		while (!stack.empty()) {
			const int i = stack.back();
			stack.pop_back();
			if (outside[i] || line[i] >= 0.25f) continue;
			outside[i] = 1;
			const int x = i % W, y = i / W;
			if (x > 0) stack.push_back(i - 1);
			if (x < W - 1) stack.push_back(i + 1);
			if (y > 0) stack.push_back(i - W);
			if (y < H - 1) stack.push_back(i + W);
		}
		std::vector<float> rim(line.size(), 0.0f), shade(line.size(), 0.0f);
		for (int y = 1; y < H - 1; y++) {
			for (int x = 1; x < W - 1; x++) {
				const int i = y * W + x;
				const bool touches = outside[i - 1] || outside[i + 1] || outside[i - W] || outside[i + W];
				if (!outside[i] && touches) rim[i] = 1;
				if (outside[i] && (line[i - 1] >= 0.25f || line[i + 1] >= 0.25f || line[i - W] >= 0.25f || line[i + W] >= 0.25f)) shade[i] = 1;
			}
		}
		line = rim;
		dark = shade;
	}
	// The dark edge only where the game drew it, softened by a pixel: blurred further it spread over the open shapes (the ruins).
	const std::vector<float> smoothLine = Blur(line, W, H, 1), shadow = Blur(dark, W, H, 1);
	// A lone dark mask (caves, ruins, inns) is drawn as its line in the edge's colour.
	const Rgb lit = single ? edgeColor : own;
	const float edgeStrength = single ? 0.0f : hover || pressed ? 0.9f : 0.45f;
	int clip[4] = {0, 0, dw, dh};
	if (ZoomViewBitmap(clip)) clip[0] = std::max(clip[0], 0), clip[1] = std::max(clip[1], 0), clip[2] = std::min(clip[2], dw), clip[3] = std::min(clip[3], dh);
	for (int y = 0; y < H; y++) {
		const int sy = y0 + y;
		if (sy < clip[1] || sy >= clip[3]) continue;
		unsigned short *row = Row(dst, sy);
		if (!row) return kError;
		for (int x = 0; x < W; x++) {
			const int sx = x0 + x;
			if (sx < clip[0] || sx >= clip[2]) continue;
			const size_t i = static_cast<size_t>(y) * W + x;
			const float s = std::min(1.0f, 0.7f * dark[i] + 0.3f * shadow[i]) * edgeStrength, l = single ? std::min(1.0f, smoothLine[i] * 2.4f) : Smooth(0.26f, 0.5f, smoothLine[i]);
			if (s <= 0 && l <= 0) continue;
			Rgb c = From555(row[sx]);
			c = {c.r + (edgeColor.r - c.r) * s, c.g + (edgeColor.g - c.g) * s, c.b + (edgeColor.b - c.b) * s};
			c = {c.r + (lit.r - c.r) * l, c.g + (lit.g - c.g) * l, c.b + (lit.b - c.b) * l};
			row[sx] = To555(c);
		}
	}
	return kDrawn;
}

Drawn DrawGuarded(void *self, int *context)
{
	__try {
		// The screen's picture is locked while the game draws on it: never locked or unlocked here.
		void *dst = reinterpret_cast<ContextBitmap_t>((*reinterpret_cast<void ***>(context))[0x5c / 4])(context, nullptr);
		if (!dst || !reinterpret_cast<LockedPtr_t>(addr::kMemLockedPtr)(At<unsigned>(dst, kBitmapHandle))) return kError;
		return DrawOutline(self, dst);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return kError;
	}
}

// The outline icons seen drawn on the big map of this match, read again when its routes are taken: the game repaints an icon only
// where something changed, so its light comes and goes between its draws.
std::vector<void *> g_icons;
void *g_iconsMap = nullptr;

void NoteIcon(void *self)
{
	void *map = *reinterpret_cast<void **>(addr::kMap);
	if (map != g_iconsMap) {
		g_icons.clear();
		g_fitted.clear();
		g_iconsMap = map;
	}
	if (std::find(g_icons.begin(), g_icons.end(), self) == g_icons.end() && g_icons.size() < 512) g_icons.push_back(self);
}

bool IsIcon(void *p) { return p && *reinterpret_cast<uintptr_t *>(p) == addr::kZoomOutlineIconVtable; }

typedef void *(__fastcall *Cast_t)(void *object, void *edx, const char *className);

// Whether the local player has gone through the cave of a settlement: its building cast to CVXTeleport as the game's SetHover does, and
// CVXTeleport::HasBeenTraversedBy (005cda20): the player's bit (+0x12e4 of the player in g_pGame) in the teleport's +0x214.
bool Traversed(void *settlement)
{
	const char *building = reinterpret_cast<const char *const *>(addr::kHandleTable)[At<unsigned short>(settlement, 0x8c)];
	char *game = *reinterpret_cast<char **>(addr::kGame);
	if (!building || !game) return false;
	char *base = const_cast<char *>(building) + At<int>(At<char *>(building, 4), 4) + 4;
	void *teleport = reinterpret_cast<Cast_t>((*reinterpret_cast<void ***>(base))[1])(base, nullptr, *reinterpret_cast<const char **>(addr::kTeleportClassName));
	char *local = At<char *>(game, 0x12c8);
	if (!teleport || !local) return false;
	const int id = At<int>(local, 8);
	if (id < 0 || id >= 16) return false;
	return (At<unsigned>(game, id * 800 + 0x12e4) & At<unsigned>(teleport, 0x214)) != 0;
}

// A cave under the mouse (+0x80) and its pair (+0x8c, its icon), once the player has gone through either: the game's SetHover
// (00610f90) lights the pair only for the cave gone through. Their settlements (+0x88), or nulls.
// A cave (an icon with a pair, +0x8c) the player knows the way of, having gone through it or its pair: its settlement, its pair's, and
// whether the game lights it (+0x80, which its timer sets when it or its pair is selected, not under the mouse).
bool KnownCave(void *icon, ZoomCave &cave)
{
	__try {
		if (!IsIcon(icon)) return false;
		char *pair = At<char *>(icon, 0x8c);
		if (!IsIcon(pair)) return false;
		cave.settlement = At<void *>(icon, kIconSettlement);
		cave.pair = At<void *>(pair, kIconSettlement);
		if (!cave.settlement || !cave.pair || cave.settlement == cave.pair) return false;
		cave.lit = At<int>(icon, 0x80) != 0;
		return Traversed(cave.settlement) || Traversed(cave.pair);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void __fastcall HookOutlineDraw(void *self, void *edx, int *context, void *area)
{
	if (self) NoteIcon(self);
	if (g_failed || !self || !context) {
		g_origOutline(self, edx, context, area);
		return;
	}
	const Drawn drawn = DrawGuarded(self, context);
	if (drawn == kGame) {
		g_origOutline(self, edx, context, area);
		return;
	}
	if (drawn == kError) {
		g_failed = true;
		LogE("game", "zoom map outlines: ERROR drawing a settlement's outline; the game's are back");
		g_origOutline(self, edx, context, area);
	}
}

}

namespace {
// In place of the icon's HitTest: once its rect follows the contour, the dark mask no longer lines up with it, so the contour decides
// (the building's pixels, its line and its shadow).
int __fastcall HookIconHitTest(void *self, void *edx, int *point)
{
	__try {
		auto f = g_fitted.find(self);
		if (f == g_fitted.end() || !point) return reinterpret_cast<IconHitTest_t>(addr::kZoomOutlineIconHitTest)(self, edx, point);
		short p[2] = {static_cast<short>(point[0]), static_cast<short>(point[1])};
		if (!reinterpret_cast<ContainsPoint_t>(addr::kUIControlContainsPoint)(self, nullptr, p)) return 0;
		auto c = g_contours.find(f->second.cls);
		if (c == g_contours.end()) return 1;
		const int x = point[0] - f->second.x0, y = point[1] - f->second.y0;
		if (x < 0 || y < 0 || x >= c->second.w || y >= c->second.h) return 0;
		const size_t i = static_cast<size_t>(y) * c->second.w + x;
		return c->second.inside[i] || c->second.line[i] > 0.1f || c->second.shade[i] > 0.1f ? 1 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}
}

std::vector<ZoomCave> ZoomOutlinesCaves()
{
	std::vector<ZoomCave> out;
	if (*reinterpret_cast<void **>(addr::kMap) != g_iconsMap) return out;
	for (void *icon : g_icons) {
		ZoomCave cave;
		if (KnownCave(icon, cave) && out.size() < 64) out.push_back(cave);
	}
	return out;
}

void InstallZoomOutlines(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kZoomOutlineIconDraw, &HookOutlineDraw, &g_origOutline)) {
		LogE("game", "zoom map outlines: NOT available, the game's are drawn");
		return;
	}
	LogI("game", "zoom map outlines: smoothed");
	const uintptr_t was = addr::kZoomOutlineIconHitTest, hook = reinterpret_cast<uintptr_t>(&HookIconHitTest);
	if (!PatchCode(addr::kZoomOutlineIconHitTestSlot, &was, &hook, sizeof(hook)))
		LogE("game", "zoom map outlines: the icon's hit test is not the expected one; buildings are clicked by the game's masks");
}
