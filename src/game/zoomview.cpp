// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/config.h"
#include "core/log.h"
#include "game/bigmap.h"
#include "game/diplomacyrules.h"
#include "game/formdir.h"
#include "game/gamelayout.h"
#include "game/mapfog.h"
#include "game/povfog.h"
#include "game/quickicons.h"
#include "game/respawnsites.h"
#include "game/supplyroutes.h"
#include "game/zoomheroes.h"
#include "game/zoomview.h"
#include "game/zoomoutlines.h"
#include "game/gamehook.h"
#include "hooks/displaymode.h"

namespace {
typedef void(__fastcall *ZoomDraw_t)(void *self, void *edx, void *surface, int unused);
typedef void(__fastcall *FillRect_t)(void *surface, void *edx, int *rect, unsigned color);
typedef void(__fastcall *Manager_t)(void *manager);
typedef void(__fastcall *ManagerRect_t)(void *manager, void *edx, int *rect);
typedef void(__fastcall *ManagerApply_t)(void *manager, void *edx, int a, int b);
typedef void(__fastcall *ManagerClear_t)(void *manager, void *edx, int a);
typedef void(__fastcall *ManagerAdd_t)(void *manager, void *edx, void *object, int apply);
typedef unsigned(__fastcall *Height_t)(void *map, void *edx, unsigned *position);

ZoomDraw_t g_origDraw = nullptr;
bool g_failed = false;
typedef void(__fastcall *DrawLinks_t)(void *self, void *edx, void *surface);
typedef int *(__fastcall *ObjectPos_t)(void *object, void *edx, int *out);
DrawLinks_t g_origDrawLinks = nullptr;
// The routes are the mod's once they could be read; an error gives the game's dotted lines back.
bool g_routesFailed = false;

struct Geometry {
	bool valid = false;
	DWORD tick = 0;
	int left = 0, top = 0, right = 0, bottom = 0;
	int winX = 0, winY = 0;
};
Geometry g_geo;

struct Drag {
	bool pending = false, dragging = false;
	int startX = 0, startY = 0, curX = 0, curY = 0;
	WPARAM downWp = 0;
	LPARAM downLp = 0;
};
Drag g_drag;
bool g_swallowLeftUp = false, g_swallowRightUp = false;

const DWORD kOpenWindowMs = 250;
const int kDragThreshold = 5;
// A right click on a settlement or a unit shakes a few pixels and must stay its order (a supply route, an attack): only a clear drag
// turns the troops.
const int kTurnThreshold = 24;
const int kMessageLeftDown = 0x111, kMessageLeftDouble = 0x113, kMessageRightDown = 0x121;

bool ExtrasEnabled() { return GetConfig().zoomExtras; }

// Held, a drag selects the troops inside the box; with the other one too, it adds them.
const int kBoxKey = VK_CONTROL, kBoxAddKey = VK_SHIFT;
bool KeyHeld(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

bool ZoomOpen() { return g_geo.valid && GetTickCount() - g_geo.tick < kOpenWindowMs; }

typedef void(__fastcall *ZoomHide_t)(void *self);
ZoomHide_t g_origHide = nullptr;

// A right-button drag on the big map with a hero the player commands selected: the move to where it started, with the troops turned
// towards where it ends, as the game's own drag on the land.
struct Turn {
	bool pending = false, dragging = false;
	int startX = 0, startY = 0, curX = 0, curY = 0;
	WPARAM downWp = 0;
	LPARAM downLp = 0;
};
Turn g_turn;

void ResetDrag()
{
	g_drag = Drag();
	g_turn = Turn();
}

void FillEdge(void *surface, int l, int t, int r, int b, unsigned color)
{
	void **vtable = *reinterpret_cast<void ***>(surface);
	int rect[4] = {l - At<int>(surface, 0x24), t - At<int>(surface, 0x28), r - At<int>(surface, 0x24), b - At<int>(surface, 0x28)};
	reinterpret_cast<FillRect_t>(vtable[0x3c / 4])(surface, nullptr, rect, color);
}

void DrawDragRectangle(void *surface)
{
	if (!g_drag.dragging) return;
	const int l = std::min(g_drag.startX, g_drag.curX), r = std::max(g_drag.startX, g_drag.curX);
	const int t = std::min(g_drag.startY, g_drag.curY), b = std::max(g_drag.startY, g_drag.curY);
	const unsigned kEdge = 0x7fff, kShade = 0x2108;
	FillEdge(surface, l - 1, t - 1, r + 1, t - 1, kShade);
	FillEdge(surface, l - 1, b + 1, r + 1, b + 1, kShade);
	FillEdge(surface, l - 1, t - 1, l - 1, b + 1, kShade);
	FillEdge(surface, r + 1, t - 1, r + 1, b + 1, kShade);
	FillEdge(surface, l, t, r, t, kEdge);
	FillEdge(surface, l, b, r, b, kEdge);
	FillEdge(surface, l, t, l, b, kEdge);
	FillEdge(surface, r, t, r, b, kEdge);
}

void CaptureGeometry(void *self, void *surface)
{
	const bool wasClosed = !ZoomOpen();
	char *base = static_cast<char *>(self);
	Geometry g;
	g.left = *reinterpret_cast<int *>(base - 0x98);
	g.top = *reinterpret_cast<int *>(base - 0x94);
	g.right = *reinterpret_cast<int *>(base - 0x90);
	g.bottom = *reinterpret_cast<int *>(base - 0x8c);
	const int *virtualBase = *reinterpret_cast<int **>(base - 0x9c);
	g.winX = *reinterpret_cast<short *>(base + virtualBase[2] - 0x8c);
	g.winY = *reinterpret_cast<short *>(base + virtualBase[2] - 0x8a);
	g.valid = true;
	g.tick = GetTickCount();
	g_geo = g;
	static int logged = 0;
	if (wasClosed && logged++ < 6) {
		LogD("game", "zoom map open: bitmap %d,%d to %d,%d, window %d,%d, surface offset %d,%d clip %d,%d to %d,%d", g.left, g.top, g.right, g.bottom, g.winX, g.winY,
			At<int>(surface, 0x24), At<int>(surface, 0x28), At<int>(surface, 4), At<int>(surface, 8), At<int>(surface, 0xc), At<int>(surface, 0x10));
	}
}

void PreviewBox(int x0, int y0, int x1, int y1, bool force);

std::vector<ZoomRoute> g_routes;
// The mouse over the game's window, in its client coordinates (those of the big map's picture).
int g_mouseX = 0, g_mouseY = 0;

// A map object's position in the world: its slot 0x3c, as the game's own route drawing asks it, called only when its table and the
// function are the game's.
bool ObjectPosition(char *object, int &x, int &y)
{
	const uintptr_t vtable = *reinterpret_cast<uintptr_t *>(object);
	if (vtable < addr::kGameRdataBegin || vtable >= addr::kGameRdataEnd) return false;
	const uintptr_t fn = reinterpret_cast<uintptr_t *>(vtable)[0x3c / 4];
	if (fn < addr::kGameTextBegin || fn >= addr::kGameTextEnd) return false;
	int out[4] = {};
	const int *p = reinterpret_cast<ObjectPos_t>(fn)(object, nullptr, out);
	if (!p) return false;
	x = p[0];
	y = p[1];
	return true;
}

bool ProjectedToPicture(int x, int y, int w, int h, int &screenX, int &screenY)
{
	int pixel[2] = {};
	return ZoomProjectedToPixel(x, y, pixel) &&
		RespawnProjectAxis(pixel[0], 0, w - 1, g_geo.left, g_geo.right, screenX) &&
		RespawnProjectAxis(pixel[1], 0, h - 1, g_geo.top, g_geo.bottom, screenY);
}

// A world point on the picture of the big map, as the respawn timers are placed.
bool WorldToPicture(void *map, int wx, int wy, int w, int h, float &x, float &y)
{
	unsigned position[] = {static_cast<unsigned>(wx), static_cast<unsigned>(wy)};
	const unsigned height = reinterpret_cast<Height_t>(addr::kGetHeightAt)(map, nullptr, position);
	const int projectedY = ((wy * 0xb5) >> 8) - static_cast<int>(height);
	int px = 0, py = 0;
	if (!ProjectedToPicture(wx, projectedY, w, h, px, py)) return false;
	x = static_cast<float>(px);
	y = static_cast<float>(py);
	return true;
}

// The settlements that supply another, as CVXZoomMap::DrawLinkArrows (006124f0) finds them: the sender's owner shares its control with
// this player, the sender's supply (+0x5c) names an entry (+0x38) whose settlement (+0xc) is another one, still standing (+0x8c, its
// building), whose owner the sender has a ceasefire with.
void CollectRoutes()
{
	g_routes.clear();
	if (g_routesFailed || GameDialogOpen()) return;
	char *map = *reinterpret_cast<char **>(addr::kMap);
	char *game = *reinterpret_cast<char **>(addr::kGame);
	int w = 0, h = 0;
	if (!map || !game || !ZoomBitmapSize(&w, &h)) return;
	char *local = layout::LocalPlayer(game);
	if (!local) return;
	const int viewer = Field<int>(local, layout::kPlayerId);
	if (viewer < 0 || viewer >= layout::kPlayerCount) return;
	char **table = reinterpret_cast<char **>(addr::kHandleTable);
	auto handle = [table](char *object, size_t offset) { return table[*reinterpret_cast<unsigned short *>(object + offset)]; };
	char **it = *reinterpret_cast<char ***>(map + 0x4c), **end = *reinterpret_cast<char ***>(map + 0x50);
	for (int n = 0; it && it != end && n < 1024; ++it, ++n) {
		char *from = *it;
		if (!from) continue;
		char *owner = *reinterpret_cast<char **>(from + 0x90);
		if (!owner || !(Field<unsigned>(owner, layout::kPlayerDiplomacy + viewer * 4) & diplomacy::kControl)) continue;
		char *building = handle(from, 0x8c), *supply = handle(from, 0x5c);
		if (!building || !supply) continue;
		char *entry = handle(supply, 0x38);
		char *to = entry ? handle(entry, 0xc) : nullptr;
		if (!to || to == from) continue;
		char *toBuilding = handle(to, 0x8c), *toOwner = *reinterpret_cast<char **>(to + 0x90);
		if (!toBuilding || !toOwner) continue;
		const int toId = Field<int>(toOwner, layout::kPlayerId);
		if (toId < 0 || toId >= layout::kPlayerCount || !(Field<unsigned>(owner, layout::kPlayerDiplomacy + toId * 4) & diplomacy::kCeasefire)) continue;
		int ax = 0, ay = 0, bx = 0, by = 0;
		if (!ObjectPosition(building, ax, ay) || !ObjectPosition(toBuilding, bx, by)) continue;
		ZoomRoute r;
		if (!WorldToPicture(map, ax, ay, w, h, r.ax, r.ay) || !WorldToPicture(map, bx, by, w, h, r.bx, r.by)) continue;
		r.rgb = Rgb555ToRgb(Field<unsigned>(owner, layout::kPlayerColor) & 0x7fff);
		r.flows = SupplyIsFlowing(supply);
		g_routes.push_back(r);
	}
}

typedef void *(__cdecl *LockedPtr_t)(unsigned handle);
typedef unsigned char *(__fastcall *PixelPtr_t)(void *bitmap, void *edx, int x, int y);
typedef void *(__fastcall *ClassEntity_t)(void *cls, void *edx);
typedef void *(__fastcall *MiniMapCacheCtor_t)(void *cache, void *edx, int zoom);
typedef void *(__fastcall *EntityBitmap_t)(void *cache, void *edx, void *entity);

// The shape of a place's picture on the big map (its alpha, 0 to 1), as the game reduced it for the zoom it is read at.
struct Silhouette {
	int w = 0, h = 0, zoom = 0;
	std::vector<float> a;
};
std::map<void *, Silhouette> g_silhouettes;
// One cache of the game's per zoom: it keeps the pictures it loads, for as long as the game runs.
alignas(8) unsigned char g_entityCaches[3][0x90];
bool g_entityCacheMade[3] = {};

const Silhouette *SilhouetteOf(void *cls, int zoom)
{
	auto found = g_silhouettes.find(cls);
	if (found != g_silhouettes.end() && found->second.zoom == zoom) return found->second.w ? &found->second : nullptr;
	Silhouette &s = g_silhouettes[cls];
	s = Silhouette();
	s.zoom = zoom;
	const int slot = zoom == 8 ? 0 : zoom == 16 ? 1 : 2;
	void *cache = g_entityCaches[slot];
	if (!g_entityCacheMade[slot]) {
		reinterpret_cast<MiniMapCacheCtor_t>(addr::kMiniMapCacheCtor)(cache, nullptr, zoom);
		g_entityCacheMade[slot] = true;
	}
	void *entity = reinterpret_cast<ClassEntity_t>(addr::kScriptClassGetEntity)(cls, nullptr);
	void *bmp = entity ? reinterpret_cast<EntityBitmap_t>(addr::kMiniMapEntityBitmap)(cache, nullptr, entity) : nullptr;
	if (!bmp || At<short>(bmp, 0x10) != 32) return nullptr;
	const int w = At<int>(bmp, 8), h = At<int>(bmp, 0xc);
	if (w <= 0 || h <= 0 || w > 256 || h > 256 || !reinterpret_cast<LockedPtr_t>(addr::kMemLockedPtr)(At<unsigned>(bmp, 4))) return nullptr;
	std::vector<float> a(static_cast<size_t>(w) * h, 0.0f);
	for (int y = 0; y < h; y++) {
		const unsigned char *row = reinterpret_cast<PixelPtr_t>((*reinterpret_cast<void ***>(bmp))[0x10 / 4])(bmp, nullptr, 0, y);
		if (!row) return nullptr;
		for (int x = 0; x < w; x++) a[static_cast<size_t>(y) * w + x] = row[x * 4 + 3] / 255.0f;
	}
	s.a = std::move(a);
	s.w = w;
	s.h = h;
	return &s;
}

// The screen's pixels per pixel of the game's view on the big map, taken when it is drawn (0 while unknown): across, and down. The
// big map squashes the view's height (its projected y) more than its width, so a building's picture is lower there than wide.
float g_perWorld = 0, g_perProjectedY = 0;

void MeasureScale()
{
	g_perWorld = 0;
	char *map = *reinterpret_cast<char **>(addr::kMap);
	int w = 0, h = 0;
	if (!map || !g_geo.valid || !ZoomBitmapSize(&w, &h)) return;
	// CVXMap +0xb4..+0xc0: the world's rectangle.
	const int l = At<int>(map, 0xb4), top = At<int>(map, 0xb8), r = At<int>(map, 0xbc), b = At<int>(map, 0xc0);
	if (r - l < 64 || b - top < 64) return;
	const int y = (top + b) / 2, x0 = l + (r - l) / 4, x1 = r - (r - l) / 4;
	float ax = 0, ay = 0, bx = 0, by = 0;
	if (!WorldToPicture(map, x0, y, w, h, ax, ay) || !WorldToPicture(map, x1, y, w, h, bx, by)) return;
	g_perWorld = std::max(0.0f, (bx - ax) / static_cast<float>(x1 - x0));
	int pa[2] = {}, pb[2] = {};
	const int ya = ((top + (b - top) / 4) * 0xb5) >> 8, yb = ((b - (b - top) / 4) * 0xb5) >> 8, xm = (l + r) / 2;
	int sa = 0, sb = 0;
	if (!ZoomProjectedToPixel(xm, ya, pa) || !ZoomProjectedToPixel(xm, yb, pb) || !RespawnProjectAxis(pa[1], 0, h - 1, g_geo.top, g_geo.bottom, sa) ||
		!RespawnProjectAxis(pb[1], 0, h - 1, g_geo.top, g_geo.bottom, sb) || yb <= ya) {
		g_perWorld = 0;
		return;
	}
	g_perProjectedY = static_cast<float>(sb - sa) / static_cast<float>(yb - ya);
}

// The game's dotted line gives way to the mod's arc while it can read the routes.
void __fastcall HookDrawLinks(void *self, void *edx, void *surface)
{
	if (g_failed || g_routesFailed) g_origDrawLinks(self, edx, surface);
}

// The times of the respawn timers over their sites on the last picture of the big map, in its screen coordinates; the overlay writes
// them, and nothing else marks the site.
std::vector<ZoomMapTimer> g_timers;

void DrawRespawnTimers()
{
	g_timers.clear();
	const std::vector<RespawnMark> &marks = RespawnMarks();
	if (marks.empty() || GameDialogOpen()) return;
	void *map = *reinterpret_cast<void **>(addr::kMap);
	int w = 0, h = 0;
	if (!map || !ZoomBitmapSize(&w, &h)) return;
	const int radius = std::clamp((g_geo.bottom - g_geo.top) / 64, 11, 22);
	const unsigned clock = RespawnClock();
	for (const RespawnMark &mark : marks) {
		unsigned position[] = {static_cast<unsigned>(mark.x), static_cast<unsigned>(mark.y)};
		const unsigned height = reinterpret_cast<Height_t>(addr::kGetHeightAt)(map, nullptr, position);
		// The isometric projection the big map's bitmap is drawn with: y squashed to 0xb5/256, minus the terrain's height.
		const int projectedY = ((mark.y * 0xb5) >> 8) - static_cast<int>(height);
		int pixel[2] = {};
		if (!ZoomProjectedToPixel(mark.x, projectedY, pixel)) continue;
		int x = 0, y = 0;
		if (!RespawnProjectAxis(pixel[0], 0, w - 1, g_geo.left, g_geo.right, x) || !RespawnProjectAxis(pixel[1], 0, h - 1, g_geo.top, g_geo.bottom, y)) continue;
		const unsigned left = mark.stocked ? 0 : RespawnSecondsUntil(mark.due, clock);
		if (!left) continue;
		ZoomMapTimer t;
		t.x = x;
		t.y = y - radius - 4 >= g_geo.top + 30 ? y - radius - 4 : y + radius + 32;
		t.seconds = left;
		t.approximate = mark.approximate;
		g_timers.push_back(t);
	}
}

void __fastcall HookZoomDraw(void *self, void *edx, void *surface, int unused)
{
	// OnDraw is a method of the window base, at +0x9c in CVXZoomMap.
	ZoomFogBeforeDraw(static_cast<char *>(self) - 0x9c);
	WithPovFog([&] { g_origDraw(self, edx, surface, unused); });
	if (g_failed) return;
	__try {
		// The chat's map ping reads the geometry too, so it is kept with the extras turned off.
		CaptureGeometry(self, surface);
		MeasureScale();
		DrawRespawnTimers();
		__try {
			WithPovFog([] { CollectRoutes(); });
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			g_routes.clear();
			g_routesFailed = true;
			LogE("game", "zoom map: ERROR reading the supply routes; the game draws them again");
		}
		if (!ExtrasEnabled()) return;
		QuickIconsDraw(surface, g_geo.winX, g_geo.winY);
		if (g_drag.dragging) PreviewBox(g_drag.startX, g_drag.startY, g_drag.curX, g_drag.curY, false);
		DrawDragRectangle(surface);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_failed = true;
		LogE("game", "zoom map: ERROR drawing the extras, disabled");
	}
}

bool ToWorld(int x, int y, int *world)
{
	int width = 0, height = 0;
	if (!ZoomBitmapSize(&width, &height)) return false;
	const int spanX = std::max(1, g_geo.right - g_geo.left), spanY = std::max(1, g_geo.bottom - g_geo.top);
	const int px = std::max(0, std::min(width - 1, (x - g_geo.left) * (width - 1) / spanX));
	const int py = std::max(0, std::min(height - 1, (y - g_geo.top) * (height - 1) / spanY));
	return ZoomPixelToWorld(px, py, world);
}

void *Manager() { return *reinterpret_cast<void **>(addr::kSelectionManager); }

bool ProjectedRect(int x0, int y0, int x1, int y1, int *rect)
{
	int a[2] = {}, b[2] = {};
	if (!ToWorld(x0, y0, a) || !ToWorld(x1, y1, b)) return false;
	void *map = *reinterpret_cast<void **>(addr::kMap);
	if (!map) return false;
	int px[2], py[2];
	const int *points[2] = {a, b};
	for (int i = 0; i < 2; i++) {
		unsigned position[2] = {static_cast<unsigned>(points[i][0]), static_cast<unsigned>(points[i][1])};
		const unsigned height = reinterpret_cast<Height_t>(addr::kGetHeightAt)(map, nullptr, position);
		px[i] = points[i][0];
		py[i] = ((points[i][1] * 0xb5) >> 8) - static_cast<int>(height);
	}
	rect[0] = std::min(px[0], px[1]);
	rect[1] = std::min(py[0], py[1]);
	rect[2] = std::max(px[0], px[1]);
	rect[3] = std::max(py[0], py[1]);
	return true;
}

bool g_boxOpen = false;
DWORD g_lastPreview = 0;

void BeginBox(bool add)
{
	void *manager = Manager();
	if (!manager) return;
	if (!add) reinterpret_cast<ManagerClear_t>(addr::kClearSelection)(manager, nullptr, 1);
	reinterpret_cast<Manager_t>(addr::kBeginBoxSelect)(manager);
	g_boxOpen = true;
	g_lastPreview = 0;
}

void PreviewBox(int x0, int y0, int x1, int y1, bool force)
{
	void *manager = Manager();
	const DWORD now = GetTickCount();
	if (!manager || !g_boxOpen || (!force && now - g_lastPreview < 30)) return;
	g_lastPreview = now;
	int rect[4];
	if (!ProjectedRect(x0, y0, x1, y1, rect)) return;
	reinterpret_cast<ManagerRect_t>(addr::kBoxSelect)(manager, nullptr, rect);
	reinterpret_cast<ManagerApply_t>(addr::kApplySelection)(manager, nullptr, 1, 0);
}

void EndBox()
{
	void *manager = Manager();
	if (!manager || !g_boxOpen) return;
	g_boxOpen = false;
	reinterpret_cast<Manager_t>(addr::kEndBoxSelect)(manager);
	reinterpret_cast<Manager_t>(addr::kCommitPendingSelection)(manager);
	reinterpret_cast<ManagerApply_t>(addr::kApplySelection)(manager, nullptr, 1, 0);
}

void __fastcall HookZoomHide(void *self)
{
	if (!g_failed) {
		g_geo.valid = false;
		__try {
			if (g_boxOpen) EndBox();
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			g_boxOpen = false;
		}
		ResetDrag();
		g_swallowLeftUp = g_swallowRightUp = false;
	}
	g_origHide(self);
}

bool InsideBitmap(int x, int y) { return x >= g_geo.left && x <= g_geo.right && y >= g_geo.top && y <= g_geo.bottom; }
}

bool ZoomViewHandleMouse(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEWHEEL) {
		g_mouseX = static_cast<short>(LOWORD(lp));
		g_mouseY = static_cast<short>(HIWORD(lp));
	}
	if (g_failed) return false;
	if (!ZoomOpen() || !ExtrasEnabled()) {
		if (g_boxOpen) EndBox();
		if (g_drag.pending || g_drag.dragging || g_turn.pending) ResetDrag();
		g_swallowLeftUp = g_swallowRightUp = false;
		return false;
	}
	if (GameDialogOpen()) {
		if (g_boxOpen) EndBox();
		ResetDrag();
		g_swallowLeftUp = g_swallowRightUp = false;
		return false;
	}
	const int x = static_cast<short>(LOWORD(lp)), y = static_cast<short>(HIWORD(lp));
	const int viewX = x - g_geo.winX, viewY = y - g_geo.winY;
	switch (msg) {
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK: {
		ResetDrag();
		if (QuickIconsHit(viewX, viewY)) {
			QuickIconsMouse(msg == WM_LBUTTONDOWN ? kMessageLeftDown : kMessageLeftDouble, viewX, viewY);
			g_swallowLeftUp = true;
			return true;
		}
		const bool boxKey = KeyHeld(kBoxKey);
		// A click on a hero's figure selects it as the game's click on a building of the map does (OnMapClick 005e8d10): the selection
		// cleared, the object added, whoever owns it. A double click goes to the game.
		char *hero = nullptr;
		void *manager = Manager();
		if (msg == WM_LBUTTONDOWN && !boxKey && manager && InsideBitmap(x, y) && (hero = ZoomHeroesAt(x, y)) != nullptr) {
			reinterpret_cast<ManagerClear_t>(addr::kClearSelection)(manager, nullptr, 1);
			reinterpret_cast<ManagerAdd_t>(addr::kAddToSelection)(manager, nullptr, hero, 1);
			reinterpret_cast<ManagerApply_t>(addr::kApplySelection)(manager, nullptr, 1, 0);
			g_swallowLeftUp = true;
			return true;
		}
		if (msg == WM_LBUTTONDOWN && boxKey && InsideBitmap(x, y)) {
			g_drag.pending = true;
			g_drag.startX = g_drag.curX = x;
			g_drag.startY = g_drag.curY = y;
			g_drag.downWp = wp;
			g_drag.downLp = lp;
			return true;
		}
		return false;
	}
	case WM_RBUTTONDOWN:
		if (QuickIconsHit(viewX, viewY)) {
			QuickIconsMouse(kMessageRightDown, viewX, viewY);
			g_swallowRightUp = true;
			return true;
		}
		// On a hero the selection does not hold: the game's order on it, attack for an enemy.
		if (InsideBitmap(x, y) && ZoomHeroesOrderAt(x, y)) {
			g_swallowRightUp = true;
			return true;
		}
		// Held until it is known whether it drags: the game gives the move on the press.
		if (InsideBitmap(x, y) && FormDirCanTurn()) {
			g_turn = Turn();
			g_turn.pending = true;
			g_turn.startX = g_turn.curX = x;
			g_turn.startY = g_turn.curY = y;
			g_turn.downWp = wp;
			g_turn.downLp = lp;
			return true;
		}
		return false;
	case WM_MOUSEMOVE:
		if (g_turn.pending) {
			g_turn.curX = x;
			g_turn.curY = y;
			if (!g_turn.dragging && (std::abs(x - g_turn.startX) >= kTurnThreshold || std::abs(y - g_turn.startY) >= kTurnThreshold)) g_turn.dragging = true;
		}
		if (g_drag.pending) {
			g_drag.curX = x;
			g_drag.curY = y;
			if (!g_drag.dragging && (std::abs(x - g_drag.startX) >= kDragThreshold || std::abs(y - g_drag.startY) >= kDragThreshold)) {
				g_drag.dragging = true;
				BeginBox(KeyHeld(kBoxAddKey));
			}
			if (g_drag.dragging) PreviewBox(g_drag.startX, g_drag.startY, x, y, false);
		}
		return false;
	case WM_LBUTTONUP:
		if (g_swallowLeftUp) {
			g_swallowLeftUp = false;
			return true;
		}
		if (g_drag.pending) {
			const Drag drag = g_drag;
			ResetDrag();
			if (drag.dragging) {
				PreviewBox(drag.startX, drag.startY, x, y, true);
				EndBox();
				return true;
			}
			// Held for a click without a drag: the game's.
			DisplayForwardMessage(hwnd, WM_LBUTTONDOWN, drag.downWp, drag.downLp);
		}
		return false;
	case WM_RBUTTONUP:
		if (g_swallowRightUp) {
			g_swallowRightUp = false;
			return true;
		}
		if (g_turn.pending) {
			const Turn turn = g_turn;
			g_turn = Turn();
			int a[2] = {}, b[2] = {};
			// A drag gives the turn and the move as the game's on the land; a click goes to the game as it came.
			if (turn.dragging && ToWorld(turn.startX, turn.startY, a) && ToWorld(x, y, b) && (b[0] != a[0] || b[1] != a[1]) &&
				FormDirDragEnd(b[0] - a[0], b[1] - a[1], a, !(GetKeyState(VK_SHIFT) & 0x8000)))
				return true;
			DisplayForwardMessage(hwnd, WM_RBUTTONDOWN, turn.downWp, turn.downLp);
		}
		return false;
	default:
		return false;
	}
}

