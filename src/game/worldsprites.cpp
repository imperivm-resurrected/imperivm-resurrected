// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldsprites.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <mutex>
#include <new>
#include <unordered_map>
#include <utility>

#include "addr/world.h"
#include "core/crashlog.h"
#include "core/log.h"
#include "game/gamelayout.h"

namespace {
typedef void(__cdecl *ComputePalette_t)(const WorldTint *tint, void *palette, int shades, uint16_t *out);

// CRLE: width +4, height +8, format +0xc (short: 1 indexed bytes, 3 RGB555 words, 7 a mask without pixels), its data +0x10 (a table of
// one offset a row from the data, 32-bit when +0x28 is set, else 16-bit; then each row as pairs of a skip and a count, each count followed
// by its pixels), the data's size +0x1c (CRLE::LoadRLE 0065b330; the blitters DrawRLE8ToRGB555 0065a400 and their siblings).
const ptrdiff_t kRleW = 4, kRleH = 8, kRleFormat = 0xc, kRleData = 0x10, kRleSize = 0x1c, kRleWide = 0x28;
const int kFormatIndexed = 1, kFormatRgb555 = 3, kFormatMask = 7;
// CPalette: how many colours it has.
const ptrdiff_t kPaletteCount = 8;
// The 64 shades of player n - 1 (n 0..16): CVXGame +0x1240 + n * 800, the player's +0x294 (BuildColorShadeTable64 00607ea0).
const ptrdiff_t kShadeTables = 0x1240;
const int kShadeTableCount = 17;
const int kEffectShades = 0, kMostEffects = 4;
// A cell of the game is never near this big, packed or not.
const int kMostSide = 8192;
const uint32_t kMostPacked = 64u << 20;

// What may wait for the unpacking thread: with more than the first, nothing is asked for ahead; with more than the second, nothing at all.
const size_t kPackedAhead = static_cast<size_t>(16) << 20, kPackedMost = static_cast<size_t>(48) << 20;
// The unpacking thread waits while this much waits for the card.
const size_t kUnpackedMost = static_cast<size_t>(32) << 20;
// Without room: a cell is asked for again after this long, and a page not drawn from for this long may be emptied.
const DWORD kRetryMs = 500, kPageIdleMs = 15000;
const DWORD kRowIdleMs = 5000;

int64_t Now()
{
	LARGE_INTEGER q;
	QueryPerformanceCounter(&q);
	return q.QuadPart;
}

double Ms(int64_t ticks)
{
	static const int64_t f = [] {
		LARGE_INTEGER q;
		QueryPerformanceFrequency(&q);
		return q.QuadPart > 0 ? q.QuadPart : 1;
	}();
	return 1000.0 * static_cast<double>(ticks) / static_cast<double>(f);
}

// ---- Shared between the threads, under g_lock ---------------------------------------------------------------------------------------

// A cell to unpack, or (freePage) a page of the atlas to take as empty.
struct Job {
	uint64_t epoch = 0;
	uint32_t id = 0;
	int w = 0, h = 0, format = 0;
	bool wide = false, urgent = false, freePage = false;
	uint32_t page = 0, generation = 0;
	std::vector<uint8_t> packed;
};

std::mutex g_lock;
uint64_t g_epoch = 1;
std::deque<Job> g_urgent, g_ahead;
std::deque<WorldSpriteBlob> g_urgentBlobs, g_blobs;
std::vector<WorldSpriteBlob> g_done;
std::vector<WorldPaletteBlob> g_paletteBlobs;
size_t g_packedBytes = 0, g_blobBytes = 0;
// How many times each page was emptied: a cell placed before that has lost its place.
uint32_t g_generations[kWorldAtlasPages] = {};
int g_pagesUsed = 0;
std::atomic<int> g_room{0};
std::atomic<HANDLE> g_wake{nullptr};

void Finish(WorldSpriteBlob &&b)
{
	b.texels = std::vector<uint8_t>();
	g_done.push_back(std::move(b));
}

// ---- The unpacking thread ------------------------------------------------------------------------------------------------------------

// Where the cells go: rows of cells of about one height across the pages, each page filled downwards.
struct Packer {
	struct Shelf {
		int page = 0, x = 0, y = 0, h = 0;
	};
	std::vector<Shelf> open;
	int bottoms[kWorldAtlasPages] = {};
	int used = 0;

