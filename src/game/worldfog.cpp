// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldfog.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamelayout.h"

namespace {
typedef unsigned char(__fastcall *IsExplored_t)(void *exploration, void *edx, unsigned *point, unsigned player);
typedef unsigned(__fastcall *Height_t)(void *map, void *edx, unsigned *position);

// CVXGame +0x44d4: its CVXFog, whose +0xd8 is set while what is not explored is shaded. CVXMap +0xb0: its CVXExploration; +0xb4..+0xc0
// the world's bounds (inclusive).
const ptrdiff_t kGameFog = 0x44d4, kFogExplored = 0xd8;
const ptrdiff_t kMapExploration = 0xb0, kMapBounds = 0xb4;
// CVXExploration, as IsExplored reads it: blocks of 1024 world units with two bits a player (0 nothing explored, 3 all of it; 16 bits a
// block, two blocks a dword) and, for the blocks explored in part, a std::map a player from the block's corner to its CVXGridFine4.
const ptrdiff_t kExplBlocks = 0x28, kExplStride = 0x38, kExplFine = 0x50, kExplFineSize = 0xc;
const int kBlockShift = 10, kBlockAll = 3;
// A node of that map (left, parent, right), its key (two shorts), its grid and whether it is the head.
const ptrdiff_t kNodeParent = 4, kNodeRight = 8, kNodeX = 0xc, kNodeY = 0xe, kNodeGrid = 0x10, kNodeIsHead = 0x15;
// CVXGridFine4: cells of 32 units, 4 bits each, 0 while not explored (GetCellRef 00514a60).
const ptrdiff_t kFineCells = 8, kFineStride = 0x18;
const int kMostBlocks = 1 << 16;
// Cells of at least this many projected pixels, and at most this many on a side.
const int kMinCell = 32, kMaxCols = 512;
const double kBudgetMs = 0.4;
// While the first pass is under way the rows read so far are handed over this often (the rest is black).
const DWORD kFirstPassEveryMs = 250;
// After it, what changed is handed over at most this often: the presenter softens the whole grid each time.
const DWORD kHandEveryMs = 150;
// While the far view is off a pass starts this long after the last one ended (what is explored only grows: a grid that is late shows less).
const DWORD kIdlePassEveryMs = 5000;
// After a fault reading the grid it is not read for this long; the grid read last stays.
const DWORD kFaultPauseMs = 1000;

struct Ground {
	int x = 0, y = 0;
};

struct State {
	void *game = nullptr, *map = nullptr;
	int bounds[4] = {};
	int cols = 0, rows = 0, cell = 1, next = 0;
	std::vector<uint8_t> grid;
	// The ground under the centre of each cell, of the first `placed` rows.
	std::vector<Ground> ground;
	int placed = 0;
	// The local player's grids of the blocks explored in part, again with each step.
	std::vector<const char *> fine;
	int blockCols = 0, blockRows = 0;
	// One cell a row is also asked to the game: once they differ, all of them are.
	bool ask = false;
	unsigned passes = 0;
	bool whole = false, changed = false, off = false;
	DWORD handedAt = 0, passStartedAt = 0, passEndedAt = 0, faultAt = 0;
	bool faulted = false;
	int64_t ticks = 0;
};
State g;
std::shared_ptr<const WorldFogGrid> g_grid;
uint64_t g_serial = 0;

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

struct Viewer {
	void *exploration = nullptr;
	unsigned index = 0;
	bool shaded = false;
	int world[4] = {};
};

// Whether the match shades what the local player has not explored, and what is needed to ask. False on a fault.
bool ReadViewer(void *game, void *map, Viewer &v)
{
	__try {
		const char *fog = Field<const char *>(game, kGameFog);
		const char *player = layout::LocalPlayer(static_cast<const char *>(game));
		v.exploration = Field<void *>(map, kMapExploration);
		v.shaded = fog && player && v.exploration && Field<int>(fog, kFogExplored) != 0;
		if (player) v.index = static_cast<unsigned>((player - layout::PlayerAt(static_cast<const char *>(game), 0)) / static_cast<ptrdiff_t>(layout::kPlayerSize));
		// IsExplored answers yes to any index past the 8 players (a neutral viewer).
		if (v.index > 7) v.shaded = false;
		memcpy(v.world, static_cast<const char *>(map) + kMapBounds, sizeof(v.world));
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The grids of the blocks the player has explored in part, by block.
bool ReadFine(const Viewer &v)
{
	__try {
		const char *head = Field<const char *>(v.exploration, kExplFine + v.index * kExplFineSize);
		const char *node = Field<const char *>(head, 0);
		for (int n = 0; node != head && n < kMostBlocks; n++) {
			const int col = Field<short>(node, kNodeX) >> kBlockShift, row = Field<short>(node, kNodeY) >> kBlockShift;
			if (col >= 0 && row >= 0 && col < g.blockCols && row < g.blockRows) g.fine[static_cast<size_t>(row) * g.blockCols + col] = Field<const char *>(node, kNodeGrid);
			const char *next = Field<const char *>(node, kNodeRight);
			if (!Field<char>(next, kNodeIsHead)) {
				while (!Field<char>(Field<const char *>(next, 0), kNodeIsHead)) next = Field<const char *>(next, 0);
			}
			else {
				for (next = Field<const char *>(node, kNodeParent); !Field<char>(next, kNodeIsHead) && node == Field<const char *>(next, kNodeRight); next = Field<const char *>(next, kNodeParent)) node = next;
			}
			node = next;
		}
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool AskExplored(const Viewer &v, const Ground &at)
{
	unsigned pt[2] = {static_cast<unsigned>(at.x), static_cast<unsigned>(at.y)};
	return reinterpret_cast<IsExplored_t>(addr::kIsExplored)(v.exploration, nullptr, pt, v.index) != 0;
}

// The cells of row `r`. The game's own IsExplored looks for the block among all of the player's with each call: a pass of the grid took
// seconds with it, and the units walked in the black meanwhile.
bool ReadRow(const Viewer &v, int r, uint8_t *out)
{
	__try {
		const Ground *ground = &g.ground[static_cast<size_t>(r) * g.cols];
		if (!g.ask) {
			const unsigned *blocks = Field<const unsigned *>(v.exploration, kExplBlocks);
			const int stride = Field<int>(v.exploration, kExplStride);
			for (int c = 0; c < g.cols; c++) {
				const int x = ground[c].x, y = ground[c].y, col = x >> kBlockShift, row = y >> kBlockShift;
				const unsigned state = blocks[row * stride + (col >> 1)] >> ((col & 1) * 16 + v.index * 2) & 3;
				bool explored = state == kBlockAll;
				const char *fine = state && !explored ? g.fine[static_cast<size_t>(row) * g.blockCols + col] : nullptr;
				if (fine) {
					const int cx = (x & ((1 << kBlockShift) - 1)) >> 5, cy = (y & ((1 << kBlockShift) - 1)) >> 5;
					explored = (Field<const unsigned *>(fine, kFineCells)[cy * Field<int>(fine, kFineStride) + (cx >> 3)] >> ((cx & 7) * 4) & 0xf) != 0;
				}
				out[c] = explored ? 0xff : 0;
			}
			const int some = static_cast<int>((g.passes * 37u + r * 101u) % static_cast<unsigned>(g.cols));
			if (AskExplored(v, ground[some]) == (out[some] != 0)) return true;
			g.ask = true;
			LogW("game", "far view: the explored ground read is not what the game says (row %d, column %d); it is asked for each cell, slower", r, some);
		}
		for (int c = 0; c < g.cols; c++) out[c] = AskExplored(v, ground[c]) ? 0xff : 0;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The ground under each cell's centre of row `r`, found by walking up the relief twice from the flat projection.
bool PlaceRow(void *map, const Viewer &v, int r)
{
	__try {
		Ground *out = &g.ground[static_cast<size_t>(r) * g.cols];
		const float py = g.bounds[1] + (r + 0.5f) * g.cell;
		for (int c = 0; c < g.cols; c++) {
			const float px = g.bounds[0] + (c + 0.5f) * g.cell;
			unsigned pt[2];
			pt[0] = static_cast<unsigned>(std::clamp(static_cast<int>(px), v.world[0], v.world[2]));
			int y = static_cast<int>(py * 256.0f / 181.0f);
			for (int k = 0; k < 2; k++) {
				pt[1] = static_cast<unsigned>(std::clamp(y, v.world[1], v.world[3]));
				const int h = static_cast<int>(reinterpret_cast<Height_t>(addr::kGetHeightAt)(map, nullptr, pt));
				y = static_cast<int>((py + h) * 256.0f / 181.0f);
			}
			out[c].x = static_cast<int>(pt[0]);
			out[c].y = std::clamp(y, v.world[1], v.world[3]);
		}
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void Hand()
{
	std::shared_ptr<WorldFogGrid> grid = std::make_shared<WorldFogGrid>();
	grid->id = ++g_serial;
	grid->cols = g.cols;
	grid->rows = g.rows;
	grid->x0 = static_cast<float>(g.bounds[0]);
	grid->y0 = static_cast<float>(g.bounds[1]);
	grid->cell = static_cast<float>(g.cell);
	grid->explored = g.grid;
	g_grid = std::move(grid);
	g.handedAt = GetTickCount();
	g.changed = false;
}

void Start(void *game, void *map, const int bounds[4])
{
	g = State();
	g.game = game;
	g.map = map;
	memcpy(g.bounds, bounds, sizeof(g.bounds));
	const int w = bounds[2] - bounds[0], h = bounds[3] - bounds[1];
	g.cell = std::max(kMinCell, (std::max(w, h) + kMaxCols - 1) / kMaxCols);
	g.cols = std::max(1, (w + g.cell - 1) / g.cell);
	g.rows = std::max(1, (h + g.cell - 1) / g.cell);
	g.grid.assign(static_cast<size_t>(g.cols) * g.rows, 0);
	g.ground.assign(g.grid.size(), Ground());
	g.passStartedAt = GetTickCount();
	g_grid.reset();
}
}

bool WorldFogShaded()
{
	void *game = *reinterpret_cast<void **>(addr::kGame);
	void *map = *reinterpret_cast<void **>(addr::kMap);
	if (!game || !map) return true;
	Viewer v;
	return !ReadViewer(game, map, v) || v.shaded;
}

void WorldFogStep(const int bounds[4], bool farView)
{
	void *game = *reinterpret_cast<void **>(addr::kGame);
	void *map = *reinterpret_cast<void **>(addr::kMap);
	if (!game || !map || bounds[2] <= bounds[0] || bounds[3] <= bounds[1]) return;
	if (game != g.game || map != g.map || memcmp(bounds, g.bounds, sizeof(g.bounds)) != 0) Start(game, map, bounds);
	Viewer v;
	// A grid that cannot be read now is kept as it was: the presenter draws black where there is none (WorldFogShaded).
	if (!ReadViewer(game, map, v)) return;
	if (!v.shaded) {
		if (!g.off) LogD("game", "far view: what is not explored is not shaded in this match");
		g.off = true;
		g_grid.reset();
		return;
	}
	if (g.off) {
		g.off = false;
		g.next = 0;
		g.whole = false;
		g.passStartedAt = GetTickCount();
	}
	const DWORD now = GetTickCount();
	if (g.faulted && now - g.faultAt < kFaultPauseMs) return;
	g.faulted = false;
	if (g.whole && g.next == 0 && !farView && now - g.passEndedAt < kIdlePassEveryMs) return;
	const int64_t t0 = Now();
	std::vector<uint8_t> row(static_cast<size_t>(g.cols));
	// The game frees these grids as they fill up: they are only good for this step.
	g.blockCols = std::max(0, v.world[2] >> kBlockShift) + 1;
	g.blockRows = std::max(0, v.world[3] >> kBlockShift) + 1;
	g.fine.assign(static_cast<size_t>(g.blockCols) * g.blockRows, nullptr);
	bool read = g.ask || ReadFine(v);
	do {
		if (read && g.next >= g.placed) {
			read = PlaceRow(map, v, g.next);
			if (read) g.placed = g.next + 1;
		}
		if (!read || !ReadRow(v, g.next, row.data())) {
			static int logged = 0;
			if (logged++ < 4) LogW("game", "far view: the explored ground could not be read (row %d of %d)", g.next, g.rows);
			g.faulted = true;
			g.faultAt = now;
			return;
		}
		uint8_t *dst = &g.grid[static_cast<size_t>(g.next) * g.cols];
		if (memcmp(dst, row.data(), row.size()) != 0) {
			memcpy(dst, row.data(), row.size());
			g.changed = true;
		}
		if (++g.next >= g.rows) {
			g.next = 0;
			g.passes++;
			g.ticks += Now() - t0;
			g.passEndedAt = GetTickCount();
			if (!g.whole) {
				g.whole = true;
				LogD("game", "far view: explored ground read whole (%d x %d cells of %d px) in %.1f s, %.1f ms of work", g.cols, g.rows, g.cell,
					(GetTickCount() - g.passStartedAt) / 1000.0, Ms(g.ticks));
			}
			if (!g_grid || (g.changed && GetTickCount() - g.handedAt >= kHandEveryMs)) Hand();
			return;
		}
	} while (Ms(Now() - t0) < kBudgetMs);
	g.ticks += Now() - t0;
	if (!g.whole && (g.changed || !g_grid) && GetTickCount() - g.handedAt >= kFirstPassEveryMs) Hand();
}

std::shared_ptr<const WorldFogGrid> WorldFogExplored()
{
	return g_grid;
}

void WorldFogForget()
{
	if (!g.game && !g_grid) return;
	g = State();
	g_grid.reset();
}