bool ZoomViewTurnArrow(int *ax, int *ay, int *bx, int *by)
{
	// A release outside the window never comes: the drag ends when the button has been up a while.
	static DWORD releasedAt = 0;
	if (g_turn.pending && !(GetAsyncKeyState(VK_RBUTTON) & 0x8000)) {
		const DWORD now = GetTickCount();
		if (!releasedAt) releasedAt = now;
		if (now - releasedAt >= 250) {
			releasedAt = 0;
			g_turn = Turn();
		}
	} else {
		releasedAt = 0;
	}
	if (g_failed || !ZoomOpen() || !g_turn.dragging) return false;
	*ax = g_turn.startX;
	*ay = g_turn.startY;
	*bx = g_turn.curX;
	*by = g_turn.curY;
	return true;
}

void ZoomViewMouse(int *x, int *y)
{
	*x = g_mouseX;
	*y = g_mouseY;
}

std::vector<ZoomMapTimer> ZoomViewTimers()
{
	if (g_failed || !ZoomOpen()) return {};
	return g_timers;
}

// The cave under the mouse and the one it leads to, as an arrow from the one pointed at. Read each time the picture goes to the screen:
// the game repaints only the caves' icons when the mouse lights them, not the whole big map.
void AddCaveLinks(std::vector<ZoomRoute> &routes)
{
	char *map = *reinterpret_cast<char **>(addr::kMap);
	int w = 0, h = 0;
	if (!map || GameDialogOpen() || !ZoomBitmapSize(&w, &h)) return;
	char **table = reinterpret_cast<char **>(addr::kHandleTable);
	auto handle = [table](void *object, size_t offset) { return table[*reinterpret_cast<unsigned short *>(static_cast<char *>(object) + offset)]; };
	std::vector<std::pair<void *, void *>> drawn;
	std::vector<float> shape;
	for (const ZoomCave &cave : ZoomOutlinesCaves()) {
		bool known = false;
		for (const auto &d : drawn) known = known || (d.first == cave.pair && d.second == cave.settlement);
		if (known) continue;
		char *a = handle(cave.settlement, 0x8c), *b = handle(cave.pair, 0x8c);
		int ax = 0, ay = 0, bx = 0, by = 0;
		if (!a || !b || !ObjectPosition(a, ax, ay) || !ObjectPosition(b, bx, by)) continue;
		ZoomRoute r;
		if (!WorldToPicture(map, ax, ay, w, h, r.ax, r.ay) || !WorldToPicture(map, bx, by, w, h, r.bx, r.by)) continue;
		// Under the mouse: within the cave's picture on the big map, as its outline is drawn round it.
		bool pointed = cave.lit;
		if (!pointed) {
			int sw = 0, sh = 0;
			const bool sized = ZoomViewSilhouette(*reinterpret_cast<void **>(a + 0x3c), shape, sw, sh);
			const float halfW = sized ? std::max(10.0f, sw / 2.0f) : 16.0f, halfH = sized ? std::max(8.0f, sh / 2.0f) : 12.0f;
			pointed = std::fabs(g_mouseX - r.ax) <= halfW && std::fabs(g_mouseY - r.ay) <= halfH;
		}
		if (!pointed) continue;
		drawn.push_back({cave.settlement, cave.pair});
		r.rgb = 0xe8dcc0;
		r.twoWay = true;
		routes.push_back(r);
	}
}