	static int RowHeight(int h)
	{
		const int step = h <= 64 ? 4 : h <= 128 ? 8 : h <= 256 ? 16 : h <= 512 ? 32 : 64;
		return std::min((h + step - 1) / step * step, kWorldAtlasSide);
	}

	bool Place(int w, int h, int room, int &page, int &x, int &y)
	{
		const int rh = RowHeight(h);
		for (Shelf &s : open) {
			if (s.page >= room || s.h != rh || s.x + w > kWorldAtlasSide) continue;
			page = s.page;
			x = s.x;
			y = s.y;
			s.x += w;
			return true;
		}
		for (int p = 0; p < std::min(room, kWorldAtlasPages); p++) {
			if (bottoms[p] + rh > kWorldAtlasSide) continue;
			Shelf s;
			s.page = p;
			s.x = w;
			s.y = bottoms[p];
			s.h = rh;
			bottoms[p] += rh;
			used = std::max(used, p + 1);
			page = p;
			x = 0;
			y = s.y;
			// A few rows of each height stay open: what is left of the fullest is given up.
			int same = 0;
			size_t fullest = open.size();
			for (size_t i = 0; i < open.size(); i++) {
				if (open[i].h != rh) continue;
				same++;
				if (fullest == open.size() || open[i].x > open[fullest].x) fullest = i;
			}
			if (same >= 6) open[fullest] = s;
			else open.push_back(s);
			return true;
		}
		return false;
	}

	void Empty(int page)
	{
		open.erase(std::remove_if(open.begin(), open.end(), [page](const Shelf &s) { return s.page == page; }), open.end());
		bottoms[page] = 0;
	}
};

// Every run of pixels of the packed rows: run(x, y, count, pixels), within the cell. False when the rows are not as expected.
template <class F> bool EachRun(const Job &j, F &&run)
{
	const int bytes = j.format == kFormatIndexed ? 1 : j.format == kFormatRgb555 ? 2 : 0;
	const uint8_t *d = j.packed.data();
	const size_t size = j.packed.size();
	if (static_cast<size_t>(j.h) * (j.wide ? 4 : 2) > size) return false;
	for (int y = 0; y < j.h; y++) {
		size_t p = 0;
		if (j.wide) {
			uint32_t v;
			memcpy(&v, d + static_cast<size_t>(y) * 4, 4);
			p = v;
		}
		else {
			uint16_t v;
			memcpy(&v, d + static_cast<size_t>(y) * 2, 2);
			p = v;
		}
		int x = 0;
		while (x < j.w) {
			if (p > size || size - p < 2) return false;
			const int skip = d[p], count = d[p + 1];
			p += 2;
			if (!skip && !count) break;
			x += skip;
			const size_t length = static_cast<size_t>(count) * bytes;
			if (size - p < length) return false;
			const int shown = std::min(count, j.w - x);
			if (shown > 0) run(x, y, shown, d + p);
			x += count;
			p += length;
		}
	}
	return true;
}

// The cell trimmed, placed and unpacked into `b`.
void Unpack(const Job &j, Packer &packer, WorldSpriteBlob &b)
{
	b.id = j.id;
	b.result = -1;
	int x0 = j.w, y0 = j.h, x1 = 0, y1 = 0;
	uint32_t used[256] = {};
	const bool read = EachRun(j, [&](int x, int y, int count, const uint8_t *pixels) {
		x0 = std::min(x0, x);
		x1 = std::max(x1, x + count);
		y0 = std::min(y0, y);
		y1 = y + 1;
		if (j.format == kFormatIndexed) {
			for (int k = 0; k < count; k++) used[pixels[k]]++;
		}
	});
	if (!read) return;
	WorldAtlasCell &c = b.cell;
	c.texels = j.format == kFormatIndexed ? kWorldTexelsIndexed : j.format == kFormatMask ? kWorldTexelsMask : kWorldTexelsRgb;
	if (x1 <= x0 || y1 <= y0) {
		b.result = 1;
		return;
	}
	const int w = x1 - x0, h = y1 - y0;
	const int stride = c.texels == kWorldTexelsMask ? (w + 7) / 8 : c.texels == kWorldTexelsRgb ? 2 * w : w;
	if (stride > kWorldAtlasSide || h > kWorldAtlasSide) return;
	// The index no pixel of the cell uses marks where it shows nothing; with all of them used, the rarest gives way to its neighbour.
	int clear = 0;
	for (int i = 1; i < 256 && used[clear]; i++) {
		if (used[i] < used[clear]) clear = i;
	}
	const uint8_t instead = static_cast<uint8_t>(clear ^ 1);
	int page = 0, x = 0, y = 0;
	b.texels.assign(static_cast<size_t>(stride) * h, static_cast<uint8_t>(c.texels == kWorldTexelsIndexed ? clear : 0));
	if (!packer.Place(stride, h, g_room.load(), page, x, y)) {
		b.result = 0;
		return;
	}
	EachRun(j, [&](int rx, int ry, int count, const uint8_t *pixels) {
		uint8_t *row = b.texels.data() + static_cast<size_t>(ry - y0) * stride;
		const int at = rx - x0;
		if (c.texels == kWorldTexelsIndexed) {
			for (int k = 0; k < count; k++) row[at + k] = pixels[k] == clear ? instead : pixels[k];
		}
		else if (c.texels == kWorldTexelsMask) {
			for (int k = at; k < at + count; k++) row[k >> 3] |= static_cast<uint8_t>(1 << (k & 7));
		}
		else {
			for (int k = 0; k < count; k++) {
				row[2 * (at + k)] = pixels[2 * k];
				row[2 * (at + k) + 1] = static_cast<uint8_t>(pixels[2 * k + 1] | 0x80);
			}
		}
	});
	c.dx = static_cast<int16_t>(x0);
	c.dy = static_cast<int16_t>(y0);
	c.w = static_cast<int16_t>(w);
	c.h = static_cast<int16_t>(h);
	c.page = static_cast<uint16_t>(page);
	c.x = static_cast<uint16_t>(x);
	c.y = static_cast<uint16_t>(y);
	c.clear = static_cast<uint8_t>(clear);
	b.result = 1;
}

// The next job, or false when there is none or too much waits for the card.
bool NextJob(Job &j)
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_blobBytes > kUnpackedMost) return false;
	std::deque<Job> &from = g_urgent.empty() ? g_ahead : g_urgent;
	if (from.empty()) return false;
	j = std::move(from.front());
	from.pop_front();
	g_packedBytes -= j.packed.size();
	return true;
}

