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
#include <memory>
#include <mmintrin.h>
#include <mutex>
#include <new>
#include <thread>
#include <utility>

#include "addr/engine.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/addrbudget.h"
#include "core/log.h"
#include "core/sysinfo.h"
#include "core/workers.h"
#include "game/gamelayout.h"
#include "game/landpaint.h"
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
typedef void(__fastcall *BlitBlock_t)(void *terrain, void *edx, uint16_t *to, int pitch, int *at, int *size);

// CVXMap +0xc4: the terrain, a CVXTerrain of 0x10fc bytes (its operator new in CVXMap::CVXMap 00541de0). Its cache bitmap is at +0x1c
// and the cache's rect at +0x20 (inclusive ints of the projected space), the only fields of it the copy changes.
const ptrdiff_t kMapTerrain = 0xc4;
const size_t kTerrainBytes = 0x10fc;
const ptrdiff_t kTerrainCache = 0x1c, kTerrainCacheRect = 0x20;
// CBitmap: memory handle +4, width +8, height +0xc, bits a pixel +0x10 (a short), pitch in bytes +0x14; its rows through slot 4 (GetPixelPtr) while the handle is
// locked. Create's type 3 is RGB555; the 0x24 bytes are what the game allocates for one.
const ptrdiff_t kBitmapHandle = 4, kBitmapW = 8, kBitmapH = 0xc, kBitmapBits = 0x10, kBitmapPitch = 0x14;
const size_t kBitmapBytes = 0x24;
const int kBitmapRgb555 = 3;
// CVXGame: its CTerrainTypes (how many at +0x1274, the array at +0x127c, 0x8c bytes each): whether its picture is a CBitmap (0) or a CVQImage (1) and
// those, its frame, how many it has, how tall each is, its group of masks, the type whose picture the foam of its edges has (-1 none), and
// the mean colour of its picture (RGB555).
const ptrdiff_t kGameTypeCount = 0x1274, kGameTypes = 0x127c, kTypeMode = 0, kTypeBitmap = 4, kTypeVq = 8, kTypeFrame = 0xc, kTypeFrames = 0x10, kTypeRows = 0x14;
const ptrdiff_t kTypeGroup = 0x1c, kTypeEdge = 0x20, kTypeMean = 0x28;
const size_t kTypeBytes = 0x8c;
// CVQImage: its codes, their codebook (8 bytes each: four RGB555 pixels), its format (0: a byte a code), width, stride and rows.
const ptrdiff_t kVqCodes = 0, kVqBook = 4, kVqFormat = 8, kVqW = 0x14, kVqStride = 0x1c, kVqRows = 0x20;
const size_t kVqBytes = 0x24, kBookTexels = 256 * 4;
// CVXTerrain: its masks (512 bitmaps of a byte a pixel), how many times its water moved, the bytes of its grids with the dwords of a row
// (the height and the light every 32 units, the type every 64), each with its last column and its last row after that.
const ptrdiff_t kTerrainMasks = 0x30, kTerrainMoves = 0x1030;
const ptrdiff_t kTerrainHeights = 0x103c, kTerrainHeightsRow = 0x104c, kTerrainLights = 0x1068, kTerrainLightsRow = 0x1078;
const ptrdiff_t kTerrainTypes = 0x1094, kTerrainTypesRow = 0x10a4, kGridLastCol = 4, kGridLastRow = 8;
// What the far land's texture of its water may take of the card's memory.
const size_t kWaterBudget = static_cast<size_t>(24) << 20;
// The least the land may be given of the game's addresses, which is a land at 1:4 of the largest maps.
const size_t kLandAddressLeast = static_cast<size_t>(32) << 20;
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
// The threads that help the game's with the strips, how many strips they take at a time, and how many are compared with the game's.
const int kHelpers = 8, kBatch = 32, kCompared = 6;
// The sketch of the land: as fine as this, and of so many texels at most.
const int kSketchScale = 16;
const size_t kSketchTexels = static_cast<size_t>(4) << 20;

std::atomic<int> g_maxSide{0}, g_texelBytes{0};
std::atomic<size_t> g_budget{0};

// The game's types of land as two pictures of it need them: as they are but with the waters at their first frame and no foam, and with the
// shallow water red, the deep one green and all else black.
struct Paint {
	std::vector<uint8_t> still, marks;
	alignas(8) uint8_t vq[3][kVqBytes] = {};
	uint16_t books[3][kBookTexels] = {};
};

struct Build {
	uint64_t id = 0;
	WorldTerrainLayout layout;
	std::shared_ptr<const WorldWater> water;
	WaterGrid grid;
	std::unique_ptr<Paint> paint;
	// None while its match is loaded again (WorldTerrainLetGo).
	void *game = nullptr, *map = nullptr, *terrain = nullptr;
	// What the grids of the land drawn add up to.
	uint64_t mark = 0;
	int bounds[4] = {};
	int maxSide = 0, texelBytes = 0;
	size_t budget = 0;
	int originX = 0, originY = 0, scale = 1, w = 0, h = 0, cols = 0, rows = 0;
	std::vector<uint8_t> done;
	int left = 0;
	// The strips drawn before the sketch is made, at its scale (empty: made already, or none to make).
	LandSketch sketch;
	// It cannot be drawn (said why once).
	bool off = false;
	bool checked = false;
	// The strips are drawn by several threads; else by the game's RenderRect.
	bool shared = false;
	bool hooksSaid = false;
	int64_t ticks = 0, pixels = 0;
	int drawn = 0;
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
Workers &g_workers = *new Workers(std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 1, 1, kHelpers));

