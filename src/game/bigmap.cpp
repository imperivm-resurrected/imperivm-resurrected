// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/bigmap.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "addr/engine.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/worldzoom.h"

namespace {
typedef unsigned char(__fastcall *IsExplored_t)(void *exploration, void *edx, unsigned *point, unsigned player);
typedef int(__cdecl *MemLock_t)(unsigned handle);
typedef void(__cdecl *MemUnlock_t)(unsigned handle);
typedef void *(__fastcall *ToMap_t)(void *base, void *edx, int *out, int *in);
typedef int(__fastcall *PixelPtr_t)(void *bitmap, void *edx, int x, int y);
typedef int(__fastcall *IsKindOf_t)(void *self, void *edx, const char *name);
typedef int(__fastcall *HasFlags_t)(void *window, void *edx, unsigned mask);
typedef int(__fastcall *Shown_t)(void *zoomMap);
typedef void(__fastcall *CenterOn_t)(void *view, void *edx, int *pos, int *x);
typedef void(__fastcall *FogOverlay_t)(void *self, void *edx, int x0, int y0, int x1, int y1);

CenterOn_t g_origCenterOn = nullptr;
FogOverlay_t g_origFogOverlay = nullptr;
// The game keeps what is explored of each column of its picture in an array of this many.
const int kFogOverlayColumns = 0x800;

bool WindowIsOfKind(char *w, uintptr_t nameAddr)
{
	__try {
		char *obj = w + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(w + 4) + 4);
		const char *cls = *reinterpret_cast<const char *const *>(nameAddr);
		return reinterpret_cast<IsKindOf_t>((*reinterpret_cast<void ***>(obj))[1])(obj, nullptr, cls) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool SameWindow(void *a, void *b)
{
	if (a == b) return true;
	__try {
		char *x = static_cast<char *>(a), *y = static_cast<char *>(b);
		return x == y + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(y + 4) + 4) ||
			y == x + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(x + 4) + 4);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The index of the player among the game's 16, as the exploration reads it.
unsigned IndexOfPlayer(const char *game, const char *player)
{
	return static_cast<unsigned>((player - layout::PlayerAt(game, 0)) / static_cast<ptrdiff_t>(layout::kPlayerSize));
}

void PixelToWorld(void *zoom, int px, int py, int *out)
{
	const int *vbptr = At<const int *>(zoom, 0);
	void *base = static_cast<char *>(zoom) + vbptr[3];
	void **vt = *reinterpret_cast<void ***>(base);
	int in[2] = {px, py};
	out[0] = out[1] = 0;
	reinterpret_cast<ToMap_t>(vt[0x5c / 4])(base, nullptr, out, in);
}

unsigned short *RowPtr(char *bmp, int y)
{
	return reinterpret_cast<unsigned short *>(reinterpret_cast<PixelPtr_t>((*reinterpret_cast<void ***>(bmp))[0x10 / 4])(bmp, nullptr, 0, y));
}

// Runs work with a bitmap of the game locked. A fault inside is caught further up, so the lock is given back in a __finally: the bitmap
// would stay locked for the rest of the game.
template <class Work> void WhileLocked(unsigned handle, const Work &work)
{
	reinterpret_cast<MemLock_t>(addr::kMemLock)(handle);
	__try {
		work();
	}
	__finally {
		reinterpret_cast<MemUnlock_t>(addr::kMemUnlock)(handle);
	}
}

bool FogWideColumns(void *zoom, int x0, int y0, int x1, int y1)
{
	char *dst = At<char *>(zoom, 0x14), *src = At<char *>(zoom, 0x18);
	if (!dst || !src) return false;
	const int w = At<int>(dst, 8), h = At<int>(dst, 0xc);
	if (At<short>(dst, 0x10) != 16 || At<int>(src, 8) != w || At<int>(src, 0xc) != h) return false;
	x1 = std::min(x1, w - 1);
	y0 = std::max(y0, 0);
	y1 = std::min(y1, h - 1);
	if (x0 > x1 || y0 > y1) return true;
	char *game = *reinterpret_cast<char **>(addr::kGame);
	char *map = *reinterpret_cast<char **>(addr::kMap);
	char *player = game ? layout::LocalPlayer(game) : nullptr;
	char *vis = game ? At<char *>(game, 0x44d4) : nullptr;
	void *exploration = map ? At<void *>(map, 0xb0) : nullptr;
	const unsigned playerIndex = player ? IndexOfPlayer(game, player) : 8;
	const bool fogOn = vis && (At<int>(vis, 0xd4) || At<int>(vis, 0xd8)) && exploration && playerIndex <= 7;
	const unsigned short fogColor = At<unsigned short>(zoom, 0x30);
	const int step = 8, gw = (x1 - x0) / step + 1;
	// Only the game thread draws the fog, on every refresh of a wide zoom map: the buffer keeps its memory between them.
	static std::vector<unsigned char> fogged;
	fogged.assign(static_cast<size_t>(gw), 0);
	const auto draw = [&] {
		for (int by = y0; by <= y1; by += step) {
			const int py = std::min(y1, by + step / 2);
			for (int gx = 0; gx < gw; gx++) {
				fogged[gx] = 0;
				if (!fogOn) continue;
				int world[2] = {};
				PixelToWorld(zoom, std::min(x1, x0 + gx * step + step / 2), py, world);
				fogged[gx] = reinterpret_cast<IsExplored_t>(addr::kIsExplored)(exploration, nullptr, reinterpret_cast<unsigned *>(world), playerIndex) == 0;
			}
			for (int y = by; y <= y1 && y < by + step; y++) {
				unsigned short *drow = RowPtr(dst, y);
				const unsigned short *srow = RowPtr(src, y);
				if (!drow || !srow) continue;
				for (int x = x0; x <= x1; x++) drow[x] = fogged[(x - x0) / step] ? fogColor : srow[x];
			}
		}
	};
	const unsigned hd = At<unsigned>(dst, 4), hs = At<unsigned>(src, 4);
	WhileLocked(hd, [&] { WhileLocked(hs, draw); });
	return true;
}

bool SafeFogWideColumns(void *zoom, int x0, int y0, int x1, int y1)
{
	__try {
		return FogWideColumns(zoom, x0, y0, x1, y1);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void __fastcall HookFogOverlay(void *self, void *edx, int x0, int y0, int x1, int y1)
{
	if (x1 < kFogOverlayColumns) {
		g_origFogOverlay(self, edx, x0, y0, x1, y1);
		return;
	}
	if (x0 < kFogOverlayColumns) g_origFogOverlay(self, edx, x0, y0, kFogOverlayColumns - 1, y1);
	const int from = std::max(x0, kFogOverlayColumns);
	const bool ok = SafeFogWideColumns(self, from, y0, x1, y1);
	static bool logged = false, failed = false;
	if (!logged) {
		logged = true;
		LogI("game", "zoom map: %d px wide; the game draws the fog of 2048 columns, the mod draws columns %d to %d", x1 + 1, from, x1);
	}
	if (!ok && !failed) {
		failed = true;
		LogE("game", "zoom map: ERROR drawing the fog of the columns past 2048");
	}
}

void __fastcall NoZoomNotify(void *) {}
void *g_fakeVtable[64];
void *g_fakeZoom[2] = {g_fakeVtable, nullptr};

void __fastcall HookCenterOn(void *view, void *edx, int *pos, int *x)
{
	void **global = reinterpret_cast<void **>(addr::kZoomMapGlobal);
	if (*global) {
		const int to[2] = {pos ? pos[0] : 0, pos ? pos[1] : 0};
		g_origCenterOn(view, edx, pos, x);
		if (pos) WorldZoomNoteCenterOn(to);
		return;
	}
	static bool filled = false;
	if (!filled) {
		for (void *&v : g_fakeVtable) v = reinterpret_cast<void *>(&NoZoomNotify);
		filled = true;
	}
	static int logged = 0;
	if (logged++ < 3) LogD("game", "camera: centering before the zoom map exists (returning to a game in progress); crash avoided");
	*global = g_fakeZoom;
	__try {
		g_origCenterOn(view, edx, pos, x);
	}
	__finally {
		*global = nullptr;
	}
}
}

bool BigMapShown()
{
	__try {
		void *zoomMap = *reinterpret_cast<void **>(addr::kZoomMapGlobal);
		return zoomMap && reinterpret_cast<Shown_t>((*reinterpret_cast<void ***>(zoomMap))[0x34 / 4])(zoomMap) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool GameDialogOpen()
{
	bool menu = false;
	void *modal = nullptr;
	void *notice = *reinterpret_cast<void **>(addr::kPausedMenu);
	__try {
		char *root = *reinterpret_cast<char **>(addr::kUIRoot);
		if (root) {
			modal = *reinterpret_cast<void **>(root + 0x370);
			int guard = 0;
			for (char *w = *reinterpret_cast<char **>(root + 0x20); w && !menu && guard < 64; w = *reinterpret_cast<char **>(w + 0x18), guard++) {
				if (!(WindowIsOfKind(w, addr::kClassNameCVXUIGameMenu) || WindowIsOfKind(w, addr::kClassNameCVXUIOptions) ||
						WindowIsOfKind(w, addr::kClassNameCVXUIConfirm))) {
					continue;
				}
				menu = reinterpret_cast<HasFlags_t>(addr::kWindowHasFlags)(w, nullptr, 2) != 0;
			}
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		menu = false;
	}
	return menu || (modal && !(notice && SameWindow(modal, notice)));
}

void InstallBigMap(bool knownExe)
{
	if (!knownExe) return;
	const bool center = HookFunction(addr::kCenterOn, &HookCenterOn, &g_origCenterOn);
	const bool wide = HookFunction(addr::kZoomFogOverlay, &HookFogOverlay, &g_origFogOverlay);
	LogAt(center ? kLogInfo : kLogError, "game", "camera: CenterOn protection without zoom map %s", center ? "ready" : "NOT available");
	LogAt(wide ? kLogInfo : kLogError, "game", "zoom map: screens wider than 2048 px %s", wide ? "protected" : "NOT protected");
}