void AddCaveLinksGuarded(std::vector<ZoomRoute> *routes)
{
	__try {
		AddCaveLinks(*routes);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
	}
}

bool ZoomViewOpen() { return !g_failed && g_geo.valid && (ZoomOpen() || BigMapShown()); }
bool ZoomViewAcceptsMouse() { return ZoomViewOpen() && !GameDialogOpen(); }

std::vector<ZoomRoute> ZoomViewRoutes()
{
	if (g_failed || g_routesFailed || !g_geo.valid || !(ZoomOpen() || BigMapShown())) return {};
	std::vector<ZoomRoute> routes;
	if (!SupplyRoutesHidden()) routes = g_routes;
	AddCaveLinksGuarded(&routes);
	return routes;
}

std::vector<RouteDot> ZoomViewUnitDots()
{
	// CVXVisibleMgr: the map, projected (inclusive).
	const ptrdiff_t kMapBounds = 0x628;
	const std::shared_ptr<const std::vector<UnitRoute>> routes = ClassicRoutes();
	if (!routes || !ZoomViewOpen() || GameDialogOpen()) return {};
	int width = 0, height = 0;
	const char *visible = *reinterpret_cast<const char **>(addr::kVisibleMgr);
	if (!visible || !ZoomBitmapSize(&width, &height)) return {};
	// From two places far apart: a point alone falls on a whole pixel, and the dots would not be in a line.
	const int *b = reinterpret_cast<const int *>(visible + kMapBounds);
	const int ax = b[0] + (b[2] - b[0]) / 8, ay = b[1] + (b[3] - b[1]) / 8, bx = b[2] - (b[2] - b[0]) / 8, by = b[3] - (b[3] - b[1]) / 8;
	int pax = 0, pay = 0, pbx = 0, pby = 0;
	if (bx <= ax || by <= ay || !ProjectedToPicture(ax, ay, width, height, pax, pay) || !ProjectedToPicture(bx, by, width, height, pbx, pby)) return {};
	RouteDotView view;
	view.scaleX = static_cast<float>(pbx - pax) / (bx - ax);
	view.scaleY = static_cast<float>(pby - pay) / (by - ay);
	view.left = pax - ax * view.scaleX;
	view.top = pay - ay * view.scaleY;
	view.endsOnly = GetConfig().unitRoutes == kUnitRoutesEnds;
	std::vector<RouteDot> dots = LayRouteDots(*routes, view);
	dots.erase(std::remove_if(dots.begin(), dots.end(), [](const RouteDot &d) {
		return d.x < g_geo.left || d.y < g_geo.top || d.x > g_geo.right || d.y > g_geo.bottom;
	}), dots.end());
	return dots;
}