// The land near the camera at 1:1 (WorldTerrainNear): which strip each slot of the presenter's array holds and the scene that last drew
// it, and the strips drawn for it the presenter has not taken yet.
struct NearSlot {
	int tile = -1;
	uint64_t used = 0;
	int64_t made = 0;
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

bool CopyBytes(void *to, const void *from, size_t bytes)
{
	__try {
		memcpy(to, from, bytes);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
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

// RenderRect of `rect` (inclusive, projected) on a copy of `terrain` whose cache is the strip of g_bitmap at (bx, by), with the game's types
// of land or, meanwhile, `types` in their place. False on a fault.
// The game's blitters of the land use MMX and never leave it (only its sprite blitters end with EMMS, later in its own frame): the x87
// stack is given back empty, or each float of the rest of this update would read as NaN.
bool DrawLand(const void *terrain, int bx, int by, int *rect, const uint8_t *types = nullptr)
{
	char *game = *reinterpret_cast<char **>(addr::kGame);
	__try {
		memcpy(g_copy, terrain, kTerrainBytes);
		At<void *>(g_copy, kTerrainCache) = g_bitmap;
		int *cache = &At<int>(g_copy, kTerrainCacheRect);
		cache[0] = bx;
		cache[1] = by;
		cache[2] = bx + kTileW - 1;
		cache[3] = by + kTileH - 1;
		const void *theirs = Field<const void *>(game, kGameTypes);
		if (types) At<const void *>(game, kGameTypes) = types;
		__try {
			reinterpret_cast<RenderRect_t>(addr::kTerrainRenderRect)(g_copy, nullptr, rect);
		}
		__finally {
			if (types) At<const void *>(game, kGameTypes) = theirs;
		}
		_mm_empty();
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		_mm_empty();
		return false;
	}
}

// A block of flat land, by the game's BlitBlock on g_copy.
void DrawBlock(void *, uint16_t *to, int x, int y, int w, int rows)
{
	int at[2] = {x, y}, size[2] = {w, rows};
	reinterpret_cast<BlitBlock_t>(addr::kTerrainBlitBlock)(g_copy, nullptr, to, kLandFlatW, at, size);
}

// The same as DrawLand of the strip at (bx, by), on any thread, to `pixels` (kTileW x kTileH). The terrain is copied to g_copy before and
// its types are in place already.
bool PaintStrip(int bx, int by, const int *rect, uint16_t *flat, uint16_t *pixels)
{
	__try {
		LandSource land;
		land.heights = {Field<const uint8_t *>(g_copy, kTerrainHeights), Field<int>(g_copy, kTerrainHeightsRow)};
		land.lights = {Field<const uint8_t *>(g_copy, kTerrainLights), Field<int>(g_copy, kTerrainLightsRow)};
		land.red = reinterpret_cast<const uint16_t *>(addr::kLightRedLut);
		land.greenBlue = reinterpret_cast<const uint16_t *>(addr::kLightGbLut);
		land.block = &DrawBlock;
		const bool painted = PaintLand(land, rect, bx, by, kTileW, kTileH, flat, pixels);
		_mm_empty();
		return painted;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		_mm_empty();
		return false;
	}
}

// What a thread draws a strip in.
struct StripRoom {
	std::vector<uint16_t> flat, pixels;
	bool Clear()
	{
		try {
			flat.resize(static_cast<size_t>(LandFlatRows(kTileH)) * kLandFlatW);
			pixels.assign(static_cast<size_t>(kTileW) * kTileH, kUnwritten);
			return true;
		}
		catch (const std::bad_alloc &) {
			return false;
		}
	}
};
thread_local StripRoom t_room;

// The game's bitmaps the threads read, its masks and the pictures of some types of land, stood in for by these: theirs find their pixels
// through the table of the game's heap, under a lock that may not be there.
struct StandIn {
	alignas(4) uint8_t bitmap[kBitmapBytes];
	uint8_t *first;
};

uint8_t *__fastcall StandInPixel(StandIn *of, void *, int x, int y)
{
	return of->first + static_cast<ptrdiff_t>(Field<int>(of->bitmap, kBitmapPitch)) * y + static_cast<ptrdiff_t>(x) * (Field<short>(of->bitmap, kBitmapBits) >> 3);
}

void *g_standInVtable[kSlotPixel + 1] = {nullptr, nullptr, nullptr, nullptr, reinterpret_cast<void *>(&StandInPixel)};
StandIn g_masks[kWaterMasks];
std::vector<StandIn> g_pictures;
std::vector<uint8_t> g_types;

bool StandInFor(void *bitmap, StandIn &out)
{
	__try {
		memcpy(out.bitmap, bitmap, kBitmapBytes);
		out.first = reinterpret_cast<uint8_t *>(reinterpret_cast<PixelPtr_t>(Vtable(bitmap)[kSlotPixel])(bitmap, nullptr, 0, 0));
		At<void **>(out.bitmap, 0) = g_standInVtable;
		return out.first != nullptr;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The terrain in g_copy and the types of land in g_types, with nothing of the game's heap to go through.
bool ReadyToShare(const void *terrain, const uint8_t *types)
{
	const char *game = *reinterpret_cast<const char *const *>(addr::kGame);
	int count = 0;
	if (!CopyBytes(g_copy, terrain, kTerrainBytes) || !CopyBytes(&count, game + kGameTypeCount, sizeof(count)) || count <= 0 || count > 256) return false;
	for (int i = 0; i < kWaterMasks; i++) {
		void *&mask = At<void *>(g_copy, kTerrainMasks + 4 * static_cast<ptrdiff_t>(i));
		if (!mask) continue;
		if (!StandInFor(mask, g_masks[i])) return false;
		mask = &g_masks[i];
	}
	g_types.resize(count * kTypeBytes);
	g_pictures.resize(count);
	if (!CopyBytes(g_types.data(), types ? types : Field<const uint8_t *>(game, kGameTypes), g_types.size())) return false;
	for (int i = 0; i < count; i++) {
		uint8_t *type = &g_types[i * kTypeBytes];
		void *&picture = At<void *>(type, kTypeBitmap);
		if (Field<int>(type, kTypeMode) != 0 || !picture) continue;
		if (!StandInFor(picture, g_pictures[i])) return false;
		picture = &g_pictures[i];
	}
	return true;
}

// part(i) for each i below `parts` by several threads, with the game's types of land or `types` in their place: this one, the game's,
// takes part and waits for the rest. False, and nothing done, when what they need cannot be read.
template <class Part> bool Share(const void *terrain, const uint8_t *types, int parts, Part &&part)
{
	if (!ReadyToShare(terrain, types)) return false;
	char *game = *reinterpret_cast<char **>(addr::kGame);
	const void *theirs = Field<const void *>(game, kGameTypes);
	At<const void *>(game, kGameTypes) = g_types.data();
	g_workers.Run(parts, part);
	At<const void *>(game, kGameTypes) = theirs;
	return true;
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

// A grid of bytes of the terrain, as large as the game holds it.
bool ReadGrid(const void *terrain, ptrdiff_t at, ptrdiff_t rowAt, int &cols, int &rows, std::vector<uint8_t> &out)
{
	const char *from = static_cast<const char *>(terrain), *grid = nullptr;
	int row = 0, lastCol = 0, lastRow = 0;
	if (!CopyBytes(&grid, from + at, sizeof(grid)) || !CopyBytes(&row, from + rowAt, sizeof(row)) ||
		!CopyBytes(&lastCol, from + rowAt + kGridLastCol, sizeof(lastCol)) || !CopyBytes(&lastRow, from + rowAt + kGridLastRow, sizeof(lastRow)))
		return false;
	cols = lastCol + 1;
	rows = lastRow + 1;
	bool read = grid && row > 0 && cols > 0 && rows > 0 && cols <= 1 << 12 && rows <= 1 << 12;
	if (read) out.resize(static_cast<size_t>(cols) * rows);
	for (int y = 0; read && y < rows; y++) read = CopyBytes(&out[static_cast<size_t>(y) * cols], grid + static_cast<ptrdiff_t>(row) * 4 * y, cols);
	if (!read) LogW("game", "zoom: a grid of the land (+0x%x) cannot be read: %d x %d, %d dwords a row", static_cast<unsigned>(at), cols, rows, row);
	return read;
}

// 0 when they cannot be read.
uint64_t LandMark(const void *terrain)
{
	uint64_t mark = 0xcbf29ce484222325;
	const ptrdiff_t grids[][2] = {{kTerrainTypes, kTerrainTypesRow}, {kTerrainHeights, kTerrainHeightsRow}, {kTerrainLights, kTerrainLightsRow}};
	std::vector<uint8_t> grid;
	for (const auto &g : grids) {
		int cols = 0, rows = 0;
		if (!ReadGrid(terrain, g[0], g[1], cols, rows, grid)) return 0;
		mark = (mark ^ static_cast<uint64_t>(cols)) * 0x100000001b3;
		for (uint8_t v : grid) mark = (mark ^ v) * 0x100000001b3;
	}
	return mark ? mark : 1;
}

// One of the terrain's masks, whose rows say with their first byte when they are all one thing (0x80 nothing, 0xc0 everything), else hold
// 0 to 32 a pixel. A null one is empty.
bool CopyMask(const void *terrain, int index, uint8_t *out)
{
	__try {
		void *mask = Field<void *>(terrain, kTerrainMasks + 4 * static_cast<ptrdiff_t>(index));
		if (!mask) return true;
		const int h = std::min(Field<int>(mask, kBitmapH), kWaterMaskH);
		if (Field<int>(mask, kBitmapW) < kWaterMaskW || h <= 0) return false;
		const unsigned handle = Field<unsigned>(mask, kBitmapHandle);
		reinterpret_cast<MemLock_t>(addr::kMemLock)(handle);
		__try {
			const PixelPtr_t rowAt = reinterpret_cast<PixelPtr_t>(Vtable(mask)[kSlotPixel]);
			for (int y = 0; y < kWaterMaskH; y++) {
				const uint8_t *row = reinterpret_cast<const uint8_t *>(rowAt(mask, nullptr, 0, std::min(y, h - 1)));
				uint8_t *to = out + static_cast<size_t>(y) * kWaterMaskW;
				for (int x = 0; x < kWaterMaskW; x++) to[x] = row[0] == 0x80 ? 0 : row[0] == 0xc0 ? 255 : static_cast<uint8_t>(std::min<int>(row[x], 32) * 255 / 32);
			}
		}
		__finally {
			reinterpret_cast<MemUnlock_t>(addr::kMemUnlock)(handle);
		}
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The picture of a type, when it is a CVQImage of a byte a code; its CVQImage in `vq`.
bool ReadPattern(const uint8_t *type, uint8_t *vq, WorldWaterPattern &out)
{
	const int frames = Field<int>(type, kTypeFrames), rows = Field<int>(type, kTypeRows);
	if (Field<int>(type, kTypeMode) != 1 || frames <= 0 || frames > 64 || rows <= 0 || rows > 2048 || !CopyBytes(vq, Field<const void *>(type, kTypeVq), kVqBytes)) return false;
	const int stride = Field<int>(vq, kVqStride);
	if (Field<int>(vq, kVqFormat) != 0 || stride <= 0 || stride > 4096 || Field<int>(vq, kVqRows) < frames * rows) {
		LogW("game", "zoom: a picture of the water is of the format %d, %d x %d, for %d frames of %d rows", Field<int>(vq, kVqFormat), stride, Field<int>(vq, kVqRows), frames, rows);
		return false;
	}
	std::vector<uint8_t> codes(static_cast<size_t>(stride) * frames * rows);
	std::vector<uint16_t> book(kBookTexels);
	return CopyBytes(codes.data(), Field<const void *>(vq, kVqCodes), codes.size()) &&
		CopyBytes(book.data(), Field<const void *>(vq, kVqBook), kBookTexels * sizeof(uint16_t)) &&
		DecodeWater(codes.data(), stride, book.data(), Field<int>(vq, kVqW), rows, frames, out);
}

// What moves of the land of this map. Null, with why, when there is none or it cannot be told: then the water stays still.
std::shared_ptr<WorldWater> ReadWater(const void *terrain, const char *&why)
{
	Build &b = g_build;
	const char *game = static_cast<const char *>(b.game);
	int count = 0;
	const uint8_t *types = nullptr;
	why = "its types of land cannot be read";
	if (!CopyBytes(&count, game + kGameTypeCount, sizeof(count)) || !CopyBytes(&types, game + kGameTypes, sizeof(types)) || !types ||
		count <= kDeepWater || count > 256)
		return nullptr;
	std::unique_ptr<Paint> paint = std::make_unique<Paint>();
	paint->still.resize(count * kTypeBytes);
	if (!CopyBytes(paint->still.data(), types, paint->still.size())) return nullptr;

	WaterGrid &grid = b.grid;
	int litCols = 0, litRows = 0;
	why = "its grids cannot be read";
	if (!ReadGrid(terrain, kTerrainTypes, kTerrainTypesRow, grid.cols, grid.rows, grid.types)) return nullptr;
	why = nullptr;
	if (std::none_of(grid.types.begin(), grid.types.end(), [](uint8_t t) { return t == kShallowWater || t == kDeepWater; })) return nullptr;
	why = "its grids cannot be read";
	if (!ReadGrid(terrain, kTerrainHeights, kTerrainHeightsRow, grid.fineCols, grid.fineRows, grid.heights) ||
		!ReadGrid(terrain, kTerrainLights, kTerrainLightsRow, litCols, litRows, grid.lights) || litCols != grid.fineCols || litRows != grid.fineRows)
		return nullptr;

	std::shared_ptr<WorldWater> water = std::make_shared<WorldWater>();
	uint8_t *shallow = &paint->still[kShallowWater * kTypeBytes], *deep = &paint->still[kDeepWater * kTypeBytes];
	const int edge = Field<int>(shallow, kTypeEdge);
	uint8_t vq[kVqBytes] = {}, other[kVqBytes] = {};
	why = "its pictures are not as expected";
	if (!ReadPattern(shallow, vq, water->shallow) || !ReadPattern(deep, other, water->deep)) return nullptr;
	if (edge >= 0 && edge < count && !ReadPattern(&paint->still[edge * kTypeBytes], other, water->foam)) return nullptr;
	water->masks.assign(static_cast<size_t>(kWaterMasks) * kWaterMaskW * kWaterMaskH, 0);
	why = "its masks are not as expected";
	for (int i = 0; i < kWaterMasks; i++) {
		if (!CopyMask(terrain, i, &water->masks[static_cast<size_t>(i) * kWaterMaskW * kWaterMaskH])) return nullptr;
	}
	uint16_t lut[32 * 32] = {};
	uint8_t light[32] = {};
	if (!CopyBytes(lut, reinterpret_cast<const void *>(addr::kLightRedLut), sizeof(lut))) return nullptr;
	for (int i = 0; i < 32; i++) light[i] = static_cast<uint8_t>(std::min((lut[i * 32 + 16] >> 10 & 31) * 100 / 16, 255));
	if (!water->foam.texels.empty()) FindShores(grid, Field<int>(deep, kTypeGroup), light, water->shores);

	At<int>(shallow, kTypeFrame) = At<int>(deep, kTypeFrame) = 0;
	At<int>(shallow, kTypeEdge) = -1;
	paint->marks = paint->still;
	for (int i = 0; i < 3; i++) {
		memcpy(paint->vq[i], vq, kVqBytes);
		At<const void *>(paint->vq[i], kVqBook) = paint->books[i];
		std::fill(paint->books[i], paint->books[i] + kBookTexels, static_cast<uint16_t>(i == 0 ? 31 << 10 : i == 1 ? 31 << 5 : 0));
	}
	for (int i = 0; i < count; i++) {
		uint8_t *type = &paint->marks[i * kTypeBytes];
		const int group = Field<int>(type, kTypeGroup);
		memcpy(type, shallow, kTypeBytes);
		At<int>(type, kTypeGroup) = group;
		At<const void *>(type, kTypeVq) = paint->vq[i == kShallowWater ? 0 : i == kDeepWater ? 1 : 2];
	}
	for (int s = std::max(4, b.scale);; s *= 2) {
		water->scale = s;
		water->w = (b.w * b.scale + s - 1) / s;
		water->h = (b.h * b.scale + s - 1) / s;
		if (s >= kMaxScale || (water->w <= b.maxSide && water->h <= b.maxSide && static_cast<size_t>(water->w) * water->h * 2 / 3 * 4 <= kWaterBudget)) break;
	}
	b.paint = std::move(paint);
	why = nullptr;
	return water;
}

// How the strip at (bx, by) shows the water, at 1:s: nothing when it shows none. False on a fault.
bool DrawWater(const void *terrain, int bx, int by, int *rect, int s, std::vector<uint8_t> &out)
{
	out.clear();
	const Build &b = g_build;
	if (!b.paint || !WaterInStrip(b.grid, bx, by, kTileW, kTileH)) return true;
	if (!BitmapRegion(g_bitmap, 0, 0, kTileW, kBitmapRows, nullptr) || !DrawLand(terrain, bx, by, rect, b.paint->marks.data()) ||
		!BitmapRegion(g_bitmap, 0, 0, kTileW, kTileH, g_pixels.data()))
		return false;
	ShrinkWater(g_pixels.data(), kTileW, kTileH, s, kUnwritten, out);
	return true;
}

// The types of land the strips are drawn with: the game's, or still ones while something moves over them.
const uint8_t *StillTypes() { return g_build.paint ? g_build.paint->still.data() : nullptr; }

// Once a map: a strip with water at another frame, as the game draws it and as the presenter will. False when they are not alike.
bool CheckMoving(const void *terrain, const WorldWater &water)
{
	const Build &b = g_build;
	const WaterGrid &grid = b.grid;
	// The strip whose middle has the most water round it.
	int best = -1, most = 0;
	for (int i = 0; i < b.cols * b.rows; i++) {
		const int c = (b.originX + i % b.cols * kTileW) / 64, r = (b.originY + i / b.cols * kTileH + kTileH / 2) * 256 / 0xb5 / 64;
		int n = 0;
		for (int y = r - 6; y <= r + 6; y++) {
			for (int x = c; x <= c + 2; x++) {
				if (x < 0 || y < 0 || x >= grid.cols || y >= grid.rows) continue;
				const int type = grid.types[static_cast<size_t>(y) * grid.cols + x];
				n += type == kShallowWater || type == kDeepWater;
			}
		}
		if (n > most) {
			most = n;
			best = i;
		}
	}
	if (best < 0) return true;
	const int frame = std::max(1, water.shallow.frames / 2);
	std::vector<uint8_t> later = b.paint->still;
	At<int>(&later[kShallowWater * kTypeBytes], kTypeFrame) = frame;
	At<int>(&later[kDeepWater * kTypeBytes], kTypeFrame) = frame % water.deep.frames;
	const int bx = b.originX + best % b.cols * kTileW, by = b.originY + best / b.cols * kTileH;
	int rect[4] = {std::max(bx, b.bounds[0]), std::max(by, b.bounds[1]), std::min(bx + kTileW, b.bounds[2]) - 1, std::min(by + kTileH, b.bounds[3]) - 1};
	std::vector<uint16_t> pictures[3];
	const uint8_t *with[3] = {b.paint->still.data(), b.paint->marks.data(), later.data()};
	for (int i = 0; i < 3; i++) {
		pictures[i].resize(static_cast<size_t>(kTileW) * kTileH);
		if (!BitmapRegion(g_bitmap, 0, 0, kTileW, kBitmapRows, nullptr) || !DrawLand(terrain, bx, by, rect, with[i]) ||
			!BitmapRegion(g_bitmap, 0, 0, kTileW, kTileH, pictures[i].data()))
			return false;
	}
	const WaterCheck c = CheckWater(pictures[0].data(), pictures[1].data(), pictures[2].data(), kTileW, kTileH, bx, by, kUnwritten, water.shallow, water.deep, frame);
	LogI("game", "zoom: the water at %d,%d as the game draws it at frame %d, over %d pixels: %.2f off standing still, %.2f moved", bx, by, frame, c.pixels, c.still, c.moved);
	return c.moved <= 0.3 || c.moved < c.still * 0.6;
}

// The land drawn so far, at the scale of the sketch.
void KeepForSketch(const WorldTerrainTile &tile)
{
	Build &b = g_build;
	LandSketch &s = b.sketch;
	if (s.texels.empty()) return;
	const int k = s.scale / b.scale;
	for (int y = tile.y / k; y * k < tile.y + tile.h && y < s.h; y++) {
		for (int x = tile.x / k; x * k < tile.x + tile.w && x < s.w; x++) {
			unsigned sum[3] = {}, n = 0;
			for (int j = std::max(y * k, tile.y); j < std::min((y + 1) * k, tile.y + tile.h); j++) {
				for (int i = std::max(x * k, tile.x); i < std::min((x + 1) * k, tile.x + tile.w); i++) {
					const uint16_t p = tile.texels[static_cast<size_t>(j - tile.y) * tile.w + (i - tile.x)];
					if (!(p & 0x8000)) continue;
					for (int c = 0; c < 3; c++) sum[c] += (p >> (10 - 5 * c)) & 31;
					n++;
				}
			}
			if (n * 2 < static_cast<unsigned>(k * k)) continue;
			unsigned out = 0x8000;
			for (int c = 0; c < 3; c++) out |= (sum[c] + n / 2) / n << (10 - 5 * c);
			s.texels[static_cast<size_t>(y) * s.w + x] = static_cast<uint16_t>(out);
		}
	}
}

void ShowSketch(std::shared_ptr<const LandSketch> sketch)
{
	g_build.layout.sketch = sketch;
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_layout.id == g_build.id) g_layout.sketch = std::move(sketch);
}

// The whole land at once, from the grids of the map and the strips drawn so far, for the presenter to show until the rest is drawn.
void MakeSketch(const void *terrain)
{
	Build &b = g_build;
	if (b.sketch.texels.empty()) return;
	const std::shared_ptr<LandSketch> sketch = std::make_shared<LandSketch>(std::move(b.sketch));
	b.sketch = LandSketch();
	const int64_t t0 = Now();
	WaterGrid grid;
	int litCols = 0, litRows = 0, count = 0;
	const uint8_t *types = nullptr;
	uint16_t means[256] = {};
	const char *game = static_cast<const char *>(b.game);
	bool read = CopyBytes(&count, game + kGameTypeCount, sizeof(count)) && CopyBytes(&types, game + kGameTypes, sizeof(types)) && types && count > 0 && count <= 256;
	for (int i = 0; read && i < count; i++) read = CopyBytes(&means[i], types + i * kTypeBytes + kTypeMean, sizeof(means[i]));
	if (!read || !ReadGrid(terrain, kTerrainTypes, kTerrainTypesRow, grid.cols, grid.rows, grid.types) ||
		!ReadGrid(terrain, kTerrainHeights, kTerrainHeightsRow, grid.fineCols, grid.fineRows, grid.heights) ||
		!ReadGrid(terrain, kTerrainLights, kTerrainLightsRow, litCols, litRows, grid.lights) || litCols != grid.fineCols || litRows != grid.fineRows) {
		LogW("game", "zoom: no sketch of the far view's land: the map's grids cannot be read");
		return;
	}
	const LandSketchCheck c = SketchLand(grid, b.originX, b.originY, means, *sketch);
	LogI("game", "zoom: a sketch of the far view's land, %d x %d at 1:%d, with %d of %d strips drawn: %.2f off them over %d texels, %d types from them (%.0f ms)",
		sketch->w, sketch->h, sketch->scale, b.drawn, b.drawn + b.left, c.off, c.texels, c.learned, Ms(Now() - t0));
	ShowSketch(sketch);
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
	// The card may hold `budget`, but the game's own addresses are what a 32-bit process runs out of (13 mods leave 2 GB of them after loading):
	// the land is made coarser before it takes what the game needs.
	const AddressRoom room = AddressRoomNow();
	const size_t fit = static_cast<size_t>(AddressBudget(budget, kLandAddressLeast, room));
	if (fit < budget) {
		LogW("game", "zoom: %u MB of the game's addresses are free (largest block %u MB): the far view's land may take %u MB, not the %u MB of the card", static_cast<unsigned>(room.free >> 20),
			static_cast<unsigned>(room.largest >> 20), static_cast<unsigned>(fit >> 20), static_cast<unsigned>(budget >> 20));
	}
	// The scale doubles until the texture fits, its mips (a third more) included.
	for (b.scale = 1; b.scale <= kMaxScale; b.scale *= 2) {
		b.w = (spanX + b.scale - 1) / b.scale;
		b.h = (spanY + b.scale - 1) / b.scale;
		if (b.w <= maxSide && b.h <= maxSide && static_cast<size_t>(b.w) * b.h * texelBytes / 3 * 4 <= fit) break;
	}
	if (b.scale > kMaxScale) {
		Off("no scale fits a texture");
		return;
	}
	b.done.assign(static_cast<size_t>(b.cols) * b.rows, 0);
	b.left = b.cols * b.rows;
	LandSketch &sketch = b.sketch;
	for (sketch.scale = std::max(b.scale, kSketchScale);; sketch.scale *= 2) {
		const int k = sketch.scale / b.scale;
		sketch.w = (b.w + k - 1) / k;
		sketch.h = (b.h + k - 1) / k;
		if (static_cast<size_t>(sketch.w) * sketch.h <= kSketchTexels) break;
	}
	sketch.texels.assign(static_cast<size_t>(sketch.w) * sketch.h, 0);
	WorldTerrainLayout layout;
	layout.id = b.id;
	layout.w = b.w;
	layout.h = b.h;
	layout.scale = b.scale;
	layout.x0 = static_cast<float>(b.originX);
	layout.y0 = static_cast<float>(b.originY);
	layout.tiles = b.left;
	b.layout = layout;
	Publish(layout);
	LogI("game", "zoom: drawing the far view's land, %d x %d texels at 1:%d (%d bytes each) over %d,%d-%d,%d, in %d strips", b.w, b.h, b.scale, texelBytes,
		bounds[0], bounds[1], bounds[2], bounds[3], b.left);
}

// What moves over the land, before the first strip of it is drawn.
void StartWater(const void *terrain)
{
	Build &b = g_build;
	const int64_t t0 = Now();
	const char *why = nullptr;
	std::shared_ptr<WorldWater> water;
	try {
		water = ReadWater(terrain, why);
		if (water && !CheckMoving(terrain, *water)) {
			water.reset();
			why = "it is not as the game draws it";
		}
	}
	catch (const std::bad_alloc &) {
		water.reset();
		why = "no memory";
	}
	if (!water) {
		b.paint.reset();
		b.grid = WaterGrid();
		if (why) LogW("game", "zoom: the water stays still (%s)", why);
		return;
	}
	LogI("game", "zoom: the water moves: %d frames of %d x %d, %zu squares with foam, how much shows of it at 1:%d (%.1f ms)", water->shallow.frames, water->shallow.w,
		water->shallow.h, water->shores.size(), water->scale, Ms(Now() - t0));
	b.water = water;
	b.layout.water = std::move(water);
	Publish(b.layout);
}

// The part of the strip `index` inside the map, inclusive, and its top left corner.
void StripRect(int index, int &bx, int &by, int rect[4])
{
	const Build &b = g_build;
	bx = b.originX + index % b.cols * kTileW;
	by = b.originY + index / b.cols * kTileH;
	rect[0] = std::max(bx, b.bounds[0]);
	rect[1] = std::max(by, b.bounds[1]);
	rect[2] = std::min(bx + kTileW, b.bounds[2]) - 1;
	rect[3] = std::min(by + kTileH, b.bounds[3]) - 1;
}

// Once a map: whether the threads, all at once, draw some of its strips as the game does, with its water and without.
bool CheckShared(const void *terrain)
{
	const Build &b = g_build;
	const int64_t total = static_cast<int64_t>(b.cols) * b.rows;
	int differ = 0, pixels = 0;
	int64_t theirs = 0, ours = 0;
	const uint8_t *with[2] = {StillTypes(), b.paint ? b.paint->marks.data() : nullptr};
	for (int pass = 0; pass < (b.paint ? 2 : 1); pass++) {
		std::vector<uint16_t> painted[kCompared];
		std::atomic<int> failed{0};
		const int64_t t0 = Now();
		const bool shared = Share(terrain, with[pass], kCompared, [&](int i) {
			int bx = 0, by = 0, rect[4] = {};
			StripRect(static_cast<int>((i * 2 + 1) * total / (kCompared * 2)), bx, by, rect);
			if (t_room.Clear() && PaintStrip(bx, by, rect, t_room.flat.data(), t_room.pixels.data())) painted[i].swap(t_room.pixels);
			else failed++;
		});
		if (!shared || failed) {
			LogW("game", "zoom: the mod cannot draw the land (%d of %d strips)", failed.load(), kCompared);
			return false;
		}
		const int64_t t1 = Now();
		for (int i = 0; i < kCompared; i++) {
			int bx = 0, by = 0, rect[4] = {};
			StripRect(static_cast<int>((i * 2 + 1) * total / (kCompared * 2)), bx, by, rect);
			if (!BitmapRegion(g_bitmap, 0, 0, kTileW, kBitmapRows, nullptr) || !DrawLand(terrain, bx, by, rect, with[pass]) ||
				!BitmapRegion(g_bitmap, 0, 0, kTileW, kTileH, g_pixels.data()))
				return false;
			pixels += kTileW * kTileH;
			for (size_t k = 0; k < g_pixels.size(); k++) differ += g_pixels[k] != painted[i][k];
		}
		ours += t1 - t0;
		theirs += Now() - t1;
	}
	LogI("game", "zoom: the land as the mod draws it against the game's: %d of %d pixels differ (%.1f ms, the game's %.1f ms)", differ, pixels, Ms(ours), Ms(theirs));
	// A few might, where the game reads past the map's end.
	return differ <= pixels / 10000;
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

// The texture's strip of these pixels.
void MakeTile(int index, const uint16_t *pixels, WorldTerrainTile &tile)
{
	const Build &b = g_build;
	const int c = index % b.cols, r = index / b.cols;
	tile.layout = b.id;
	tile.x = c * kTileW / b.scale;
	tile.y = r * kTileH / b.scale;
	tile.w = std::min(kTileW / b.scale, b.w - tile.x);
	tile.h = std::min(kTileH / b.scale, b.h - tile.y);
	tile.texels.assign(static_cast<size_t>(tile.w) * tile.h, 0);
	ShrinkLand(pixels, kTileW, b.scale, kUnwritten, tile.texels.data(), tile.w, tile.h);
	if (!b.water) return;
	const int s = b.water->scale;
	tile.waterX = c * kTileW / s;
	tile.waterY = r * kTileH / s;
	tile.waterW = kTileW / s;
	tile.waterH = kTileH / s;
}

// A strip the threads draw.
struct Shared {
	int index = 0;
	bool drawn = false;
	WorldTerrainTile tile;
	WorldNearPiece piece;
};

// The strips of `jobs` drawn by several threads, each handed to make(job, pixels), and then how they show the water, at 1:s, to
// water(job). False when one could not be.
template <class Make, class Water> bool DrawShared(const void *terrain, std::vector<Shared> &jobs, int s, Make &&make, Water &&water)
{
	const auto draw = [&](Shared &job) {
		int bx = 0, by = 0, rect[4] = {};
		StripRect(job.index, bx, by, rect);
		return t_room.Clear() && PaintStrip(bx, by, rect, t_room.flat.data(), t_room.pixels.data());
	};
	// What a thread throws would end the game.
	const auto part = [&](Shared &job, auto &&then) {
		job.drawn = false;
		try {
			if (!draw(job)) return;
			then();
			job.drawn = true;
		}
		catch (const std::bad_alloc &) {
		}
	};
	const auto all = [](const std::vector<Shared> &list) { return std::all_of(list.begin(), list.end(), [](const Shared &j) { return j.drawn; }); };
	if (!Share(terrain, StillTypes(), static_cast<int>(jobs.size()), [&](int i) { part(jobs[i], [&] { make(jobs[i], t_room.pixels.data()); }); }) || !all(jobs)) return false;
	const Build &b = g_build;
	if (!b.paint) return true;
	std::vector<Shared *> wet;
	for (Shared &job : jobs) {
		int bx = 0, by = 0, rect[4] = {};
		StripRect(job.index, bx, by, rect);
		if (WaterInStrip(b.grid, bx, by, kTileW, kTileH)) wet.push_back(&job);
	}
	if (wet.empty()) return true;
	return Share(terrain, b.paint->marks.data(), static_cast<int>(wet.size()),
			   [&](int i) { part(*wet[i], [&] { ShrinkWater(t_room.pixels.data(), kTileW, kTileH, s, kUnwritten, water(*wet[i])); }); }) && all(jobs);
}

// 1 drawn, 0 RenderRect faulted, -1 it drew past the strip's bitmap.
int DrawStrip(int index, const void *terrain, WorldTerrainTile &tile)
{
	const Build &b = g_build;
	int bx = 0, by = 0, rect[4] = {};
	StripRect(index, bx, by, rect);
	if (!BitmapRegion(g_bitmap, 0, 0, kTileW, kBitmapRows, nullptr) || !DrawLand(terrain, bx, by, rect, StillTypes()) ||
		!BitmapRegion(g_bitmap, 0, 0, kTileW, kTileH, g_pixels.data()))
		return 0;
	if (!GuardsClean()) return -1;
	MakeTile(index, g_pixels.data(), tile);
	return !b.water || DrawWater(terrain, bx, by, rect, b.water->scale, tile.water) ? 1 : 0;
}

void Report(bool finished)
{
	Build &b = g_build;
	const DWORD now = GetTickCount();
	const double nsPerPixel = b.pixels > 0 ? 1e6 * Ms(b.ticks) / static_cast<double>(b.pixels) : 0;
	if (finished) {
		LogI("game", "zoom: the far view's land is drawn: %d strips, %.1f Mpx in %.0f ms of the game's thread (%.1f ns a pixel, %s), %.1f s after it started", b.drawn,
			static_cast<double>(b.pixels) / 1e6, Ms(b.ticks), nsPerPixel, b.shared ? "by several threads" : "by the game's own drawing", (now - b.startedAt) / 1000.0);
		return;
	}
	if (now - b.reportAt < kReportEveryMs) return;
	b.reportAt = now;
	LogD("game", "zoom: far view's land: %d of %d strips in %.1f s, %.0f ms of the game's thread (%.1f ns a pixel)", b.drawn, b.drawn + b.left,
		(now - b.startedAt) / 1000.0, Ms(b.ticks), nsPerPixel);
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

// The land drawn before the match was loaded again serves the one there is now, whose map is the same.
bool TakeBack(void *game, void *map, void *terrain)
{
	Build &b = g_build;
	const int64_t t0 = Now();
	b.game = game;
	b.map = map;
	b.terrain = terrain;
	const char *why = nullptr;
	try {
		// The pictures of the types of land are others: the strips near the camera are still drawn with them.
		if (LandMark(terrain) == b.mark && (!b.water || ReadWater(terrain, why))) {
			LogI("game", "zoom: the far view's land stays, the map is the same (%.1f ms)", Ms(Now() - t0));
			return true;
		}
	}
	catch (const std::bad_alloc &) {
	}
	LogI("game", "zoom: the far view's land is drawn again (%s)", why ? why : "the map is another");
	WorldTerrainForget();
	return false;
}
}

namespace {
void NearTexels(const uint16_t *pixels, std::vector<uint16_t> &out)
{
	out.resize(static_cast<size_t>(kTileW) * kTileH);
	for (size_t i = 0; i < out.size(); i++) out[i] = pixels[i] == kUnwritten ? 0 : static_cast<uint16_t>(pixels[i] | 0x8000);
}

// The 1:1 strip at `index` into slot `slot`: false when it cannot be drawn.
bool DrawNear(int index, const void *terrain, int slot, uint64_t serial)
{
	const Build &b = g_build;
	int bx = 0, by = 0, rect[4] = {};
	StripRect(index, bx, by, rect);
	if (!BitmapRegion(g_bitmap, 0, 0, kTileW, kBitmapRows, nullptr) || !DrawLand(terrain, bx, by, rect, StillTypes()) ||
		!BitmapRegion(g_bitmap, 0, 0, kTileW, kTileH, g_pixels.data()) || !GuardsClean())
		return false;
	WorldNearPiece piece;
	piece.serial = serial;
	piece.build = b.id;
	piece.slot = slot;
	NearTexels(g_pixels.data(), piece.texels);
	if (!DrawWater(terrain, bx, by, rect, kWaterNearScale, piece.water)) return false;
	std::lock_guard<std::mutex> lock(g_lock);
	g_nearQueue.push_back(std::move(piece));
	return true;
}

// The same for several at once, by several threads: `slots` has one for each of `indices`.
bool DrawNearShared(const std::vector<int> &indices, const std::vector<int> &slots, const void *terrain, uint64_t serial)
{
	std::vector<Shared> jobs(indices.size());
	for (size_t i = 0; i < jobs.size(); i++) {
		jobs[i].index = indices[i];
		jobs[i].piece.serial = serial;
		jobs[i].piece.build = g_build.id;
		jobs[i].piece.slot = slots[i];
	}
	if (!DrawShared(terrain, jobs, kWaterNearScale, [](Shared &job, const uint16_t *pixels) { NearTexels(pixels, job.piece.texels); },
			[](Shared &job) -> std::vector<uint8_t> & { return job.piece.water; }))
		return false;
	std::lock_guard<std::mutex> lock(g_lock);
	for (Shared &job : jobs) g_nearQueue.push_back(std::move(job.piece));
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

bool WorldTerrainNear(const float view[4], const float shown[4], uint64_t serial, double budgetMs, std::vector<WorldNearRef> &out, WorldNearCount &count)
{
	out.clear();
	count = WorldNearCount();
	Build &b = g_build;
	if (!b.id || b.off || !b.terrain || b.cols <= 0 || b.rows <= 0) return false;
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
			for (size_t k = 0; b.shared && k < missing.size() && (k == 0 || Now() - start < budget);) {
				// One for each thread, so the budget is kept to.
				std::vector<int> indices, slots;
				const int64_t t0 = Now();
				for (; k < missing.size() && static_cast<int>(indices.size()) < kHelpers; k++) {
					const int slot = NearSlotFor(serial);
					if (slot < 0) break;
					NearSlot &s = g_near.slots[slot];
					if (s.tile >= 0) g_near.slotOf[s.tile] = -1;
					// Kept from the next ones of this batch.
					s.tile = missing[k];
					s.used = serial;
					indices.push_back(missing[k]);
					slots.push_back(slot);
				}
				if (indices.empty()) break;
				const bool drawn = DrawNearShared(indices, slots, terrain, serial);
				for (size_t i = 0; i < indices.size(); i++) {
					if (drawn) {
						g_near.slotOf[indices[i]] = slots[i];
						g_near.slots[slots[i]].made = Now();
					}
					else g_near.slots[slots[i]] = NearSlot();
				}
				if (!drawn) {
					LogW("game", "zoom: the strips of the land near the camera could not be drawn by the mod; the game draws them");
					b.shared = false;
					break;
				}
				g_near.ticks += Now() - t0;
				g_near.drawn += static_cast<int>(indices.size());
			}
			if (!b.shared) {
				g_pixels.resize(static_cast<size_t>(kTileW) * kTileH);
				g_bitmap = NewBitmap(kTileW, kBitmapRows);
				made = g_bitmap != nullptr;
			}
			for (size_t k = 0; made && k < missing.size() && (k == 0 || Now() - start < budget); k++) {
				if (g_near.slotOf[missing[k]] >= 0) continue;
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
				s.made = Now();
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
			const float x = static_cast<float>(b.originX + c * kTileW), y = static_cast<float>(b.originY + r * kTileH);
			const bool in = x < shown[2] && x + kTileW > shown[0] && y < shown[3] && y + kTileH > shown[1];
			count.needed += in;
			count.there += in && slot >= 0;
			if (slot < 0) {
				whole = false;
				continue;
			}
			WorldNearRef ref;
			ref.slot = slot;
			ref.x = x;
			ref.y = y;
			ref.made = g_near.slots[slot].made;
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
	if (b.id && !b.terrain && std::equal(bounds, bounds + 4, b.bounds) && b.maxSide == maxSide && b.texelBytes == texelBytes && b.budget == room &&
		TakeBack(game, map, terrain)) {
		return;
	}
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
	if (!b.shared) g_bitmap = NewBitmap(kTileW, kBitmapRows);
	if (!b.shared && !g_bitmap) {
		Off("no bitmap of the game's to draw it in");
		return;
	}
	// The bitmap is given back whatever happens below (a strip that cannot be kept for want of memory included).
	try {
		if (!b.checked) {
			b.checked = true;
			SelfCheck(terrain);
			StartWater(terrain);
			b.shared = CheckShared(terrain);
			if (!b.shared) LogW("game", "zoom: the game draws the land of the far view itself, more slowly");
		}
		const auto keep = [&](int index, WorldTerrainTile &tile) {
			b.left--;
			b.drawn++;
			int bx = 0, by = 0, rect[4] = {};
			StripRect(index, bx, by, rect);
			b.pixels += static_cast<int64_t>(rect[2] - rect[0] + 1) * (rect[3] - rect[1] + 1);
			KeepForSketch(tile);
			Push(std::move(tile));
		};
		while (b.left > 0) {
			// The presenter takes them meanwhile, under the loading curtain too.
			if (Queued() > kQueueBudget) {
				if (Now() - start >= budget) break;
				Sleep(1);
				continue;
			}
			const int64_t t0 = Now();
			if (b.shared) {
				// Small batches in a match, whose budget is a few strips long.
				const int batch = std::min(b.left, budgetMs < 100 ? kHelpers : kBatch);
				std::vector<Shared> jobs(batch);
				for (Shared &job : jobs) {
					job.index = Pick(cx, cy);
					b.done[job.index] = 1;
				}
				const bool drawn = DrawShared(terrain, jobs, b.water ? b.water->scale : 1, [](Shared &job, const uint16_t *pixels) { MakeTile(job.index, pixels, job.tile); },
					[](Shared &job) -> std::vector<uint8_t> & { return job.tile.water; });
				if (!drawn) {
					for (const Shared &job : jobs) b.done[job.index] = 0;
					b.shared = false;
					LogW("game", "zoom: the strips of the far view's land could not be drawn by the mod; the game draws them");
					// With the next update, which has a bitmap for it.
					break;
				}
				for (Shared &job : jobs) keep(job.index, job.tile);
				b.ticks += Now() - t0;
				if (Now() - start >= budget) break;
				continue;
			}
			const int index = Pick(cx, cy);
			if (index < 0) break;
			WorldTerrainTile tile;
			const int drawn = DrawStrip(index, terrain, tile);
			if (drawn <= 0) {
				Off(drawn < 0 ? "RenderRect drew past its strip" : "RenderRect faulted");
				break;
			}
			b.ticks += Now() - t0;
			b.done[index] = 1;
			keep(index, tile);
			if (Now() - start >= budget) break;
		}
		if (b.left > 0 && !b.off) {
			MakeSketch(terrain);
		}
		else if (b.left == 0) {
			b.sketch = LandSketch();
			ShowSketch(nullptr);
		}
	}
	catch (const std::bad_alloc &) {
		Off("no memory");
	}
	if (g_bitmap) DeleteBitmap(g_bitmap);
	g_bitmap = nullptr;
	if (b.left == 0) b.mark = LandMark(terrain);
	if (!b.off) Report(b.left == 0);
}

WorldWaterNow WorldTerrainWaterNow()
{
	WorldWaterNow now;
	const Build &b = g_build;
	if (!b.water || !b.terrain) return now;
	const uint8_t *types = nullptr;
	int shallow = 0, deep = 0;
	unsigned moves = 0;
	if (!CopyBytes(&types, static_cast<const char *>(b.game) + kGameTypes, sizeof(types)) || !types ||
		!CopyBytes(&shallow, types + kShallowWater * kTypeBytes + kTypeFrame, sizeof(shallow)) ||
		!CopyBytes(&deep, types + kDeepWater * kTypeBytes + kTypeFrame, sizeof(deep)) ||
		!CopyBytes(&moves, static_cast<const char *>(b.terrain) + kTerrainMoves, sizeof(moves)))
		return now;
	now.shallow = std::clamp(shallow, 0, b.water->shallow.frames - 1);
	now.deep = std::clamp(deep, 0, b.water->deep.frames - 1);
	now.foam = static_cast<int>(moves % kFoamFrames);
	return now;
}

bool WorldTerrainWhole()
{
	return g_build.id && !g_build.off && g_build.terrain && g_build.left == 0 && Queued() == 0;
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

void WorldTerrainLetGo()
{
	Build &b = g_build;
	if (b.id && !b.off && b.mark && b.left == 0 && Queued() == 0) {
		b.game = b.map = b.terrain = nullptr;
		b.paint.reset();
	}
	else WorldTerrainForget();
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