// One job done: its cell goes to the card, or straight to what is known of it when there is nothing to upload.
void Work(const Job &j, Packer &packer)
{
	WorldSpriteBlob b;
	try {
		Unpack(j, packer, b);
	}
	catch (const std::bad_alloc &) {
		b.result = 0;
	}
	if (b.result <= 0) b.texels = std::vector<uint8_t>();
	std::lock_guard<std::mutex> lock(g_lock);
	if (j.epoch != g_epoch) return;
	g_pagesUsed = packer.used;
	b.generation = g_generations[b.cell.page];
	if (b.texels.empty()) {
		Finish(std::move(b));
		return;
	}
	const size_t bytes = b.texels.size();
	(j.urgent ? g_urgentBlobs : g_blobs).push_back(std::move(b));
	g_blobBytes += bytes;
}

DWORD WINAPI UnpackThread(void *)
{
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	uint64_t epoch = 0;
	Packer packer;
	for (;;) {
		Job j;
		if (!NextJob(j)) {
			WaitForSingleObject(g_wake.load(), 20);
			continue;
		}
		if (j.epoch != epoch) {
			epoch = j.epoch;
			packer = Packer();
		}
		if (j.freePage) {
			packer.Empty(static_cast<int>(j.page));
			std::lock_guard<std::mutex> lock(g_lock);
			if (j.epoch == g_epoch) g_generations[j.page] = j.generation;
			continue;
		}
		try {
			Work(j, packer);
		}
		catch (const std::bad_alloc &) {
			LogE("game", "far view: no memory for a picture");
		}
	}
}

void Send(Job &&j)
{
	if (!g_wake.load()) {
		g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
		const HANDLE thread = CreateThread(nullptr, 0, UnpackThread, nullptr, 0, nullptr);
		if (thread) CloseHandle(thread);
		else LogE("game", "far view: the thread that unpacks the pictures could not be started");
	}
	{
		std::lock_guard<std::mutex> lock(g_lock);
		j.epoch = g_epoch;
		const size_t bytes = j.packed.size();
		(j.urgent ? g_urgent : g_ahead).push_back(std::move(j));
		g_packedBytes += bytes;
	}
	SetEvent(g_wake.load());
}

// ---- The game thread -----------------------------------------------------------------------------------------------------------------