namespace {
// The colour (r, g, b, 0 to 255) over a pixel.
void Blend(uint32_t &d, float r, float g, float b, float alpha)
{
	const auto part = [&](int shift, float to) {
		const float was = static_cast<float>(d >> shift & 0xff);
		return static_cast<uint32_t>(std::clamp(static_cast<int>(was + (to - was) * alpha + 0.5f), 0, 255)) << shift;
	};
	d = 0xff000000u | part(16, r) | part(8, g) | part(0, b);
}

// Each pixel within `reach` of (cx, cy), with where its centre is from there.
template <class Work> void Around(uint32_t *buf, int w, int h, float cx, float cy, float reach, const Work &work)
{
	const int x0 = std::max(0, static_cast<int>(std::floor(cx - reach))), x1 = std::min(w - 1, static_cast<int>(std::ceil(cx + reach)));
	const int y0 = std::max(0, static_cast<int>(std::floor(cy - reach))), y1 = std::min(h - 1, static_cast<int>(std::ceil(cy + reach)));
	for (int y = y0; y <= y1; ++y) {
		for (int x = x0; x <= x1; ++x) work(buf[static_cast<size_t>(y) * w + x], x + 0.5f - cx, y + 0.5f - cy);
	}
}

float Cover(float inside) { return std::clamp(inside + 0.5f, 0.0f, 1.0f); }

// A slim head whose point is at (0, 0), `back` before it and `off` to a side.
float HeadCover(float back, float off, float grow)
{
	const float l = 12 + 1.6f * grow, half = 5 + grow, x = back + grow;
	return Cover(std::min(l - x, (x * half - std::fabs(off) * l) / std::hypot(l, half)));
}
}

