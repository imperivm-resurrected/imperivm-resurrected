// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldterrain.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <mmintrin.h>
#include <mutex>
#include <new>
#include <utility>

#include "addr/engine.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamelayout.h"
#include "game/worldhooks.h"

namespace {
typedef void(__fastcall *RenderRect_t)(void *terrain, void *edx, int *rect);
typedef void *(__fastcall *BitmapCtor_t)(void *bitmap);
typedef const void *(__fastcall *BitmapCreate_t)(void *bitmap, void *edx, int w, int h, int type, int palette, int pitchSign, int extra);
typedef void *(__fastcall *BitmapDelete_t)(void *bitmap, void *edx, int flags);
typedef void *(__cdecl *OperatorNew_t)(size_t size);
typedef int(__cdecl *MemLock_t)(unsigned handle);
typedef void(__cdecl *MemUnlock_t)(unsigned handle);
typedef uint16_t *(__fastcall *PixelPtr_t)(void *bitmap, void *edx, int x, int y);

// CVXMap +0xc4: the terrain, a CVXTerrain of 0x10fc bytes (its operator new in CVXMap::CVXMap 00541de0). Its cache bitmap is at +0x1c
// and the cache's rect at +0x20 (inclusive ints of the projected space), the only fields of it the copy changes.
const ptrdiff_t kMapTerrain = 0xc4;
const size_t kTerrainBytes = 0x10fc;
const ptrdiff_t kTerrainCache = 0x1c, kTerrainCacheRect = 0x20;
// CBitmap: memory handle +4, width +8, height +0xc, pitch in bytes +0x14; its rows through slot 4 (GetPixelPtr) while the handle is
// locked. Create's type 3 is RGB555; the 0x24 bytes are what the game allocates for one.
const ptrdiff_t kBitmapHandle = 4, kBitmapW = 8, kBitmapH = 0xc, kBitmapPitch = 0x14;
const size_t kBitmapBytes = 0x24;
const int kBitmapRgb555 = 3;
const int kSlotDelete = 2, kSlotCreate = 3, kSlotPixel = 4;

// A strip: RenderRect draws columns of 32 pixels and each one costs its height plus some 300 rows for the relief, so strips are tall and
// narrow. Its left is a multiple of 4 (RenderRect's fast path copies dwords) and of any scale.
const int kTileW = 128, kTileH = 1024;
// Rows of the bitmap below the strip, out of the cache's rect: what ProjectToCache 006217f0 clips its rows to is not known (the rect it is
// given or the cache's, as it should), so a row drawn past the strip lands in the mod's bitmap and not past it. They are looked at after
// each strip; anything drawn there turns the land off (it might draw above the strip too, before the bitmap).
const int kGuardRows = 64, kBitmapRows = kTileH + kGuardRows;
// The bitmap is filled with this before each strip: the game's 555 pixels never have the top bit, so it marks what RenderRect left alone
// (above the map's top edge, past its bounds).
const uint16_t kUnwritten = 0xffff;
// Strips the presenter has not taken yet, at most (it takes them with every frame it draws).
const size_t kQueueBudget = static_cast<size_t>(24) << 20;
const int kMaxScale = kTileW;
const DWORD kReportEveryMs = 10000;

std::atomic<int> g_maxSide{0}, g_texelBytes{0};
std::atomic<size_t> g_budget{0};

struct Build {
	uint64_t id = 0;
	void *game = nullptr, *map = nullptr, *terrain = nullptr;
	int bounds[4] = {};
	int maxSide = 0, texelBytes = 0;
	size_t budget = 0;
	int originX = 0, originY = 0, scale = 1, w = 0, h = 0, cols = 0, rows = 0;
	std::vector<uint8_t> done;
	int left = 0;
	// It cannot be drawn (said why once).
	bool off = false;
	bool checked = false;
	bool hooksSaid = false;
	int64_t ticks = 0, worst = 0, pixels = 0;
	int drawn = 0;
	int topBit = 0;
	bool guardSaid = false;
	DWORD startedAt = 0, reportAt = 0;
};
Build g_build;
uint64_t g_serial = 0;
// The game's CBitmap the strips are drawn into, kTileW x kBitmapRows, and the copy of the terrain that points at it. The bitmap only lives
// through one batch of strips (as RenderRect's own strip does through one call), so no handle of the game's is kept between updates.
void *g_bitmap = nullptr;
alignas(16) uint8_t g_copy[kTerrainBytes];
std::vector<uint16_t> g_pixels;

// The land near the camera at 1:1 (WorldTerrainNear): which strip each slot of the presenter's array holds and the scene that last drew
// it, and the strips drawn for it the presenter has not taken yet.
struct NearSlot {
	int tile = -1;
	uint64_t used = 0;
};
struct Near {
	uint64_t build = 0;
	std::vector<int> slotOf;
	NearSlot slots[kWorldNearSlots];
	int drawn = 0;
	int64_t ticks = 0;
	DWORD reportAt = 0;
};
Near g_near;
std::atomic<bool> g_nearMade{false};

std::mutex g_lock;
WorldTerrainLayout g_layout;
std::deque<WorldNearPiece> g_nearQueue;
std::deque<WorldTerrainTile> g_queue;
size_t g_queued = 0;

int64_t Now()
{
	LARGE_INTEGER q;
	QueryPerformanceCounter(&q);
	return q.QuadPart;
}

int64_t Frequency()
{
	static const int64_t f = [] {
		LARGE_INTEGER q;
		QueryPerformanceFrequency(&q);
		return q.QuadPart > 0 ? q.QuadPart : 1;
	}();
	return f;
}

double Ms(int64_t ticks) { return 1000.0 * static_cast<double>(ticks) / static_cast<double>(Frequency()); }

void *TerrainOf(void *map)
{
	__try {
		return map ? Field<void *>(map, kMapTerrain) : nullptr;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return nullptr;
	}
}

// 1 when nothing hooks the drawing of the land, 0 when something does (RenderRect would call it), -1 on a fault.
int NoLandHooks()
{
	__try {
		const char *list = *reinterpret_cast<const char *const *>(addr::kTerrainOverlayCallbacks);
		if (!list) return 1;
		void *const *head = Field<void *const *>(list, 4);
		return *head == static_cast<const void *>(head) ? 1 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return -1;
	}
}

void **Vtable(void *object) { return *static_cast<void ***>(object); }

// A game CBitmap of w x h in RGB555 with a positive pitch, or null.
void *NewBitmap(int w, int h)
{
	__try {
		void *bmp = reinterpret_cast<OperatorNew_t>(addr::kOperatorNew)(kBitmapBytes);
		if (!bmp) return nullptr;
		reinterpret_cast<BitmapCtor_t>(addr::kBitmapCtor)(bmp);
		const bool made = reinterpret_cast<BitmapCreate_t>(Vtable(bmp)[kSlotCreate])(bmp, nullptr, w, h, kBitmapRgb555, 0, 1, 0) == nullptr;
		if (made && Field<int>(bmp, kBitmapW) == w && Field<int>(bmp, kBitmapH) == h && Field<int>(bmp, kBitmapPitch) >= w * 2) return bmp;
		reinterpret_cast<BitmapDelete_t>(Vtable(bmp)[kSlotDelete])(bmp, nullptr, 1);
		return nullptr;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return nullptr;
	}
}

void DeleteBitmap(void *bmp)
{
	__try {
		reinterpret_cast<BitmapDelete_t>(Vtable(bmp)[kSlotDelete])(bmp, nullptr, 1);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
	}
}

// The w x h pixels of `bmp` from (x, y) copied to `out` (w a row), or, without `out`, set to kUnwritten. False on a fault.
bool BitmapRegion(void *bmp, int x, int y, int w, int h, uint16_t *out)
{
	__try {
		const unsigned handle = Field<unsigned>(bmp, kBitmapHandle);
		reinterpret_cast<MemLock_t>(addr::kMemLock)(handle);
		bool ok = true;
		__try {
			const PixelPtr_t rowAt = reinterpret_cast<PixelPtr_t>(Vtable(bmp)[kSlotPixel]);
			for (int row = 0; row < h && ok; row++) {
				uint16_t *p = rowAt(bmp, nullptr, 0, y + row);
				if (!p) {
					ok = false;
				}
				else if (out) {
					memcpy(out + static_cast<size_t>(row) * w, p + x, static_cast<size_t>(w) * 2);
				}
				else {
					for (int i = 0; i < w; i++) p[x + i] = kUnwritten;
				}
			}
		}
		__finally {
			reinterpret_cast<MemUnlock_t>(addr::kMemUnlock)(handle);
		}
		return ok;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// RenderRect of `rect` (inclusive, projected) on a copy of `terrain` whose cache is the strip of g_bitmap at (bx, by). False on a fault.
// The game's blitters of the land use MMX and never leave it (only its sprite blitters end with EMMS, later in its own frame): the x87
// stack is given back empty, or each float of the rest of this update would read as NaN.
bool DrawLand(const void *terrain, int bx, int by, int *rect)
{
	__try {
		memcpy(g_copy, terrain, kTerrainBytes);
		At<void *>(g_copy, kTerrainCache) = g_bitmap;
		int *cache = &At<int>(g_copy, kTerrainCacheRect);
		cache[0] = bx;
		cache[1] = by;
		cache[2] = bx + kTileW - 1;
		cache[3] = by + kTileH - 1;
		reinterpret_cast<RenderRect_t>(addr::kTerrainRenderRect)(g_copy, nullptr, rect);
		_mm_empty();
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		_mm_empty();
		return false;
	}
}

// The game's own cache of the land in view and its rect, inclusive.
bool CacheOf(const void *terrain, void *&bmp, int rect[4], int &bw, int &bh)
{
	__try {
		bmp = Field<void *>(terrain, kTerrainCache);
		for (int i = 0; i < 4; i++) rect[i] = Field<int>(terrain, kTerrainCacheRect + 4 * i);
		if (!bmp) return false;
		bw = Field<int>(bmp, kBitmapW);
		bh = Field<int>(bmp, kBitmapH);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void Off(const char *why)
{
	g_build.off = true;
	LogW("game", "zoom: the land of the far view cannot be drawn (%s)", why);
}

// Once a layout: a piece of the land in view drawn through the copy against the game's own cache of it, which proves the copy, the
// pixels and where they lie. Only water (animated) may differ.
void SelfCheck(const void *terrain)
{
	void *cache = nullptr;
	int real[4] = {}, cw = 0, ch = 0;
	WorldSilenceRefreshLand(const_cast<void *>(terrain));
	_mm_empty();
	if (!CacheOf(terrain, cache, real, cw, ch)) {
		LogD("game", "zoom: no cache of the land in view to check the far view's land against");
		return;
	}
	const int w = kTileW, h = 256;
	const int x = (((real[0] + real[2]) / 2 - w / 2) & ~3), y = (real[1] + real[3]) / 2 - h / 2;
	if (x < real[0] || y < real[1] || x + w - 1 > real[2] || y + h - 1 > real[3] || x - real[0] + w > cw || y - real[1] + h > ch) {
		LogD("game", "zoom: the land in view (%d,%d-%d,%d) is too small to check the far view's land against", real[0], real[1], real[2], real[3]);
		return;
	}
	std::vector<uint16_t> theirs(static_cast<size_t>(w) * h);
	int rect[4] = {x, y, x + w - 1, y + h - 1};
	const int64_t t0 = Now();
	if (!BitmapRegion(g_bitmap, 0, 0, kTileW, kBitmapRows, nullptr) || !DrawLand(terrain, x, y, rect) ||
		!BitmapRegion(g_bitmap, 0, 0, kTileW, kTileH, g_pixels.data()) || !BitmapRegion(cache, x - real[0], y - real[1], w, h, theirs.data())) {
		LogW("game", "zoom: checking the far view's land faulted");
		return;
	}
	const int64_t ticks = Now() - t0;
	int differ = 0, left = 0;
	for (int j = 0; j < h; j++) {
		for (int i = 0; i < w; i++) {
			const uint16_t ours = g_pixels[static_cast<size_t>(j) * kTileW + i];
			if (ours == kUnwritten) left++;
			else if (ours != theirs[static_cast<size_t>(j) * w + i]) differ++;
		}
	}
	LogI("game", "zoom: the far view's land against the game's at %d,%d (%d x %d): %d pixels differ, %d not drawn (%.2f ms)", x, y, w, h, differ, left, Ms(ticks));
}

void Publish(const WorldTerrainLayout &layout)
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_layout = layout;
	g_queue.clear();
	g_queued = 0;
}

void Start(const int bounds[4], void *game, void *map, void *terrain, int maxSide, int texelBytes, size_t budget)
{
	g_build = Build();
	Build &b = g_build;
	b.id = ++g_serial;
	b.game = game;
	b.map = map;
	b.terrain = terrain;
	std::copy(bounds, bounds + 4, b.bounds);
	b.maxSide = maxSide;
	b.texelBytes = texelBytes;
	b.budget = budget;
	b.originX = bounds[0] & ~3;
	b.originY = bounds[1];
	const int spanX = bounds[2] - b.originX, spanY = bounds[3] - b.originY;
	b.cols = (spanX + kTileW - 1) / kTileW;
	b.rows = (spanY + kTileH - 1) / kTileH;
	b.startedAt = b.reportAt = GetTickCount();
	Publish(WorldTerrainLayout());
	if (spanX < kTileW || spanY < 64 || b.cols <= 0 || b.rows <= 0) {
		Off("the map's bounds are empty");
		return;
	}
	// RenderRect reads the left and top of the cache's rect as shorts.
	if (b.originX < -32768 || b.originY < -32768 || b.originX + (b.cols - 1) * kTileW > 32767 || b.originY + (b.rows - 1) * kTileH > 32767) {
		Off("the map is too big for RenderRect");
		return;
	}
	// The scale doubles until the texture fits, its mips (a third more) included.
	for (b.scale = 1; b.scale <= kMaxScale; b.scale *= 2) {
		b.w = (spanX + b.scale - 1) / b.scale;
		b.h = (spanY + b.scale - 1) / b.scale;
		if (b.w <= maxSide && b.h <= maxSide && static_cast<size_t>(b.w) * b.h * texelBytes / 3 * 4 <= budget) break;
	}
	if (b.scale > kMaxScale) {
		Off("no scale fits a texture");
		return;
	}
	b.done.assign(static_cast<size_t>(b.cols) * b.rows, 0);
	b.left = b.cols * b.rows;
	WorldTerrainLayout layout;
	layout.id = b.id;
	layout.w = b.w;
	layout.h = b.h;
	layout.scale = b.scale;
	layout.x0 = static_cast<float>(b.originX);
	layout.y0 = static_cast<float>(b.originY);
	layout.tiles = b.left;
	Publish(layout);
	LogI("game", "zoom: drawing the far view's land, %d x %d texels at 1:%d (%d bytes each) over %d,%d-%d,%d, in %d strips", b.w, b.h, b.scale, texelBytes,
		bounds[0], bounds[1], bounds[2], bounds[3], b.left);
}

// The strip not drawn yet nearest to (cx, cy).
int Pick(float cx, float cy)
{
	const Build &b = g_build;
	int best = -1;
	double bestD = 0;
	for (int r = 0; r < b.rows; r++) {
		const double dy = b.originY + r * kTileH + kTileH / 2 - static_cast<double>(cy);
		for (int c = 0; c < b.cols; c++) {
			const int i = r * b.cols + c;
			if (b.done[i]) continue;
			const double dx = b.originX + c * kTileW + kTileW / 2 - static_cast<double>(cx);
			const double d = dx * dx + dy * dy;
			if (best < 0 || d < bestD) {
				best = i;
				bestD = d;
			}
		}
	}
	return best;
}

// g_pixels shrunk to the scale: a texel is the mean of the pixels of its square that were drawn, and land when at least half were.
void Shrink(int s, WorldTerrainTile &tile)
{
	const int n = s * s;
	for (int j = 0; j < tile.h; j++) {
		for (int i = 0; i < tile.w; i++) {
			unsigned r = 0, g = 0, b = 0;
			int k = 0;
			for (int dy = 0; dy < s; dy++) {
				const uint16_t *row = &g_pixels[static_cast<size_t>(j * s + dy) * kTileW + i * s];
				for (int dx = 0; dx < s; dx++) {
					const uint16_t p = row[dx];
					if (p == kUnwritten) continue;
					if (p & 0x8000) g_build.topBit++;
					r += (p >> 10) & 31;
					g += (p >> 5) & 31;
					b += p & 31;
					k++;
				}
			}
			uint16_t out = 0;
			if (k * 2 >= n) out = static_cast<uint16_t>(0x8000 | (((r + k / 2) / k) << 10) | (((g + k / 2) / k) << 5) | ((b + k / 2) / k));
			tile.texels[static_cast<size_t>(j) * tile.w + i] = out;
		}
	}
}

// The guard rows after a strip: false when RenderRect drew there (or they cannot be read).
bool GuardsClean()
{
	static std::vector<uint16_t> rows(static_cast<size_t>(kTileW) * kGuardRows);
	if (!BitmapRegion(g_bitmap, 0, kTileH, kTileW, kGuardRows, rows.data())) return false;
	const int written = static_cast<int>(rows.size() - std::count(rows.begin(), rows.end(), kUnwritten));
	if (written && !g_build.guardSaid) {
		g_build.guardSaid = true;
		LogW("game", "zoom: RenderRect drew %d pixels below the far view's strip, out of its cache", written);
	}
	return written == 0;
}

// 1 drawn, 0 RenderRect faulted, -1 it drew past the strip's bitmap.
int DrawStrip(int index, const void *terrain, WorldTerrainTile &tile)
{
	Build &b = g_build;
	const int c = index % b.cols, r = index / b.cols;
	const int bx = b.originX + c * kTileW, by = b.originY + r * kTileH;
	int rect[4] = {std::max(bx, b.bounds[0]), std::max(by, b.bounds[1]), std::min(bx + kTileW, b.bounds[2]) - 1, std::min(by + kTileH, b.bounds[3]) - 1};
	if (!BitmapRegion(g_bitmap, 0, 0, kTileW, kBitmapRows, nullptr) || !DrawLand(terrain, bx, by, rect) ||
		!BitmapRegion(g_bitmap, 0, 0, kTileW, kTileH, g_pixels.data()))
		return 0;
	if (!GuardsClean()) return -1;
	b.pixels += static_cast<int64_t>(rect[2] - rect[0] + 1) * (rect[3] - rect[1] + 1);
	tile.layout = b.id;
	tile.x = c * kTileW / b.scale;
	tile.y = r * kTileH / b.scale;
	tile.w = std::min(kTileW / b.scale, b.w - tile.x);
	tile.h = std::min(kTileH / b.scale, b.h - tile.y);
	tile.texels.assign(static_cast<size_t>(tile.w) * tile.h, 0);
	Shrink(b.scale, tile);
	return 1;
}

void Report(bool finished)
{
	Build &b = g_build;
	const DWORD now = GetTickCount();
	const double nsPerPixel = b.pixels > 0 ? 1e6 * Ms(b.ticks) / static_cast<double>(b.pixels) : 0;
	if (finished) {
		LogI("game", "zoom: the far view's land is drawn: %d strips, %.1f Mpx in %.0f ms of the game's thread (%.1f ns a pixel, %.2f ms the slowest strip), "
			"%.1f s after it started",
			b.drawn, static_cast<double>(b.pixels) / 1e6, Ms(b.ticks), nsPerPixel, Ms(b.worst), (now - b.startedAt) / 1000.0);
		if (b.topBit) LogW("game", "zoom: %d pixels of the land had their top bit set and were taken as not drawn", b.topBit);
		return;
	}
	if (now - b.reportAt < kReportEveryMs) return;
	b.reportAt = now;
	LogD("game", "zoom: far view's land: %d of %d strips in %.1f s, %.0f ms of the game's thread (%.1f ns a pixel, %.2f ms the slowest strip)", b.drawn,
		b.drawn + b.left, (now - b.startedAt) / 1000.0, Ms(b.ticks), nsPerPixel, Ms(b.worst));
}

void Push(WorldTerrainTile &&tile)
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (tile.layout != g_layout.id) return;
	g_queued += tile.texels.size() * sizeof(uint16_t);
	g_queue.push_back(std::move(tile));
}

size_t Queued()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_queued;
}
}

namespace {
// The 1:1 strip at `index` into slot `slot`: false when it cannot be drawn.
bool DrawNear(int index, const void *terrain, int slot, uint64_t serial)
{
	Build &b = g_build;
	const int c = index % b.cols, r = index / b.cols;
	const int bx = b.originX + c * kTileW, by = b.originY + r * kTileH;
	int rect[4] = {std::max(bx, b.bounds[0]), std::max(by, b.bounds[1]), std::min(bx + kTileW, b.bounds[2]) - 1, std::min(by + kTileH, b.bounds[3]) - 1};
	if (!BitmapRegion(g_bitmap, 0, 0, kTileW, kBitmapRows, nullptr) || !DrawLand(terrain, bx, by, rect) ||
		!BitmapRegion(g_bitmap, 0, 0, kTileW, kTileH, g_pixels.data()) || !GuardsClean())
		return false;
	WorldNearPiece piece;
	piece.serial = serial;
	piece.build = b.id;
	piece.slot = slot;
	piece.texels.resize(g_pixels.size());
	for (size_t i = 0; i < g_pixels.size(); i++) piece.texels[i] = g_pixels[i] == kUnwritten ? 0 : static_cast<uint16_t>(g_pixels[i] | 0x8000);
	std::lock_guard<std::mutex> lock(g_lock);
	g_nearQueue.push_back(std::move(piece));
	return true;
}

// A slot for a strip: a free one, else the one drawn from least recently that this scene does not draw from. -1 when none.
int NearSlotFor(uint64_t serial)
{
	int best = -1;
	for (int i = 0; i < kWorldNearSlots; i++) {
		const NearSlot &s = g_near.slots[i];
		if (s.tile < 0) return i;
		if (s.used < serial && (best < 0 || s.used < g_near.slots[best].used)) best = i;
	}
	return best;
}
}

bool WorldTerrainNear(const float view[4], uint64_t serial, double budgetMs, std::vector<WorldNearRef> &out)
{
	out.clear();
	Build &b = g_build;
	if (!b.id || b.off || b.cols <= 0 || b.rows <= 0) return false;
	if (g_nearMade.exchange(false) || g_near.build != b.id) {
		g_near = Near();
		g_near.build = b.id;
		g_near.slotOf.assign(static_cast<size_t>(b.cols) * b.rows, -1);
		std::lock_guard<std::mutex> lock(g_lock);
		g_nearQueue.clear();
	}
	const int c0 = std::max(0, static_cast<int>(std::floor((view[0] - b.originX) / kTileW)));
	const int c1 = std::min(b.cols - 1, static_cast<int>(std::floor((view[2] - b.originX) / kTileW)));
	const int r0 = std::max(0, static_cast<int>(std::floor((view[1] - b.originY) / kTileH)));
	const int r1 = std::min(b.rows - 1, static_cast<int>(std::floor((view[3] - b.originY) / kTileH)));
	if (c0 > c1 || r0 > r1) return true;
	// What is there is drawn from this scene on: it is not thrown out for the strips still missing.
	std::vector<int> missing;
	for (int r = r0; r <= r1; r++) {
		for (int c = c0; c <= c1; c++) {
			const int index = r * b.cols + c;
			const int slot = g_near.slotOf[index];
			if (slot >= 0) g_near.slots[slot].used = serial;
			else missing.push_back(index);
		}
	}
	if (!missing.empty() && NoLandHooks() == 1) {
		const float cx = (view[0] + view[2]) * 0.5f, cy = (view[1] + view[3]) * 0.5f;
		std::sort(missing.begin(), missing.end(), [&](int a, int z) {
			const auto d = [&](int i) {
				const float dx = b.originX + (i % b.cols) * kTileW + kTileW / 2 - cx, dy = b.originY + (i / b.cols) * kTileH + kTileH / 2 - cy;
				return dx * dx + dy * dy;
			};
			return d(a) < d(z);
		});
		void *terrain = b.terrain;
		const int64_t start = Now(), budget = static_cast<int64_t>(budgetMs * Frequency() / 1000.0);
		bool made = false;
		try {
			g_pixels.resize(static_cast<size_t>(kTileW) * kTileH);
			g_bitmap = NewBitmap(kTileW, kBitmapRows);
			made = g_bitmap != nullptr;
			for (size_t k = 0; made && k < missing.size() && (k == 0 || Now() - start < budget); k++) {
				const int slot = NearSlotFor(serial);
				if (slot < 0) break;
				NearSlot &s = g_near.slots[slot];
				if (s.tile >= 0) g_near.slotOf[s.tile] = -1;
				s = NearSlot();
				const int64_t t0 = Now();
				if (!DrawNear(missing[k], terrain, slot, serial)) {
					LogW("game", "zoom: a strip of the land near the camera could not be drawn");
					break;
				}
				g_near.ticks += Now() - t0;
				g_near.drawn++;
				s.tile = missing[k];
				s.used = serial;
				g_near.slotOf[missing[k]] = slot;
			}
		}
		catch (const std::bad_alloc &) {
		}
		if (g_bitmap) DeleteBitmap(g_bitmap);
		g_bitmap = nullptr;
	}
	bool whole = true;
	for (int r = r0; r <= r1; r++) {
		for (int c = c0; c <= c1; c++) {
			const int slot = g_near.slotOf[r * b.cols + c];
			if (slot < 0) {
				whole = false;
				continue;
			}
			WorldNearRef ref;
			ref.slot = slot;
			ref.x = static_cast<float>(b.originX + c * kTileW);
			ref.y = static_cast<float>(b.originY + r * kTileH);
			out.push_back(ref);
		}
	}
	const DWORD now = GetTickCount();
	if (!g_near.reportAt) g_near.reportAt = now;
	if (now - g_near.reportAt >= kReportEveryMs) {
		if (g_near.drawn) LogD("game", "zoom: %d strips of the land near the camera drawn in %.0f ms", g_near.drawn, Ms(g_near.ticks));
		g_near.drawn = 0;
		g_near.ticks = 0;
		g_near.reportAt = now;
	}
	return whole;
}

void WorldTerrainTakeNear(uint64_t upTo, std::vector<WorldNearPiece> &out)
{
	std::lock_guard<std::mutex> lock(g_lock);
	while (!g_nearQueue.empty() && g_nearQueue.front().serial <= upTo) {
		out.push_back(std::move(g_nearQueue.front()));
		g_nearQueue.pop_front();
	}
}

void WorldTerrainNearMade()
{
	g_nearMade = true;
}

void WorldTerrainSetPresenter(int maxSide, int bytesPerTexel, size_t budget)
{
	g_budget = budget;
	g_texelBytes = bytesPerTexel;
	g_maxSide = maxSide;
}

void WorldTerrainStep(const int bounds[4], float cx, float cy, double budgetMs)
{
	const int maxSide = g_maxSide, texelBytes = g_texelBytes;
	const size_t room = g_budget;
	if (maxSide <= 0 || texelBytes <= 0) return;
	void *game = *reinterpret_cast<void **>(addr::kGame);
	void *map = *reinterpret_cast<void **>(addr::kMap);
	void *terrain = TerrainOf(map);
	if (!game || !map || !terrain) return;
	Build &b = g_build;
	if (!b.id || b.game != game || b.map != map || b.terrain != terrain || !std::equal(bounds, bounds + 4, b.bounds) || b.maxSide != maxSide ||
		b.texelBytes != texelBytes || b.budget != room) {
		Start(bounds, game, map, terrain, maxSide, texelBytes, room);
	}
	if (b.off || b.left <= 0) return;
	const int hooks = NoLandHooks();
	if (hooks != 1) {
		if (!b.hooksSaid) LogW("game", "zoom: %s; the far view's land waits", hooks < 0 ? "the land's hooks could not be read" : "something hooks the drawing of the land");
		b.hooksSaid = true;
		return;
	}
	const int64_t start = Now(), budget = static_cast<int64_t>(budgetMs * Frequency() / 1000.0);
	try {
		g_pixels.resize(static_cast<size_t>(kTileW) * kTileH);
	}
	catch (const std::bad_alloc &) {
		Off("no memory");
		return;
	}
	g_bitmap = NewBitmap(kTileW, kBitmapRows);
	if (!g_bitmap) {
		Off("no bitmap of the game's to draw it in");
		return;
	}
	// The bitmap is given back whatever happens below (a strip that cannot be kept for want of memory included).
	try {
		if (!b.checked) {
			b.checked = true;
			SelfCheck(terrain);
		}
		while (b.left > 0) {
			// The presenter takes them meanwhile, under the loading curtain too.
			if (Queued() > kQueueBudget) {
				if (Now() - start >= budget) break;
				Sleep(1);
				continue;
			}
			const int index = Pick(cx, cy);
			if (index < 0) break;
			const int64_t t0 = Now();
			WorldTerrainTile tile;
			const int drawn = DrawStrip(index, terrain, tile);
			if (drawn <= 0) {
				Off(drawn < 0 ? "RenderRect drew past its strip" : "RenderRect faulted");
				break;
			}
			const int64_t ticks = Now() - t0;
			b.ticks += ticks;
			b.worst = std::max(b.worst, ticks);
			b.done[index] = 1;
			b.left--;
			b.drawn++;
			Push(std::move(tile));
			if (b.drawn == 1) LogD("game", "zoom: the far view's first strip of land took %.2f ms", Ms(ticks));
			if (Now() - start >= budget) break;
		}
	}
	catch (const std::bad_alloc &) {
		Off("no memory");
	}
	DeleteBitmap(g_bitmap);
	g_bitmap = nullptr;
	if (!b.off) Report(b.left == 0);
}

bool WorldTerrainWhole()
{
	return g_build.id && !g_build.off && g_build.left == 0 && Queued() == 0;
}

void WorldTerrainForget()
{
	if (g_build.id) {
		if (g_build.left > 0 && !g_build.off) LogD("game", "zoom: the far view's land dropped with %d of %d strips drawn", g_build.drawn, g_build.drawn + g_build.left);
		g_build = Build();
		Publish(WorldTerrainLayout());
	}
	g_near = Near();
	std::lock_guard<std::mutex> lock(g_lock);
	g_nearQueue.clear();
}

WorldTerrainLayout WorldTerrainTake(std::vector<WorldTerrainTile> &out, size_t most)
{
	std::lock_guard<std::mutex> lock(g_lock);
	while (!g_queue.empty() && most-- > 0) {
		g_queued -= g_queue.front().texels.size() * sizeof(uint16_t);
		out.push_back(std::move(g_queue.front()));
		g_queue.pop_front();
	}
	return g_layout;
}