enum : uint8_t { kNone, kAsked, kThere, kBad };
struct Cell {
	const void *rle = nullptr, *data = nullptr;
	uint8_t state = kNone;
	DWORD retryAt = 0;
	WorldAtlasCell cell;
};
struct PointerHash {
	size_t operator()(const void *p) const { return static_cast<size_t>((reinterpret_cast<uintptr_t>(p) >> 3) * 0x9e3779b1u); }
};

std::vector<Cell> g_cells;
std::unordered_map<const void *, uint32_t, PointerHash> g_ids;
std::deque<WorldSpriteKey> g_preload;
DWORD g_now = 1;
// When a scene last drew from each page, and how many times each was emptied (as the unpacking thread will know it).
DWORD g_pageUsed[kWorldAtlasPages] = {};
uint32_t g_pageGeneration[kWorldAtlasPages] = {};
// The atlas was full once: no more is loaded ahead. A cell wanted now had no room.
bool g_full = false, g_noRoom = false;
WorldSpritesStats g_stats;

struct RowKey {
	const void *palette = nullptr;
	WorldTint tint;
	uint32_t shades = 0;
	bool operator==(const RowKey &o) const { return palette == o.palette && shades == o.shades && !memcmp(&tint, &o.tint, sizeof(tint)); }
};
struct RowKeyHash {
	size_t operator()(const RowKey &k) const
	{
		uint32_t h = (static_cast<uint32_t>(reinterpret_cast<uintptr_t>(k.palette) >> 3) * 0x9e3779b1u) ^ k.shades;
		h = (h ^ k.tint.kinds) * 16777619u;
		for (const int32_t p : k.tint.params) h = (h ^ static_cast<uint32_t>(p)) * 16777619u;
		return (h ^ static_cast<uint32_t>(k.tint.count)) * 16777619u;
	}
};
std::unordered_map<RowKey, int, RowKeyHash> g_rows;
// The same colours are one row, whatever sheet they are of.
std::unordered_map<uint64_t, int> g_rowOf;
struct Row {
	uint64_t hash = 0;
	DWORD used = 0;
};
std::vector<Row> g_rowUse;
uint32_t g_shades[kShadeTableCount] = {};