void ZoomViewDrawUnitDots(uint32_t *buf, int w, int h, const std::vector<RouteDot> &dots)
{
	if (!buf || w <= 0 || h <= 0) return;
	const float rim = RouteDotRim(RouteDotView());
	for (const RouteDot &d : dots) {
		Around(buf, w, h, d.x, d.y, RouteDotReach(d, rim), [&](uint32_t &pixel, float x, float y) {
			float body = 0, dark = 0;
			RouteDotCover(d, rim, x, y, body, dark);
			if (dark > 0) Blend(pixel, 0, 0, 0, dark / std::max(0.001f, 1 - body));
			if (body > 0) Blend(pixel, kRouteDotRgb >> 16 & 0xff, kRouteDotRgb >> 8 & 0xff, kRouteDotRgb & 0xff, body);
		});
	}
}

void ZoomViewDrawRoutes(uint32_t *buf, int w, int h, const std::vector<ZoomRoute> &routes, unsigned nowMs)
{
	if (!buf || w <= 0 || h <= 0) return;
	// Clear of the settlement's ring the game draws. The rest is as app/shaders/route.hlsl: still dots in the owner's colour with a dark
	// rim, a light that flows through them, from a dot to the next in 0.6 s, and the head.
	const float kRing = std::max(9.0f, h / 70.0f), kGap = 14, kPhase = (nowMs % 2400) / 2400.0f;
	for (const ZoomRoute &r : routes) {
		const float dx = r.bx - r.ax, dy = r.by - r.ay, len = std::sqrt(dx * dx + dy * dy);
		if (len < 2 * kRing + 12) continue;
		const float ux = dx / len, uy = dy / len;
		// Nothing sent: nearly grey, a bit fainter and still.
		const float shown = r.flows ? 1.0f : 0.8f;
		const auto part = [&](int shift) {
			const float c = static_cast<float>(r.rgb >> shift & 0xff);
			return r.flows ? c : c + (175 - c) * 0.75f;
		};
		const float red = part(16), green = part(8), blue = part(0);
		// Lighter, for a darker dot is lost on the land; only what is nearly white goes darker.
		const bool white = std::min({red, green, blue}) > 0.6f * 255;
		const auto lit = [white](float c, float by) { return c + (white ? -c * 0.5f : (255 - c) * 0.65f) * by; };
		const float tip = len - kRing, start = r.twoWay ? kRing + 17 : kRing;
		const int last = static_cast<int>(std::floor((tip - 17 - start) / kGap));
		const float slack = r.twoWay && last >= 0 ? (tip - 17 - start - last * kGap) / 2 : 0;
		for (int n = 0; n <= last; n++) {
			const float at = start + slack + n * kGap, wave = r.twoWay || !r.flows ? 0 : 0.5f + 0.5f * std::cos(6.2831853f * (n / 4.0f - kPhase));
			const float by = wave * wave * wave;
			Around(buf, w, h, r.ax + ux * at, r.ay + uy * at, 5, [&](uint32_t &pixel, float x, float y) {
				const float apart = std::hypot(x, y), rim = 0.6f * shown * Cover(3.8f - apart), body = shown * Cover(2.6f - apart);
				if (rim > 0) Blend(pixel, 0, 0, 0, rim);
				if (body <= 0) return;
				Blend(pixel, lit(red, by), lit(green, by), lit(blue, by), body);
			});
		}
		const auto head = [&](float at, float way) {
			Around(buf, w, h, r.ax + ux * at, r.ay + uy * at, 17, [&](uint32_t &pixel, float x, float y) {
				const float back = -way * (x * ux + y * uy), off = y * ux - x * uy, rim = 0.6f * shown * HeadCover(back, off, 1.2f), body = shown * HeadCover(back, off, 0);
				if (rim > 0) Blend(pixel, 0, 0, 0, rim);
				if (body > 0) Blend(pixel, red, green, blue, body);
			});
		};
		head(tip, 1);
		if (r.twoWay) head(kRing, -1);
	}
}

int ZoomViewTextPx(int h)
{
	// As the names over the chat's marks (chatui_view.cpp, PaintMarkName): 15 units of its scale.
	return static_cast<int>(15 * std::max(0.85f, std::min(1.3f, h / 880.0f)) + 0.5f);
}

void ZoomViewDrawTimers(uint32_t *buf, int w, int h, const std::vector<ZoomMapTimer> &timers, const wchar_t *face)
{
	std::vector<ZoomMapText> texts;
	for (const ZoomMapTimer &t : timers) {
		ZoomMapText text;
		text.x = t.x;
		text.y = t.y;
		RespawnTimeText(t.seconds, t.approximate, text.text);
		texts.push_back(text);
	}
	ZoomViewDrawTexts(buf, w, h, texts, face);
}

void ZoomViewDrawTexts(uint32_t *buf, int w, int h, const std::vector<ZoomMapText> &texts, const wchar_t *face)
{
	if (!buf || w <= 0 || h <= 0 || texts.empty() || !face) return;
	// One small GDI bitmap for every label, kept between frames; only the render thread draws them.
	static HDC dc = nullptr;
	static HBITMAP bmp = nullptr;
	static uint32_t *bits = nullptr;
	static HFONT font = nullptr;
	static int fontPx = 0;
	static std::wstring fontFace;
	constexpr int kCanvasW = 192, kCanvasH = 72;
	if (!dc) {
		dc = CreateCompatibleDC(nullptr);
		if (!dc) return;
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = kCanvasW;
		bi.bmiHeader.biHeight = -kCanvasH;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void **>(&bits), nullptr, 0);
		if (!bmp || !bits) {
			DeleteDC(dc);
			dc = nullptr;
			bits = nullptr;
			return;
		}
		SelectObject(dc, bmp);
		SetBkMode(dc, TRANSPARENT);
	}
	// Bold, in a black rim of a pixel.
	const int px = ZoomViewTextPx(h);
	// The face is part of the key: a font made before the brand's were registered is another one, and would stay.
	if (!font || px != fontPx || fontFace != face) {
		SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
		if (font) DeleteObject(font);
		// Grey antialiasing: the image is scaled to the screen later, and ClearType's coloured edges would show.
		font = CreateFontW(-px, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			ANTIALIASED_QUALITY, DEFAULT_PITCH, face);
		fontPx = px;
		fontFace = face;
		if (!font) return;
	}
	SelectObject(dc, font);
	SetTextColor(dc, RGB(255, 255, 255));
	TEXTMETRICW tm = {};
	GetTextMetricsW(dc, &tm);
	// No box: white figures in a black rim of a pixel, as the names over the map's marks, read on grass, sand and snow alike.
	const int rim = 1, drop = 0, pad = rim + 1;
	constexpr int kInkR = 0xff, kInkG = 0xff, kInkB = 0xff, kRimR = 0, kRimG = 0, kRimB = 0, kRimAlpha = 255, kDropAlpha = 0;
	std::vector<uint8_t> ink, edge;
	for (const ZoomMapText &t : texts) {
		const char *text = t.text;
		const int length = static_cast<int>(strlen(text));
		SIZE size = {};
		if (!GetTextExtentPoint32A(dc, text, length, &size)) continue;
		// Figures have no descent: the label ends at the baseline, which sits on the timer's point.
		const int bw = std::min(kCanvasW, static_cast<int>(size.cx) + 2 * pad), bh = std::min(kCanvasH, static_cast<int>(tm.tmAscent) + 2 * pad + drop);
		const int left = t.align < 0 ? t.x : t.align > 0 ? t.x - bw : t.x - bw / 2, top = t.middle ? t.y - bh / 2 : t.y - bh;
		if (left + bw <= 0 || top + bh <= 0 || left >= w || top >= h) continue;
		GdiFlush();
		for (int y = 0; y < bh; ++y) memset(bits + static_cast<size_t>(y) * kCanvasW, 0, static_cast<size_t>(bw) * 4);
		TextOutA(dc, pad, pad, text, length);
		GdiFlush();
		const size_t n = static_cast<size_t>(bw) * bh;
		ink.assign(n, 0);
		edge.assign(n, 0);
		for (int y = 0; y < bh; ++y) {
			for (int x = 0; x < bw; ++x) ink[static_cast<size_t>(y) * bw + x] = static_cast<uint8_t>(bits[y * kCanvasW + x] & 0xff);
		}
		for (int y = 0; y < bh; ++y) {
			for (int x = 0; x < bw; ++x) {
				int best = 0;
				for (int dy = -rim; dy <= rim && best < 255; ++dy) {
					const int sy = y + dy;
					if (sy < 0 || sy >= bh) continue;
					for (int dx = -rim; dx <= rim; ++dx) {
						const int sx = x + dx;
						if (sx < 0 || sx >= bw || (rim > 1 && std::abs(dx) == rim && std::abs(dy) == rim)) continue;
						best = std::max<int>(best, ink[static_cast<size_t>(sy) * bw + sx]);
					}
				}
				edge[static_cast<size_t>(y) * bw + x] = static_cast<uint8_t>(best);
			}
		}
		auto mix = [](uint32_t d, int r, int g, int b, int a) {
			const int dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
			return (static_cast<uint32_t>(dr + (r - dr) * a / 255) << 16) | (static_cast<uint32_t>(dg + (g - dg) * a / 255) << 8) |
				static_cast<uint32_t>(db + (b - db) * a / 255);
		};
		for (int y = 0; y < bh; ++y) {
			const int ty = top + y;
			if (ty < 0 || ty >= h) continue;
			for (int x = 0; x < bw; ++x) {
				const int tx = left + x;
				if (tx < 0 || tx >= w) continue;
				const size_t i = static_cast<size_t>(y) * bw + x;
				const int shadow = y >= drop ? edge[i - static_cast<size_t>(drop) * bw] * kDropAlpha / 255 : 0;
				const int rimA = edge[i] * kRimAlpha / 255, inkA = ink[i];
				if (!shadow && !rimA) continue;
				uint32_t &dst = buf[static_cast<size_t>(ty) * w + tx];
				uint32_t c = dst;
				if (shadow) c = mix(c, kRimR, kRimG, kRimB, shadow);
				if (rimA) c = mix(c, kRimR, kRimG, kRimB, rimA);
				if (inkA) c = mix(c, kInkR, kInkG, kInkB, inkA);
				dst = 0xff000000u | c;
			}
		}
	}
}