bool ReadShades(const void *game, int n, uint16_t *out)
{
	bool ok = true;
	++g_crashLogQuiet;
	__try {
		memcpy(out, static_cast<const char *>(game) + kShadeTables + static_cast<ptrdiff_t>(n) * layout::kPlayerSize, 64 * sizeof(uint16_t));
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

bool ReadPalette(const void *palette, const WorldTint &tint, bool shades, uint16_t *out)
{
	bool ok = false;
	++g_crashLogQuiet;
	__try {
		const int count = Field<int>(palette, kPaletteCount);
		if (count > 0 && count <= 256) {
			reinterpret_cast<ComputePalette_t>(addr::kComputePalette)(&tint, const_cast<void *>(palette), shades ? 1 : 0, out);
			ok = true;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

struct Header {
	int w = 0, h = 0, format = 0;
	const uint8_t *data = nullptr;
	uint32_t size = 0;
	bool wide = false;
};

bool ReadHeader(const void *rle, Header &r)
{
	bool ok = true;
	++g_crashLogQuiet;
	__try {
		r.w = Field<int>(rle, kRleW);
		r.h = Field<int>(rle, kRleH);
		r.format = Field<short>(rle, kRleFormat);
		r.data = Field<const uint8_t *>(rle, kRleData);
		r.size = Field<uint32_t>(rle, kRleSize);
		r.wide = Field<int>(rle, kRleWide) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

// Where the packed rows end, for a CRLE that does not say its size. 0 when they are not as expected.
uint32_t PackedSize(const Header &r)
{
	size_t end = 0;
	++g_crashLogQuiet;
	__try {
		const int bytes = r.format == kFormatIndexed ? 1 : r.format == kFormatRgb555 ? 2 : 0;
		for (int y = 0; y < r.h && end <= kMostPacked; y++) {
			size_t p = r.wide ? reinterpret_cast<const uint32_t *>(r.data)[y] : reinterpret_cast<const uint16_t *>(r.data)[y];
			for (int x = 0; x < r.w && p <= kMostPacked;) {
				const int skip = r.data[p], count = r.data[p + 1];
				p += 2 + static_cast<size_t>(count) * bytes;
				if (!skip && !count) break;
				x += skip + count;
			}
			end = std::max(end, p);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		end = 0;
	}
	--g_crashLogQuiet;
	return end <= kMostPacked ? static_cast<uint32_t>(end) : 0;
}

bool CopyPacked(const uint8_t *from, uint8_t *to, uint32_t size)
{
	bool ok = true;
	++g_crashLogQuiet;
	__try {
		memcpy(to, from, size);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

size_t PackedWaiting()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_packedBytes;
}

uint32_t IdOf(const WorldSpriteKey &key)
{
	const auto it = g_ids.find(key.rle);
	if (it != g_ids.end()) {
		if (g_cells[it->second].data == key.data) return it->second;
		// The game freed that picture and made another one at its place.
		g_ids.erase(it);
	}
	Cell c;
	c.rle = key.rle;
	c.data = key.data;
	g_cells.push_back(c);
	const uint32_t id = static_cast<uint32_t>(g_cells.size() - 1);
	g_ids.emplace(key.rle, id);
	return id;
}

// Copies the cell's packed rows and sends them to be unpacked.
void Ask(uint32_t id, bool urgent)
{
	Cell &c = g_cells[id];
	const int64_t t0 = Now();
	Header r;
	bool ok = ReadHeader(c.rle, r) && r.data && r.data == c.data && r.w > 0 && r.h > 0 && r.w <= kMostSide && r.h <= kMostSide &&
		(r.format == kFormatIndexed || r.format == kFormatRgb555 || r.format == kFormatMask);
	if (ok && !r.size) r.size = PackedSize(r);
	ok = ok && r.size > 0 && r.size <= kMostPacked;
	if (ok) {
		Job j;
		j.id = id;
		j.w = r.w;
		j.h = r.h;
		j.format = r.format;
		j.wide = r.wide;
		j.urgent = urgent;
		try {
			j.packed.resize(r.size);
		}
		catch (const std::bad_alloc &) {
			c.retryAt = g_now + kRetryMs;
			return;
		}
		ok = CopyPacked(r.data, j.packed.data(), r.size);
		if (ok) {
			Send(std::move(j));
			c.state = kAsked;
			g_stats.asked++;
		}
	}
	if (!ok) {
		static int logged = 0;
		if (logged++ < 8) LogW("game", "far view: a picture of %d x %d (format %d, %u bytes) cannot be read", r.w, r.h, r.format, r.size);
		c.state = kBad;
		g_stats.unsupported++;
	}
	g_stats.copyTicks += Now() - t0;
}

// Takes what became of the cells sent.
void Drain()
{
	static std::vector<WorldSpriteBlob> done;
	done.clear();
	{
		std::lock_guard<std::mutex> lock(g_lock);
		done.swap(g_done);
		g_stats.pages = g_pagesUsed;
		g_stats.waitingBytes = g_packedBytes + g_blobBytes;
	}
	for (const WorldSpriteBlob &b : done) {
		if (b.id >= g_cells.size()) continue;
		Cell &c = g_cells[b.id];
		if (b.result < 0) {
			static int logged = 0;
			if (logged++ < 8) LogW("game", "far view: a picture could not be unpacked (%p)", c.rle);
			c.state = kBad;
			g_stats.unsupported++;
		}
		else if (b.result == 0) {
			if (!g_full) LogW("game", "far view: the card has no more room for the objects' pictures (%d pages); the rest load as they are drawn", g_room.load());
			g_full = g_noRoom = true;
			g_stats.noRoom++;
			c.state = kNone;
			c.retryAt = g_now + kRetryMs;
		}
		else if (b.cell.w > 0 && b.generation != g_pageGeneration[b.cell.page]) {
			c.state = kNone;
		}
		else {
			if (b.cell.w > 0 && !g_pageUsed[b.cell.page]) g_pageUsed[b.cell.page] = g_now;
			c.state = kThere;
			c.cell = b.cell;
			g_stats.loaded++;
		}
	}
}

// Room for what is drawn now: the page drawn from longest ago is emptied, when no scene has for a while.
void FreePage()
{
	g_noRoom = false;
	int oldest = -1;
	for (int p = 0; p < std::min(g_room.load(), kWorldAtlasPages); p++) {
		if (g_now - g_pageUsed[p] >= kPageIdleMs && (oldest < 0 || g_now - g_pageUsed[p] > g_now - g_pageUsed[oldest])) oldest = p;
	}
	if (oldest < 0) return;
	for (Cell &c : g_cells) {
		if (c.state == kThere && c.cell.w > 0 && c.cell.page == oldest) c.state = kNone;
	}
	g_pageUsed[oldest] = g_now;
	Job j;
	j.freePage = j.urgent = true;
	j.page = static_cast<uint32_t>(oldest);
	j.generation = ++g_pageGeneration[oldest];
	Send(std::move(j));
	g_stats.pagesFreed++;
}

uint32_t From555(unsigned p)
{
	const auto five = [](unsigned v) { return (v * 255 + 15) / 31; };
	return 0xff000000u | (five((p >> 10) & 31) << 16) | (five((p >> 5) & 31) << 8) | five(p & 31);
}

// A new row, else the one no scene has drawn with for the longest (what was in it is forgotten); -1 when all are in use.
int FreeRow()
{
	if (g_rowUse.size() < static_cast<size_t>(kWorldPaletteRows)) {
		g_rowUse.push_back(Row());
		return static_cast<int>(g_rowUse.size() - 1);
	}
	int oldest = 0;
	for (int i = 1; i < kWorldPaletteRows; i++) {
		if (g_now - g_rowUse[i].used > g_now - g_rowUse[oldest].used) oldest = i;
	}
	if (g_now - g_rowUse[oldest].used < kRowIdleMs) return -1;
	g_rowOf.erase(g_rowUse[oldest].hash);
	for (auto it = g_rows.begin(); it != g_rows.end();) {
		if (it->second == oldest) it = g_rows.erase(it);
		else ++it;
	}
	return oldest;
}

DWORD Tick() { return std::max<DWORD>(GetTickCount(), 1); }
}

void WorldSpritesBeginFrame(const void *game)
{
	g_now = Tick();
	Drain();
	if (g_noRoom) FreePage();
	for (int n = 0; n < kShadeTableCount; n++) {
		uint16_t raw[64];
		uint32_t h = 0;
		if (game && ReadShades(game, n, raw)) {
			h = 2166136261u;
			for (const uint16_t v : raw) h = (h ^ v) * 16777619u;
		}
		g_shades[n] = h;
	}
}

int WorldSpritesCell(const WorldSpriteKey &key, bool want, WorldAtlasCell &cell)
{
	if (!key.rle || !key.data) return -1;
	const uint32_t id = IdOf(key);
	const Cell &c = g_cells[id];
	if (c.state == kThere) {
		cell = c.cell;
		if (cell.w > 0) g_pageUsed[cell.page] = g_now;
		return 1;
	}
	if (c.state == kNone && want && g_room.load() > 0 && static_cast<int32_t>(g_now - c.retryAt) >= 0 && PackedWaiting() < kPackedMost) Ask(id, true);
	return c.state == kBad ? -1 : 0;
}

int WorldSpritesPalette(const void *palette, const WorldTint &tint, bool shades)
{
	if (!palette) return kWorldPaletteUnreadable;
	// Without its owner's shades the effect 0 does nothing: the key then does not tell the owners apart.
	RowKey key;
	key.palette = palette;
	key.tint.count = std::clamp(tint.count, 0, kMostEffects);
	for (int i = 0; i < key.tint.count; i++) {
		const uint32_t kind = (tint.kinds >> (8 * i)) & 0xff;
		key.tint.kinds |= kind << (8 * i);
		if (kind != kEffectShades) {
			key.tint.params[i] = tint.params[i];
		}
		else if (shades) {
			const int n = tint.params[i];
			if (n < 0 || n >= kShadeTableCount || !g_shades[n]) return kWorldPaletteUnreadable;
			key.tint.params[i] = n;
			key.shades = g_shades[n];
		}
	}
	const auto known = g_rows.find(key);
	if (known != g_rows.end()) {
		g_rowUse[known->second].used = g_now;
		return known->second;
	}
	uint16_t raw[256] = {};
	if (!ReadPalette(palette, key.tint, shades, raw)) {
		static int logged = 0;
		if (logged++ < 8) LogW("game", "far view: a palette cannot be read (%p)", palette);
		return kWorldPaletteUnreadable;
	}
	uint64_t h = 14695981039346656037ull;
	for (const uint16_t v : raw) h = (h ^ v) * 1099511628211ull;
	int row = -1;
	const auto same = g_rowOf.find(h);
	if (same != g_rowOf.end()) {
		row = same->second;
	}
	else {
		row = FreeRow();
		if (row < 0) return -1;
		g_rowUse[row].hash = h;
		g_rowOf.emplace(h, row);
		WorldPaletteBlob b;
		b.row = row;
		for (int i = 0; i < 256; i++) b.bgra[i] = From555(raw[i]);
		std::lock_guard<std::mutex> lock(g_lock);
		g_paletteBlobs.push_back(b);
	}
	g_rowUse[row].used = g_now;
	g_rows.emplace(key, row);
	return row;
}

void WorldSpritesPreload(const std::vector<WorldSpriteKey> &keys, bool first)
{
	g_preload.insert(first ? g_preload.begin() : g_preload.end(), keys.begin(), keys.end());
}

void WorldSpritesPreloadStep(double ms)
{
	const int room = g_room.load();
	if (g_preload.empty() || !room) return;
	g_now = Tick();
	Drain();
	// The last quarter of the card's room is kept for what is drawn.
	if (g_full || g_stats.pages > room - room / 4) {
		LogW("game", "far view: %zu pictures are not loaded ahead, to leave room on the card (%d of %d pages)", g_preload.size(), g_stats.pages, room);
		g_preload.clear();
		return;
	}
	const int64_t t0 = Now();
	while (!g_preload.empty() && Ms(Now() - t0) < ms && PackedWaiting() < kPackedAhead) {
		const WorldSpriteKey key = g_preload.front();
		g_preload.pop_front();
		if (!key.rle || !key.data) continue;
		const uint32_t id = IdOf(key);
		if (g_cells[id].state == kNone) Ask(id, false);
	}
	if (g_preload.empty()) LogD("game", "far view: every picture met is asked for (%zu cells, %d pages so far)", g_cells.size(), g_stats.pages);
}

void WorldSpritesForget()
{
	if (g_cells.empty() && g_rows.empty()) return;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_epoch++;
		g_urgent.clear();
		g_ahead.clear();
		g_urgentBlobs.clear();
		g_blobs.clear();
		g_done.clear();
		g_paletteBlobs.clear();
		g_packedBytes = g_blobBytes = 0;
		memset(g_generations, 0, sizeof(g_generations));
		g_pagesUsed = 0;
	}
	g_cells = std::vector<Cell>();
	g_ids.clear();
	g_preload.clear();
	g_rows.clear();
	g_rowOf.clear();
	g_rowUse.clear();
	memset(g_pageUsed, 0, sizeof(g_pageUsed));
	memset(g_pageGeneration, 0, sizeof(g_pageGeneration));
	g_full = g_noRoom = false;
	g_stats = WorldSpritesStats();
}

uint64_t WorldSpritesEpoch()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_epoch;
}

WorldSpritesStats WorldSpritesTakeStats()
{
	WorldSpritesStats s = g_stats;
	s.cells = static_cast<int>(g_cells.size());
	s.palettes = static_cast<int>(g_rowUse.size());
	s.toPreload = g_preload.size();
	g_stats = WorldSpritesStats();
	g_stats.pages = s.pages;
	return s;
}

void WorldSpritesSetRoom(int pages)
{
	g_room = std::clamp(pages, 0, kWorldAtlasPages);
}

void WorldSpritesTake(size_t most, WorldSpriteUploads &out)
{
	out.blobs.clear();
	out.palettes.clear();
	{
		std::lock_guard<std::mutex> lock(g_lock);
		out.epoch = g_epoch;
		out.palettes.swap(g_paletteBlobs);
		size_t taken = 0;
		while (taken < most && (!g_urgentBlobs.empty() || !g_blobs.empty())) {
			std::deque<WorldSpriteBlob> &from = g_urgentBlobs.empty() ? g_blobs : g_urgentBlobs;
			WorldSpriteBlob b = std::move(from.front());
			from.pop_front();
			taken += b.texels.size();
			g_blobBytes -= b.texels.size();
			// Its page was emptied after it was placed: another cell may have its place.
			if (b.generation != g_generations[b.cell.page]) Finish(std::move(b));
			else out.blobs.push_back(std::move(b));
		}
		if (!taken) return;
	}
	if (const HANDLE wake = g_wake.load()) SetEvent(wake);
}

void WorldSpritesUploaded(WorldSpriteUploads &done)
{
	if (done.blobs.empty()) return;
	std::lock_guard<std::mutex> lock(g_lock);
	if (done.epoch == g_epoch) {
		for (WorldSpriteBlob &b : done.blobs) Finish(std::move(b));
	}
	done.blobs.clear();
}