bool ZoomViewContains(int x, int y) { return ZoomViewOpen() && InsideBitmap(x, y); }

bool ZoomViewBitmap(int *rect)
{
	if (!ZoomViewOpen()) return false;
	rect[0] = g_geo.left;
	rect[1] = g_geo.top;
	rect[2] = g_geo.right + 1;
	rect[3] = g_geo.bottom + 1;
	return true;
}

bool ZoomViewBoxHeld() { return !g_failed && ExtrasEnabled() && KeyHeld(kBoxKey); }

bool ZoomViewScreenPoint(int x, int y, int *point)
{
	if (!ZoomViewOpen() || !InsideBitmap(x, y)) return false;
	int rect[4];
	__try {
		if (!ProjectedRect(x, y, x, y, rect)) return false;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
	point[0] = rect[0];
	point[1] = rect[1];
	return true;
}

bool ZoomViewPointOnScreen(int px, int py, int *x, int *y)
{
	if (!ZoomViewOpen()) return false;
	int width = 0, height = 0;
	return ZoomBitmapSize(&width, &height) && ProjectedToPicture(px, py, width, height, *x, *y);
}

void ZoomViewGameTick()
{
	if (g_failed || ZoomOpen()) return;
	if (!g_boxOpen && !g_drag.pending && !g_drag.dragging && !g_swallowLeftUp && !g_swallowRightUp) return;
	if (g_boxOpen) EndBox();
	ResetDrag();
	g_swallowLeftUp = g_swallowRightUp = false;
}

void InstallZoomView(bool knownExe)
{
	if (!knownExe) return;
	const bool ok = HookFunction(addr::kZoomMapOnDraw, &HookZoomDraw, &g_origDraw);
	if (!HookFunction(addr::kZoomMapDrawLinks, &HookDrawLinks, &g_origDrawLinks)) {
		g_routesFailed = true;
		LogW("game", "zoom map: could not hook the supply routes' drawing; the game's dotted lines stay");
	}
	const bool hideOk = HookFunction(addr::kZoomMapHide, &HookZoomHide, &g_origHide);
	if (!hideOk) LogW("game", "zoom map: could not hook Hide; a box selection in progress is ended when the map stops being drawn");
	if (!ok) g_failed = true;
	LogAt(ok ? kLogInfo : kLogError, "game", "zoom map extras (group icons and box selection): %s", ok ? (ExtrasEnabled() ? "ready" : "ready, turned off in the options") : "NOT available");
}

bool ZoomViewSilhouette(void *cls, std::vector<float> &inside, int &w, int &h)
{
	if (!cls || g_perWorld <= 0) return false;
	const float wanted = 1.0f / g_perWorld;
	const int zoom = wanted < 11.3f ? 8 : wanted < 22.6f ? 16 : 32;
	const float scale = g_perWorld * zoom, scaleY = (g_perProjectedY > 0 ? g_perProjectedY : g_perWorld) * zoom;
	const Silhouette *s = SilhouetteOf(cls, zoom);
	if (!s) return false;
	w = static_cast<int>(std::ceil(s->w * scale));
	h = static_cast<int>(std::ceil(s->h * scaleY));
	if (w <= 0 || h <= 0 || w > 400 || h > 400) return false;
	auto at = [s](int px, int py) { return px < 0 || py < 0 || px >= s->w || py >= s->h ? 0.0f : s->a[static_cast<size_t>(py) * s->w + px]; };
	inside.assign(static_cast<size_t>(w) * h, 0.0f);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const float u = (x + 0.5f - w / 2.0f) / scale + s->w / 2.0f - 0.5f, v = (y + 0.5f - h / 2.0f) / scaleY + s->h / 2.0f - 0.5f;
			const int iu = static_cast<int>(std::floor(u)), iv = static_cast<int>(std::floor(v));
			const float fu = u - iu, fv = v - iv;
			const float a = (at(iu, iv) * (1 - fu) + at(iu + 1, iv) * fu) * (1 - fv) + (at(iu, iv + 1) * (1 - fu) + at(iu + 1, iv + 1) * fu) * fv;
			inside[static_cast<size_t>(y) * w + x] = a;
		}
	}
	return true;
}
