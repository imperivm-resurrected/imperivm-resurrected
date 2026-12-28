// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/controls.h"
#include "game/worldhooks.h"

#define NOMINMAX
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/loadcurtain.h"
#include "game/mapcursor.h"
#include "game/routedots.h"
#include "game/scoreboardhooks.h"
#include "game/visualstate.h"
#include "game/worldzoom.h"
#include "hooks/codepatch.h"

namespace {
typedef int(__fastcall *RenderToDC_t)(void *mgr, void *edx, void *dc, void *a, void *b);
typedef void(__fastcall *DrawCache_t)(void *terrain, void *edx, void *dc);
typedef void(__fastcall *RenderLand_t)(void *terrain, void *edx, int *rect);
typedef void(__fastcall *EntryDraw_t)(void *visual, void *edx, void *dc, void *entry);
typedef void(__fastcall *DrawBars_t)(void *mgr, void *edx, void *dc);
typedef void(__fastcall *OnMouse_t)(void *view, void *edx, int msg, uint32_t *point);
typedef void(__fastcall *Show_t)(void *zoom);
typedef void(__fastcall *FillRect_t)(void *dc, void *edx, int *rect, unsigned color);
typedef void(__fastcall *Invalidate_t)(void *mgr, void *edx, int *rect);
typedef void *(__cdecl *GetUi_t)();
typedef int(__fastcall *UiMouse_t)(void *ui, void *edx, int msg, short *local);
typedef void(__fastcall *SelectionMessage_t)(void *selection, void *edx, int msg, uint32_t local, int extra);
typedef void(__fastcall *BoxSelect_t)(void *selection, void *edx, int *rect);
typedef void(__fastcall *SelectionAdd_t)(void *kept, void *edx, const uint16_t *handle);
typedef void(__fastcall *SelectionApply_t)(void *selection, void *edx, int now, int always);
typedef int(__fastcall *DropTarget_t)(void *target, void *edx, char *dragged);
typedef void(__fastcall *Preview_t)(char *manager);
typedef void(__stdcall *ScreenToMap_t)(unsigned *out, const unsigned *in);
typedef void(__cdecl *RolloverText_t)(int left, int top, int right, int bottom, int x, int y, const char *text);
typedef void(__fastcall *DrawRectPattern_t)(void *dc, void *edx, int *rect, int colour, unsigned pattern);
typedef void(__fastcall *DarkFrame_t)(void *frame, void *edx, void *dc, void *area);
typedef void(__cdecl *DarkenRect_t)(void *dc, int x0, int y0, int x1, int y1);
typedef void(__fastcall *FeedbackSetPosition_t)(char *effect, void *edx, const int *point, int redraw, int show);
typedef int(__fastcall *StartAnimation_t)(void *obj, void *edx, int anim, int fromX, int fromY, int toX, int toY, int delay, int duration);
typedef void(__fastcall *PauseBackground_t)(void *menu, void *edx, void *dc, const short *rect);
typedef void(__fastcall *MapDtor_t)(void *map);
typedef void(__fastcall *NoticeRect_t)(void *notice);
typedef void(__fastcall *NoticeDraw_t)(void *notice, void *edx, void *dc, int x, int y);
typedef void(__fastcall *SetRect_t)(void *visual, void *edx, int *rect);
typedef int(__fastcall *Count_t)(void *object);
typedef void(__fastcall *ScoreLayout_t)(char *score);
typedef void(__fastcall *DrawScores_t)(char *score, void *edx, void *dc, const int *point);
typedef void(__stdcall *Reposition_t)(char *entry);
typedef void(__cdecl *RefreshScores_t)();
typedef void *(__fastcall *DcBitmap_t)(void *dc);
typedef uint16_t *(__fastcall *PixelPtr_t)(void *bitmap, void *edx, int x, int y);
typedef int(__cdecl *MemLock_t)(unsigned handle);
typedef void(__cdecl *MemUnlock_t)(unsigned handle);

RenderToDC_t g_origRenderToDC = nullptr;
BoxSelect_t g_origBoxSelect = nullptr;
DropTarget_t g_origItemDrop = nullptr, g_origItemOver = nullptr;
RolloverText_t g_origRolloverText = nullptr;
Preview_t g_origPreview = nullptr;
DrawRectPattern_t g_origDrawRectPattern = nullptr;
DarkFrame_t g_origDarkFrame = nullptr;
DarkenRect_t g_origDarkenRect = nullptr;
PauseBackground_t g_origPauseBackground = nullptr;
FeedbackSetPosition_t g_origFeedbackSetPosition = nullptr;
MapDtor_t g_origMapDtor = nullptr;
NoticeRect_t g_origNoticeRect = nullptr;
NoticeDraw_t g_origNoticeDraw = nullptr;
ScoreLayout_t g_origScoreLayout = nullptr;
DrawScores_t g_origDrawScores = nullptr;
DrawCache_t g_origDrawCache = nullptr;
RenderLand_t g_origRenderLand = nullptr;
EntryDraw_t g_origEntityDraw = nullptr, g_origObjDraw = nullptr;
DrawBars_t g_origDrawBars = nullptr;
OnMouse_t g_origOnMouse = nullptr;
Show_t g_origShow = nullptr;
bool g_ready = false;

// CDC slot 15 (CMemoryDC::FillRect): a rectangle filled with a pixel as it is, inclusive and clipped to the DC's clip.
const int kSlotFillRect = 15;
// CDC slot 23: the bitmap it draws on. CBitmap slot 4: the address of a pixel.
const int kSlotDcBitmap = 0x5c / 4, kSlotPixelPtr = 0x10 / 4;
// CMemoryDC: its clip and the most it may be (in pixels of the bitmap, inclusive) and the place of its origin in the bitmap.
const ptrdiff_t kDcClip = 4, kDcLimit = 0x14, kDcOrigin = 0x24;
// The window's rectangle (inclusive shorts) in CWindow +0x10.
const ptrdiff_t kWindowRect = 0x10;
// CVXVisibleMgr: the view (+0x618).
const ptrdiff_t kViewRect = 0x618;
// CVXMapObj: its state (from kStandingStates on none of its animations has begun) and the animation it is given, -1 for none.
const ptrdiff_t kObjState = 0x44, kObjAnim = 0x50;
const int kStandingStates = 0x1c;
// CVXMapObj: its flags, a unit, and one the selection leaves out.
const ptrdiff_t kObjFlags = 0x2c;
const unsigned kFlagUnit = 0x400000, kFlagInside = 0x8000000;
// CVXMap: its terrain (+0xc4). CVXTerrain: its picture of the land in view (+0x1c) and that view (+0x20).
const ptrdiff_t kMapTerrain = 0xc4, kLandPicture = 0x1c, kLandRect = 0x20;
// CVXVisibleObj: the object it shows (+0x60c), whose visual is its +0x40 and its handle its +8.
const ptrdiff_t kVisOwner = 0x60c, kObjVisual = 0x40, kObjHandle = 8;
// RenderMapToBitmapFile's size: a RenderToDC called from inside it paints the minimap's picture.
const uintptr_t kMinimapFileBytes = 0x701;
// SelectSimilarOrArmy's size: a BoxSelect called from inside it is the double click's "all of this kind in sight".
const uintptr_t kSelectSimilarBytes = 0x182;
// The game's mouse messages (CSelectionManager::OnMessage 005ea4e0): 0x101 a move; 0x111 / 0x112 / 0x113 the left button down, up and
// its double click, 0x121... the right one's, 0x131... the middle one's.
const int kMouseMove = 0x101, kLeftDown = 0x111, kLeftUp = 0x112, kLeftDouble = 0x113, kRightDown = 0x121, kRightUp = 0x122;
// And the mouse coming to the map view and leaving it.
const int kMouseEnters = 1, kMouseLeaves = 2;
// CSelectionManager: set while the mouse is on the map view.
const ptrdiff_t kManagerMouseIn = 0x14;
// CVXScoreVisible: where its text goes (+0x34), its entry among those drawn (+0xf0) and the place of that (+0x104), each an x and a y.
const ptrdiff_t kScoreText = 0x34, kScoreEntry = 0xf0, kScoreEntryPlace = 0x104;
// CSelectionManager: +0x1c the projected point it saw last (its local point plus the view's corner), +0x2c where its box began
// (projected), +0x54 set while the box is open (BeginBoxSelect to EndBoxSelect).
const ptrdiff_t kManagerPoint = 0x1c, kManagerBoxStart = 0x2c, kManagerBoxOpen = 0x54;
// The same point on the map, the ghost of what is about to be placed and the order that waits for its target.
const ptrdiff_t kManagerMapPoint = 0x24, kManagerPlacing = 0x68, kManagerArmed = 0x11c, kManagerCommand = 0x120;
// The object under the mouse, the selection it keeps, and the head of the list (std::list of handles) of all that is selected.
const ptrdiff_t kManagerHover = 0x3c, kManagerKept = 0x6c, kManagerSelected = 0x108;
// ShowCommandHint's size.
const uintptr_t kCommandHintBytes = 718;

// CVXVisible: its rectangle in the view's map pixels (+8), the one it was last drawn in (+0x18) and hidden (+0x2c).
const ptrdiff_t kVisualRect = 8, kVisualDrawn = 0x18, kVisualHidden = 0x2c;
// CNotificationMsg: its place (+0x34), its rectangle in the view (+0x84), shown (+0x100) and since when, in ms (+0x108).
const ptrdiff_t kNoticePlace = 0x34, kNoticeRect = 0x84, kNoticeShown = 0x100, kNoticeSince = 0x108;
// CNotificationMgr: the scroll that unrolls where a new notice comes (+0x2c), a sheet of cells of 64 pixels, each for 100 ms; its slots 13
// and 14 tell its rows and cells a row. CWinOS slot 23: the time in ms.
const ptrdiff_t kManagerScroll = 0x2c;
const int kScrollCell = 64, kScrollCellMs = 100, kSlotRows = 0x34 / 4, kSlotCells = 0x38 / 4, kSlotTime = 0x5c / 4;

// CDDObject, what is dragged: the cursor's screen point. CVXVisibleMgr::ClampedScreenToWorld 006246a0 takes the map view's top to be 80.
const ptrdiff_t kDraggedPoint = 0x24;
const int kDropTop = 0x50;

bool MouseMessage(int msg) { return msg == kMouseMove || (msg >= 0x110 && msg < 0x140); }

bool g_silence = false;
// Inside RenderToDC for the map view, with the silence on.
int g_painting = 0;
std::atomic<uint16_t> g_key{0x8421};

struct Counts {
	int land = 0, fills = 0, objects = 0, decor = 0, bars = 0, other = 0, loose = 0;
	DWORD since = 0;
	void *others[8] = {};
};
Counts g_counts;

void NoteOther(void *visual)
{
	void *vt = *static_cast<void **>(visual);
	for (void *&v : g_counts.others) {
		if (v == vt) return;
		if (!v) {
			v = vt;
			LogI("render", "world: the game still draws visuals of vtable %p in the map view", vt);
			return;
		}
	}
}

void Report()
{
	const DWORD now = GetTickCount();
	if (!g_counts.since) g_counts.since = now;
	if (now - g_counts.since < 10000) return;
	if (g_counts.fills || g_counts.objects || g_counts.decor || g_counts.loose)
		LogD("render", "world: in %.1f s the game's land was keyed %d times, %d pieces of it, %d objects, %d decor and %d health bar passes were not drawn; %d other "
			"visuals and %d of no object of the map drawn", (now - g_counts.since) / 1000.0, g_counts.fills, g_counts.land, g_counts.objects, g_counts.decor, g_counts.bars, g_counts.other, g_counts.loose);
	void *others[8];
	std::copy(g_counts.others, g_counts.others + 8, others);
	g_counts = Counts();
	std::copy(others, others + 8, g_counts.others);
	g_counts.since = now;
}

bool FromMinimapFile(uintptr_t ret) { return ret >= addr::kRenderMapToBitmapFile && ret < addr::kRenderMapToBitmapFile + kMinimapFileBytes; }

void PaintClassicRoutes(void *dc, const int *rect);

int __fastcall HookRenderToDC(void *mgr, void *edx, void *dc, void *a, void *b)
{
	const bool minimap = FromMinimapFile(reinterpret_cast<uintptr_t>(_ReturnAddress()));
	if (!g_silence || minimap) {
		const int r = g_origRenderToDC(mgr, edx, dc, a, b);
		if (!minimap && ClassicRoutesShown()) PaintClassicRoutes(dc, static_cast<const int *>(a));
		return r;
	}
	++g_painting;
	int r = 0;
	__try {
		r = g_origRenderToDC(mgr, edx, dc, a, b);
	}
	__finally {
		--g_painting;
	}
	Report();
	return r;
}

// The game's picture of the land lacks what it would have drawn since the world was silenced.
bool g_landStale = false;

// Each move of the game's view draws the land it uncovers, and its water a part every 200 ms: nobody sees it while the world is silenced.
// The mod's own calls come with a copy of the terrain (game/worldterrain.cpp).
void __fastcall HookRenderLand(void *terrain, void *edx, int *rect)
{
	if (g_silence) {
		const char *map = *reinterpret_cast<const char **>(addr::kMap);
		if (map && Field<void *>(map, kMapTerrain) == terrain) {
			g_landStale = true;
			g_counts.land++;
			return;
		}
	}
	g_origRenderLand(terrain, edx, rect);
}

// The land in the map view: the key colour over the DC's clip (the part being painted), on the game's memory DCs only.
void __fastcall HookDrawCache(void *terrain, void *edx, void *dc)
{
	if (!g_painting || !dc || *static_cast<uintptr_t *>(dc) != addr::kMemoryDcVtable) {
		WorldSilenceRefreshLand(terrain);
		g_origDrawCache(terrain, edx, dc);
		return;
	}
	// The DC's origin is the view's corner, so the rectangle is in the map's own pixels, and a map is up to 32736 of them wide.
	const char *c = static_cast<const char *>(dc);
	const int ox = Field<int>(c, kDcOrigin), oy = Field<int>(c, kDcOrigin + 4);
	int rect[4] = {Field<int>(c, kDcClip) - ox, Field<int>(c, kDcClip + 4) - oy, Field<int>(c, kDcClip + 8) - ox, Field<int>(c, kDcClip + 12) - oy};
	const FillRect_t fill = reinterpret_cast<FillRect_t>((*static_cast<void ***>(dc))[kSlotFillRect]);
	fill(dc, nullptr, rect, g_key.load());
	g_counts.fills++;
	static int filledTo = 0;
	if (rect[2] > filledTo + 1000) {
		filledTo = rect[2];
		LogD("render", "world: the key fills %d,%d to %d,%d of the map", rect[0], rect[1], rect[2], rect[3]);
	}
}

// A visual of an object on the map: the world draws it.
bool OwnedObject(void *visual)
{
	const char *owner = *reinterpret_cast<const char **>(static_cast<char *>(visual) + kVisOwner);
	return owner && *reinterpret_cast<void *const *>(owner + kObjVisual) == visual;
}

void __fastcall HookObjDraw(void *visual, void *edx, void *dc, void *entry)
{
	if (g_painting && *static_cast<uintptr_t *>(visual) == addr::kVisibleObjVtable) {
		if (OwnedObject(visual)) {
			g_counts.objects++;
			return;
		}
		g_counts.loose++;
	}
	g_origObjDraw(visual, edx, dc, entry);
}

void __fastcall HookEntityDraw(void *visual, void *edx, void *dc, void *entry)
{
	if (g_painting) {
		const uintptr_t vt = *static_cast<uintptr_t *>(visual);
		if (vt == addr::kVisibleDecorObjVtable) {
			g_counts.decor++;
			return;
		}
		if (vt != addr::kVisibleObjVtable) {
			g_counts.other++;
			NoteOther(visual);
		}
	}
	g_origEntityDraw(visual, edx, dc, entry);
}

void __fastcall HookDrawBars(void *mgr, void *edx, void *dc)
{
	if (g_painting) {
		g_counts.bars++;
		return;
	}
	g_origDrawBars(mgr, edx, dc);
}

// The strategic map of the classic way of playing, drawn by the camera: as on the game's own, only Ctrl selects troops with a box, and a click
// goes to the place (MapClick).
bool OnStrategicMap() { return !ControlsModern() && WorldZoomFar(); }

struct MapPress {
	// With no Ctrl: a click where it went down, however much the mouse moves before its release.
	bool still = false;
	// With Ctrl: the game's box.
	bool box = false;
	short at[2] = {};
};
MapPress g_mapPress;
const int kBoxFrom = 5;
// The box was ended before the button came up (WorldSelectionBoxFinish): its release is nobody's.
bool g_releaseSpent = false;

void ReleaseBox();

// The game's own message with no object under the mouse: a release with Ctrl selects none of those like it.
void HandleOverNothing(char *selection, SelectionMessage_t handle, int msg, uint32_t point)
{
	void *&hover = *reinterpret_cast<void **>(selection + kManagerHover);
	void *const was = hover;
	hover = nullptr;
	handle(selection, nullptr, msg, point, 0);
	if (!hover) hover = was;
}

// A double click from afar brings the camera near, as a click on the strategic map did: on the land, with what was selected before its first
// click (which selects nothing), or on a building. On a unit it is the game's, and so is any with a key held or that gave an order.
struct FarClick {
	bool ours = false;
	DWORD at = 0;
	std::vector<uint16_t> selected;
};
FarClick g_farClick;

std::vector<uint16_t> Selected(const char *selection)
{
	struct Node {
		Node *next, *prev;
		uint16_t handle;
	};
	std::vector<uint16_t> out;
	const Node *head = Field<const Node *>(selection, kManagerSelected);
	for (const Node *n = head ? head->next : nullptr; n && n != head && out.size() < 0xffff; n = n->next) out.push_back(n->handle);
	return out;
}

bool OverUnit(const char *selection)
{
	const char *object = Field<const char *>(selection, kManagerHover);
	return object && (Field<unsigned>(object, kObjFlags) & kFlagUnit);
}

// With no key held nor an order that waits for its target.
bool PlainClick(const char *selection)
{
	const auto held = [](int vk) { return (GetKeyState(vk) & 0x8000) != 0; };
	return !Field<int>(selection, kManagerArmed) && !Field<int>(selection, kManagerPlacing) && !held(VK_SHIFT) && !held(VK_CONTROL) && !held(VK_MENU);
}

// Before the game has the first click.
void FarClickBegins(const char *selection)
{
	g_farClick.ours = WorldZoomFar() && !OnStrategicMap() && PlainClick(selection);
	if (!g_farClick.ours) return;
	g_farClick.at = GetTickCount();
	g_farClick.selected = Selected(selection);
}

// After the game had the second one.
void FarDoubleClick(char *selection)
{
	const FarClick click = std::move(g_farClick);
	g_farClick = FarClick();
	if (!click.ours || GetTickCount() - click.at > 2 * GetDoubleClickTime() || OverUnit(selection) || !WorldZoomFar()) return;
	if (!click.selected.empty() && Selected(selection).empty()) {
		void *const *objects = reinterpret_cast<void *const *>(addr::kHandleTable);
		for (uint16_t handle : click.selected) {
			const char *object = static_cast<const char *>(objects[handle]);
			if (object && !(Field<unsigned>(object, kObjFlags) & kFlagInside)) reinterpret_cast<SelectionAdd_t>(addr::kSelectionAdd)(selection + kManagerKept, nullptr, &handle);
		}
		reinterpret_cast<SelectionApply_t>(addr::kApplySelection)(selection, nullptr, 1, 0);
	}
	WorldZoomComeNear();
}

// A click on the strategic map, as on the game's own (CVXZoomMap): what is there is selected, and the camera goes near where there is nothing or
// it was selected already.
struct MapClick {
	DWORD wentAt = 0;
	short where[2] = {};
};
MapClick g_mapClick;
const int kSameClick = 16;

bool IsSelected(const char *selection, const char *object)
{
	const std::vector<uint16_t> all = Selected(selection);
	return std::find(all.begin(), all.end(), Field<uint16_t>(object, kObjHandle)) != all.end();
}

// The rest of a double click that already went near: it would select what the camera has brought under the mouse.
bool RestOfMapClick(const short screen[2])
{
	return g_mapClick.wentAt && GetTickCount() - g_mapClick.wentAt <= GetDoubleClickTime() && std::abs(screen[0] - g_mapClick.where[0]) <= kSameClick &&
		std::abs(screen[1] - g_mapClick.where[1]) <= kSameClick;
}

void MapClickGoes(const short screen[2])
{
	WorldZoomComeNear();
	g_releaseSpent = true;
	g_mapClick.wentAt = GetTickCount() | 1;
	memcpy(g_mapClick.where, screen, sizeof(g_mapClick.where));
}

// The minimap (game/minimap.h) lies over the map view with no window of its own: over it the mouse has left the map for the game, so its cursor
// is the plain one and nothing under it is pointed at. A right click there is one on the bare land of that point, from its press to its
// release wherever that is. What began on the map goes on over it.
struct MinimapOrder {
	bool on = false;
	short at[2] = {};
};
MinimapOrder g_minimapOrder;
bool g_leftForMinimap = false;

// True when the message was the minimap's.
bool MinimapTakes(char *selection, SelectionMessage_t handle, int msg, const short screen[2])
{
	const int dragging = *reinterpret_cast<const int *>(addr::kFormDirDragActive);
	// The game ends by itself a press whose release it never saw (game/formdir.h), and takes none from who only watches.
	if (!dragging) g_minimapOrder.on = false;
	const bool ours = g_minimapOrder.on;
	if (!ours && (msg == kLeftUp || dragging || Field<int>(selection, kManagerBoxOpen) || !WorldZoomOverMinimap(screen[0], screen[1]))) return false;
	if (!g_leftForMinimap || Field<int>(selection, kManagerMouseIn)) handle(selection, nullptr, kMouseLeaves, 0, 0);
	g_leftForMinimap = true;
	const bool press = !ours && msg == kRightDown, release = ours && msg == kRightUp;
	if (!press && !release) return true;
	if (press) memcpy(g_minimapOrder.at, screen, sizeof(g_minimapOrder.at));
	short game[2];
	uint32_t packed = 0;
	if (!WorldZoomMinimapOrder(g_minimapOrder.at[0], g_minimapOrder.at[1], game)) return true;
	memcpy(&packed, game, sizeof(packed));
	handle(selection, nullptr, msg, packed, 0);
	g_minimapOrder.on = press;
	return true;
}

// As CVXMapView::OnMouse: its icons and notices first with the point as it is, then the selection manager with the point the camera says.
void __fastcall HookOnMouse(void *view, void *edx, int msg, uint32_t *point)
{
	short screen[2] = {};
	if (!point || !view || !WorldZoomCameraOn() || !MouseMessage(msg)) {
		g_origOnMouse(view, edx, msg, point);
		return;
	}
	memcpy(screen, point, sizeof(screen));
	const short *rect = reinterpret_cast<const short *>(static_cast<char *>(view) + kWindowRect);
	short local[2] = {static_cast<short>(screen[0] - rect[0]), static_cast<short>(screen[1] - rect[1])};
	if (msg == kLeftUp && std::exchange(g_releaseSpent, false)) return;
	if (msg == kLeftDown || msg == kLeftDouble) {
		g_releaseSpent = RestOfMapClick(screen);
		g_mapClick = MapClick();
		if (g_releaseSpent) return;
	}
	if (msg == kLeftDown) g_farClick.ours = false;
	if (*reinterpret_cast<const int *>(addr::kViewLocked) == 0) {
		if (reinterpret_cast<GetUi_t>(addr::kGetQuickIconBar)()) {
			short at[2] = {local[0], local[1]};
			if (!reinterpret_cast<UiMouse_t>(addr::kQuickIconBarOnMouse)(reinterpret_cast<GetUi_t>(addr::kGetQuickIconBar)(), nullptr, msg, at)) return;
		}
		if (reinterpret_cast<GetUi_t>(addr::kGetNotificationMgr)()) {
			short at[2] = {local[0], local[1]};
			if (!reinterpret_cast<UiMouse_t>(addr::kNotificationMgrOnMouse)(reinterpret_cast<GetUi_t>(addr::kGetNotificationMgr)(), nullptr, msg, at)) return;
		}
	}
	char *selection = *reinterpret_cast<char **>(addr::kSelectionManager);
	if (!selection) return;
	const SelectionMessage_t handle = reinterpret_cast<SelectionMessage_t>((*reinterpret_cast<void ***>(selection))[2]);
	if (MinimapTakes(selection, handle, msg, screen)) return;
	const bool boxOpen = Field<int>(selection, kManagerBoxOpen) != 0;
	if (msg == kLeftDown || msg == kLeftDouble || !boxOpen) g_mapPress = MapPress();
	if (g_mapPress.still && msg == kMouseMove) return;
	const bool boxed = g_mapPress.box && msg == kLeftUp && (std::abs(screen[0] - g_mapPress.at[0]) >= kBoxFrom || std::abs(screen[1] - g_mapPress.at[1]) >= kBoxFrom);
	short game[2] = {local[0], local[1]};
	WorldZoomMousePoint(msg, screen[0], screen[1], game);
	uint32_t packed = 0;
	memcpy(&packed, game, sizeof(packed));
	if (g_leftForMinimap) {
		g_leftForMinimap = false;
		handle(selection, nullptr, kMouseEnters, packed, 0);
	}
	// The release of the left button does not take the box to where it ends (only a move does): when the game's last point is not the
	// release's (the cursor stood still while the camera moved, or the game's view had to come there), a move there goes first, as the
	// mouse's own would have.
	if (msg == kLeftUp && boxOpen && !g_mapPress.still) {
		const char *mgr = *reinterpret_cast<const char **>(addr::kVisibleMgr);
		if (mgr && (Field<int>(selection, kManagerPoint) != game[0] + Field<short>(mgr, kViewRect) ||
					   Field<int>(selection, kManagerPoint + 4) != game[1] + Field<short>(mgr, kViewRect + 4)))
			handle(selection, nullptr, kMouseMove, packed, 0);
	}
	const bool strategic = OnStrategicMap();
	if (strategic && msg == kLeftDouble) msg = kLeftDown;
	char *clicked = nullptr;
	const bool mapClick = strategic && msg == kLeftDown && PlainClick(selection);
	if (mapClick && (!WorldZoomPick(&clicked) || !clicked)) {
		if (boxOpen) ReleaseBox();
		MapClickGoes(screen);
		return;
	}
	const bool wasSelected = clicked && IsSelected(selection, clicked);
	if (msg == kLeftDown) FarClickBegins(selection);
	if (boxed) HandleOverNothing(selection, handle, msg, packed);
	else handle(selection, nullptr, msg, packed, 0);
	// Of a group, the one clicked is what stays selected. It also goes when the game does not select it.
	if (mapClick && (wasSelected || !IsSelected(selection, clicked))) {
		ReleaseBox();
		MapClickGoes(screen);
		return;
	}
	if (msg == kLeftDown && strategic) {
		g_mapPress.box = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
		g_mapPress.still = !g_mapPress.box;
		memcpy(g_mapPress.at, screen, sizeof(screen));
	}
	if (msg == kLeftUp) g_mapPress = MapPress();
	if (msg == kLeftDown && OverUnit(selection)) g_farClick.ours = false;
	else if (msg == kLeftDouble) FarDoubleClick(selection);
	WorldZoomMarksMoved(false);
	WorldSelectionBoxRead();
}

// An item dragged over the map (CVXWorldDropTarget): the game looks for whom it is for under the cursor in its own view, so it is given the
// point of that view that shows what the camera has there.
struct ItemDrag {
	bool over = false, drop = false;
	short screen[2] = {}, local[2] = {};
};
ItemDrag g_item;

int AtCamera(DropTarget_t orig, void *target, char *dragged, int msg)
{
	const char *view = *reinterpret_cast<const char **>(addr::kMapView);
	if (!dragged || !view) return orig(target, nullptr, dragged);
	short *at = reinterpret_cast<short *>(dragged + kDraggedPoint);
	const short *rect = reinterpret_cast<const short *>(view + kWindowRect);
	const short screen[2] = {at[0], at[1]};
	short game[2] = {static_cast<short>(screen[0] - rect[0]), static_cast<short>(screen[1] - rect[1])};
	g_item.over = msg == kMouseMove;
	g_item.drop = msg == kLeftUp;
	memcpy(g_item.screen, screen, sizeof(screen));
	memcpy(g_item.local, game, sizeof(game));
	if (WorldZoomCameraOn()) WorldZoomMousePoint(msg, screen[0], screen[1], game);
	at[0] = game[0];
	at[1] = static_cast<short>(game[1] + kDropTop);
	const int result = orig(target, nullptr, dragged);
	memcpy(at, screen, sizeof(screen));
	g_item.over = g_item.drop = false;
	return result;
}

int __fastcall HookItemDrop(void *target, void *, char *dragged) { return AtCamera(g_origItemDrop, target, dragged, kLeftUp); }
int __fastcall HookItemOver(void *target, void *, char *dragged) { return AtCamera(g_origItemOver, target, dragged, kMouseMove); }

// The ghost of a siege engine goes to the manager's point, which is kept in the game's view: below z = 1 that view comes to the cursor only once
// it is still, and the ghost stayed at its edge meanwhile. It goes to the very point under the cursor.
void __fastcall HookPreview(char *manager)
{
	int point[2];
	if (!Field<void *>(manager, kManagerCommand) || !WorldZoomPointer(point)) {
		const bool had = Field<void *>(manager, kManagerPlacing) != nullptr;
		g_origPreview(manager);
		if (had) WorldZoomMarksMoved(true);
		return;
	}
	unsigned on[2] = {static_cast<unsigned>(point[0]), static_cast<unsigned>(point[1])}, at[2] = {}, was[2];
	reinterpret_cast<ScreenToMap_t>(addr::kScreenToMap)(at, on);
	memcpy(was, manager + kManagerMapPoint, sizeof(was));
	memcpy(manager + kManagerMapPoint, at, sizeof(at));
	g_origPreview(manager);
	memcpy(manager + kManagerMapPoint, was, sizeof(was));
	if (Field<void *>(manager, kManagerPlacing)) WorldZoomMarksMoved(true);
}

// What an item dragged over the map would do there: the game puts it where the map's point would be on the screen, not at the cursor. What an
// order would do is written by its target as the game's view has it: it goes where the camera shows it.
void __cdecl HookRolloverText(int left, int top, int right, int bottom, int x, int y, const char *text)
{
	const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress());
	const char *mgr = *reinterpret_cast<const char **>(addr::kVisibleMgr);
	float l = 0, t = 0, r = 0, b = 0, cx = 0, cy = 0;
	if (mgr && ret >= addr::kShowCommandHint && ret < addr::kShowCommandHint + kCommandHintBytes) {
		const int vx = Field<int>(mgr, kViewRect), vy = Field<int>(mgr, kViewRect + 4) - kDropTop;
		const auto shown = [&](int px, int py, float &sx, float &sy) { return WorldZoomToScreen(static_cast<float>(px + vx), static_cast<float>(py + vy), sx, sy); };
		if (shown(left, top, l, t) && shown(right, bottom, r, b) && shown(x, y, cx, cy)) {
			g_origRolloverText(static_cast<int>(l), static_cast<int>(t), static_cast<int>(r), static_cast<int>(b), static_cast<int>(cx), static_cast<int>(cy), text);
			return;
		}
	}
	const int dx = g_item.over ? g_item.screen[0] - x : 0, dy = g_item.over ? g_item.screen[1] - y : 0;
	g_origRolloverText(left + dx, top + dy, right + dx, bottom + dy, x + dx, y + dy, text);
}

typedef void(__fastcall *CycleHero_t)(void *manager, void *edx, int steps);

// With the zoom on the wheel (the modern way of playing), it goes through the heroes with Shift, wherever the cursor is.
void __fastcall HookWheelHero(void *manager, void *edx, int steps)
{
	if (WorldZoomCameraOn() && ControlsModern() && (!steps || !(GetKeyState(VK_SHIFT) & 0x8000))) return;
	reinterpret_cast<CycleHero_t>(addr::kCycleHero)(manager, edx, steps);
}

void TakeWheel()
{
	static const uint8_t kOld[5] = {0xe8, 0x24, 0xde, 0xff, 0xff};
	uint8_t call[5];
	CallBytes(call, addr::kWheelHeroCall, reinterpret_cast<uintptr_t>(&HookWheelHero));
	if (!PatchCode(addr::kWheelHeroCall, kOld, call, sizeof(call))) LogE("render", "continuous zoom: the wheel's call is not the expected code; out of the map it still selects heroes");
}

void __fastcall HookShow(void *zoom)
{
	if (WorldZoomTakeBigMap()) return;
	g_origShow(zoom);
}

void __fastcall HookMapDtor(void *map)
{
	WorldZoomMapGone(map);
	g_origMapDtor(map);
}

// A double click (and Ctrl with a click) selects what is like the object under the mouse in the game's view: with the camera, in what
// the camera shows, at any z. The game's own BoxSelect over the map's grid, only with another rectangle.
void __fastcall HookBoxSelect(void *selection, void *edx, int *rect)
{
	const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress());
	int shown[4];
	if (ret >= addr::kSelectSimilarOrArmy && ret < addr::kSelectSimilarOrArmy + kSelectSimilarBytes && WorldZoomCameraOn() && WorldZoomFootprint(shown)) {
		g_origBoxSelect(selection, edx, shown);
		return;
	}
	g_origBoxSelect(selection, edx, rect);
}

// The selection box: the outline RenderToDC draws last with the visible manager's own first 16 bytes. The presenter draws it with the
// camera (WorldSelectionBox).
void __fastcall HookDrawRectPattern(void *dc, void *edx, int *rect, int colour, unsigned pattern)
{
	if (g_painting && rect && rect == *reinterpret_cast<int **>(addr::kVisibleMgr)) return;
	g_origDrawRectPattern(dc, edx, rect, colour, pattern);
}

// The game darkens its picture in place, halving each pixel: the ground of its tooltips (CUIDarkFrame::Draw) and of some windows
// (DarkenRectRgb555). The key is no colour to halve (its top bit would fall into the red): the pixels that held it, or its shade, are
// left as the shade.
std::vector<uint32_t> g_keyed;

struct Darkened {
	void *bitmap = nullptr;
	int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
};

// The part of a DC's bitmap (16 bits) a rectangle of the DC (inclusive) is on.
Darkened PartOf(void *dc, int x0, int y0, int x1, int y1)
{
	Darkened d;
	if (!dc || *static_cast<uintptr_t *>(dc) != addr::kMemoryDcVtable) return d;
	char *bitmap = static_cast<char *>(reinterpret_cast<DcBitmap_t>((*static_cast<void ***>(dc))[kSlotDcBitmap])(dc));
	// CBitmap: its size at +8 and its bits a pixel at +0x10.
	if (!bitmap || Field<short>(bitmap, 0x10) != 16) return d;
	const char *c = static_cast<const char *>(dc);
	const int ox = Field<int>(c, kDcOrigin), oy = Field<int>(c, kDcOrigin + 4);
	d.x0 = std::max(x0 + ox, 0);
	d.y0 = std::max(y0 + oy, 0);
	d.x1 = std::min(x1 + ox, Field<int>(bitmap, 8) - 1);
	d.y1 = std::min(y1 + oy, Field<int>(bitmap, 0xc) - 1);
	if (d.x0 <= d.x1 && d.y0 <= d.y1) d.bitmap = bitmap;
	return d;
}

// The same while the key may be there.
Darkened DarkenedPart(void *dc, int x0, int y0, int x1, int y1)
{
	if (!g_silence || !(g_key.load() & kWorldKeyShade)) return Darkened();
	return PartOf(dc, x0, y0, x1, y1);
}

template <class Work> void EachRow(const Darkened &d, const Work &work)
{
	const unsigned handle = Field<unsigned>(static_cast<const char *>(d.bitmap), 4);
	const PixelPtr_t pixel = reinterpret_cast<PixelPtr_t>((*static_cast<void ***>(d.bitmap))[kSlotPixelPtr]);
	reinterpret_cast<MemLock_t>(addr::kMemLock)(handle);
	for (int y = d.y0; y <= d.y1; y++) {
		if (uint16_t *row = pixel(d.bitmap, nullptr, 0, y)) work(row, y);
	}
	reinterpret_cast<MemUnlock_t>(addr::kMemUnlock)(handle);
}

// The dots of the classic way of playing, over what the game has just painted of the map view: rect is in projected pixels.
void PaintClassicRoutes(void *dc, const int *rect)
{
	if (!rect || !ClassicRoutesIn(rect[0], rect[1], rect[2], rect[3])) return;
	Darkened d = PartOf(dc, rect[0], rect[1], rect[2], rect[3]);
	const char *c = static_cast<const char *>(dc);
	d.x0 = std::max(d.x0, Field<int>(c, kDcLimit));
	d.y0 = std::max(d.y0, Field<int>(c, kDcLimit + 4));
	d.x1 = std::min(d.x1, Field<int>(c, kDcLimit + 8));
	d.y1 = std::min(d.y1, Field<int>(c, kDcLimit + 12));
	if (!d.bitmap || d.x0 > d.x1 || d.y0 > d.y1) return;
	const unsigned handle = Field<unsigned>(static_cast<const char *>(d.bitmap), 4);
	const PixelPtr_t pixel = reinterpret_cast<PixelPtr_t>((*static_cast<void ***>(d.bitmap))[kSlotPixelPtr]);
	static std::vector<uint16_t *> rows;
	rows.clear();
	reinterpret_cast<MemLock_t>(addr::kMemLock)(handle);
	for (int y = d.y0; y <= d.y1; y++) rows.push_back(pixel(d.bitmap, nullptr, 0, y));
	ClassicRoutesPaint(rows, d.x0, d.y0, d.x1, d.y1, Field<int>(c, kDcOrigin), Field<int>(c, kDcOrigin + 4));
	reinterpret_cast<MemUnlock_t>(addr::kMemUnlock)(handle);
}

void NoteKeyed(const Darkened &d)
{
	g_keyed.clear();
	if (!d.bitmap) return;
	EachRow(d, [&](const uint16_t *row, int y) {
		for (int x = d.x0; x <= d.x1; x++) {
			if (row[x] & kWorldKeyShade) g_keyed.push_back(static_cast<uint32_t>(y) << 16 | static_cast<uint32_t>(x));
		}
	});
}

// What the DC's clip kept the game from darkening stays the key.
void ShadeKeyed(const Darkened &d)
{
	if (!d.bitmap || g_keyed.empty()) return;
	const uint16_t key = g_key.load();
	size_t at = 0;
	EachRow(d, [&](uint16_t *row, int y) {
		for (; at < g_keyed.size() && static_cast<int>(g_keyed[at] >> 16) <= y; at++) {
			uint16_t &p = row[g_keyed[at] & 0xffff];
			if (static_cast<int>(g_keyed[at] >> 16) == y && p != key) p = kWorldKeyShade;
		}
	});
}

void __fastcall HookDarkFrame(void *frame, void *edx, void *dc, void *area)
{
	const char *f = static_cast<const char *>(frame);
	const Darkened d = DarkenedPart(dc, Field<short>(f, 0x10), Field<short>(f, 0x12), Field<short>(f, 0x14), Field<short>(f, 0x16));
	NoteKeyed(d);
	g_origDarkFrame(frame, edx, dc, area);
	ShadeKeyed(d);
}

void __cdecl HookDarkenRect(void *dc, int x0, int y0, int x1, int y1)
{
	const Darkened d = DarkenedPart(dc, x0, y0, x1, y1);
	NoteKeyed(d);
	g_origDarkenRect(dc, x0, y0, x1, y1);
	ShadeKeyed(d);
}

// The pause notice tints the whole picture through a table of colours, straight on the bitmap: its rectangle leaves out the DC's origin.
void __fastcall HookPauseBackground(void *menu, void *edx, void *dc, const short *rect)
{
	Darkened d;
	if (dc && rect) {
		const char *c = static_cast<const char *>(dc);
		const int ox = Field<int>(c, kDcOrigin), oy = Field<int>(c, kDcOrigin + 4);
		d = DarkenedPart(dc, rect[0] - ox, rect[1] - oy, rect[2] - ox, rect[3] - oy);
	}
	NoteKeyed(d);
	g_origPauseBackground(menu, edx, dc, rect);
	ShadeKeyed(d);
}

// The scroll of a notice, around its icon, in the coordinates of `x`, `y`: from its left and top to the pixel after its last ones. The game
// centres it on the icon: half the icon's width is not known here, so the widest place of it is given.
void ScrollBox(const char *notice, int x, int y, int box[4])
{
	const int height = Field<int>(notice, kNoticeRect + 12) - Field<int>(notice, kNoticeRect + 4) + 1;
	box[0] = x - kScrollCell / 2;
	box[1] = y - (std::max)(0, (kScrollCell - height + 1) / 2);
	box[2] = x + kScrollCell;
	box[3] = box[1] + (std::max)(kScrollCell, height);
}

// A notice's rectangle is that of its icon and text, and the scroll that unrolls on it when it comes goes past it: what was drawn outside was
// never drawn again, and stayed. Its rectangle holds all of it.
void __fastcall HookNoticeRect(void *notice)
{
	g_origNoticeRect(notice);
	char *n = static_cast<char *>(notice);
	void *mgr = *reinterpret_cast<void **>(addr::kVisibleMgr);
	// The notices of a save are read before the match has a view.
	if (!mgr || !Field<int>(n, kNoticeShown) || !*reinterpret_cast<void **>(addr::kZoomMapGlobal)) return;
	int box[4], rect[4];
	ScrollBox(n, Field<int>(n, kNoticePlace), Field<int>(n, kNoticePlace + 4), box);
	memcpy(rect, n + kVisualRect, sizeof(rect));
	rect[0] = (std::min)(rect[0], box[0]);
	rect[1] = (std::min)(rect[1], box[1]);
	rect[2] = (std::max)(rect[2] + 1, box[2]);
	rect[3] = (std::max)(rect[3] + 1, box[3]);
	reinterpret_cast<SetRect_t>(addr::kVisibleSetRect)(notice, nullptr, rect);
	memcpy(n + kVisualDrawn, rect, sizeof(rect));
	reinterpret_cast<Invalidate_t>(addr::kVisibleMgrInvalidateRect)(mgr, nullptr, rect);
}

// The cell of the scroll a notice is at, or -1 with none.
int ScrollCell(const char *notice)
{
	const char *mgr = static_cast<const char *>(reinterpret_cast<GetUi_t>(addr::kGetNotificationMgr)());
	void *scroll = mgr ? Field<void *>(mgr, kManagerScroll) : nullptr, *os = *reinterpret_cast<void **>(addr::kWinOs);
	if (!scroll || !os || !Field<int>(notice, kNoticeShown)) return -1;
	const auto ask = [](void *object, int slot) { return reinterpret_cast<Count_t>((*static_cast<void ***>(object))[slot])(object); };
	const int cell = static_cast<int>(static_cast<unsigned>(ask(os, kSlotTime) - Field<int>(notice, kNoticeSince)) / kScrollCellMs);
	return cell >= 0 && cell < ask(scroll, kSlotRows) * ask(scroll, kSlotCells) ? cell : -1;
}

std::vector<uint16_t> g_under, g_onBlack;

// The edges and the shadow of the scroll are see-through, and the game mixes them with what the picture has: over the key, a black border.
// Drawn over black and over white, the two tell how see-through each pixel is.
void __fastcall HookNoticeDraw(void *notice, void *edx, void *dc, int x, int y)
{
	const char *n = static_cast<const char *>(notice);
	int box[4], cell = g_painting ? ScrollCell(n) : -1;
	Darkened d;
	if (cell >= 0) {
		ScrollBox(n, x, y, box);
		d = DarkenedPart(dc, box[0], box[1], box[2] - 1, box[3] - 1);
	}
	if (!d.bitmap) {
		g_origNoticeDraw(notice, edx, dc, x, y);
		return;
	}
	const size_t width = static_cast<size_t>(d.x1 - d.x0 + 1);
	g_under.resize(width * (d.y1 - d.y0 + 1));
	g_onBlack.resize(g_under.size());
	const auto at = [&](int py) { return static_cast<size_t>(py - d.y0) * width; };
	const auto ground = [&](uint16_t colour) {
		EachRow(d, [&](uint16_t *row, int py) {
			for (size_t i = 0; i < width; i++) {
				const uint16_t under = g_under[at(py) + i];
				row[d.x0 + i] = under & kWorldKeyShade ? colour : under;
			}
		});
	};
	EachRow(d, [&](const uint16_t *row, int py) { memcpy(&g_under[at(py)], row + d.x0, width * sizeof(uint16_t)); });
	// Both have to be the same cell of it.
	for (int tries = 0; tries < 3; tries++) {
		ground(0);
		g_origNoticeDraw(notice, edx, dc, x, y);
		EachRow(d, [&](const uint16_t *row, int py) { memcpy(&g_onBlack[at(py)], row + d.x0, width * sizeof(uint16_t)); });
		ground(0x7fff);
		g_origNoticeDraw(notice, edx, dc, x, y);
		const int now = ScrollCell(n);
		if (now == cell) break;
		cell = now;
	}
	EachRow(d, [&](uint16_t *row, int py) {
		for (size_t i = 0; i < width; i++) {
			const uint16_t under = g_under[at(py) + i];
			if (under & kWorldKeyShade) row[d.x0 + i] = SeeThroughPixel(g_onBlack[at(py) + i], row[d.x0 + i], under);
		}
	});
}

// The scoreboard of F4 goes to the bottom right corner of the view, where the minimap is until it is moved: it goes over it. The game makes room
// for its own text: ours has its size.
void __fastcall HookScoreLayout(char *score)
{
	g_origScoreLayout(score);
	int rect[4], w = 0, h = 0;
	memcpy(rect, score + kVisualDrawn, sizeof(rect));
	// Without its place in the games that have none.
	if (rect[2] <= rect[0] || !ScoreboardSize(w, h)) return;
	const int *view = reinterpret_cast<const int *>(*reinterpret_cast<const char **>(addr::kVisibleMgr) + kViewRect);
	rect[3] = view[3] - WorldZoomCornerTaken(w, h);
	rect[2] = view[2];
	rect[0] = rect[2] - w;
	rect[1] = rect[3] - h;
	memcpy(score + kScoreText, rect, 2 * sizeof(int));
	memcpy(score + kScoreEntryPlace, rect, 2 * sizeof(int));
	reinterpret_cast<SetRect_t>(addr::kVisibleSetRect)(score, nullptr, rect);
	memcpy(score + kVisualDrawn, rect, sizeof(rect));
	reinterpret_cast<Reposition_t>(addr::kZEntryReposition)(score + kScoreEntry);
}

// In place of the game's list. The big map of the classic way of playing asks for it at a point of its own.
void __fastcall HookDrawScores(char *score, void *, void *dc, const int *point)
{
	if (!dc || !point || Field<int>(score, kVisualHidden)) return;
	int w = 0, h = 0;
	if (!ScoreboardSize(w, h)) return;
	Darkened d = PartOf(dc, point[0], point[1], point[0] + w - 1, point[1] + h - 1);
	const char *c = static_cast<const char *>(dc);
	// Only where the picture is being painted: anywhere else it already has the scoreboard, and its edges would go over themselves.
	d.x0 = std::max(d.x0, Field<int>(c, kDcClip));
	d.y0 = std::max(d.y0, Field<int>(c, kDcClip + 4));
	d.x1 = std::min(d.x1, Field<int>(c, kDcClip + 8));
	d.y1 = std::min(d.y1, Field<int>(c, kDcClip + 12));
	if (!d.bitmap || d.x0 > d.x1 || d.y0 > d.y1) return;
	const unsigned handle = Field<unsigned>(static_cast<const char *>(d.bitmap), 4);
	const PixelPtr_t pixel = reinterpret_cast<PixelPtr_t>((*static_cast<void ***>(d.bitmap))[kSlotPixelPtr]);
	static std::vector<uint16_t *> rows;
	rows.clear();
	reinterpret_cast<MemLock_t>(addr::kMemLock)(handle);
	for (int y = d.y0; y <= d.y1; y++) rows.push_back(pixel(d.bitmap, nullptr, 0, y));
	ScoreboardPaint(rows, d.x0, d.y0, d.x1, d.y1, point[0] + Field<int>(c, kDcOrigin), point[1] + Field<int>(c, kDcOrigin + 4));
	reinterpret_cast<MemUnlock_t>(addr::kMemUnlock)(handle);
}

std::mutex g_boxLock;
bool g_boxOn = false;
int g_box[4] = {};

// An effect made by its class's name (the smoke and the blast of a catapult's stone) is born at (100, 100) with its animation about to
// start from there, and is then taken to its place. The game starts it again from that place only when it has a visual: one out of the
// game's view went back to (100, 100) when its animation began, and the far view showed all of them in the corner of the map.
void __fastcall HookFeedbackSetPosition(char *effect, void *edx, const int *point, int redraw, int show)
{
	g_origFeedbackSetPosition(effect, edx, point, redraw, show);
	if (!show || Field<void *>(effect, kObjVisual) || Field<int>(effect, kObjAnim) < 0 || Field<int>(effect, kObjState) < kStandingStates) return;
	reinterpret_cast<StartAnimation_t>(addr::kStartAnimation)(effect, nullptr, Field<int>(effect, kObjAnim), -1, -1, -1, -1, 0, 0);
}

SetAnimFrame_t g_origSetAnimFrame = nullptr;
void __fastcall HookSetAnimFrame(void *visual, void *, int state, int direction, const int *point)
{
	SetStillState(g_origSetAnimFrame, visual, state, direction, point);
}

template <class D, class O> bool Hook(uintptr_t at, D detour, O *orig, const char *name)
{
	if (HookFunction(at, detour, orig)) return true;
	LogE("render", "world: %s could not be hooked", name);
	return false;
}
}

void InstallWorldHooks(bool knownExe)
{
	if (!knownExe) return;
	bool ok = Hook(addr::kVisibleMgrRenderToDC, &HookRenderToDC, &g_origRenderToDC, "CVXVisibleMgr::RenderToDC");
	ok = Hook(addr::kTerrainDrawCache, &HookDrawCache, &g_origDrawCache, "CVXTerrain::DrawCache") && ok;
	ok = Hook(addr::kTerrainRenderRect, &HookRenderLand, &g_origRenderLand, "CVXTerrain::RenderRect") && ok;
	ok = Hook(addr::kVisibleEntityDraw, &HookEntityDraw, &g_origEntityDraw, "CVXVisibleEntity::Draw") && ok;
	ok = Hook(addr::kVisibleObjDraw, &HookObjDraw, &g_origObjDraw, "CVXVisibleObj::Draw") && ok;
	ok = Hook(addr::kVisibleMgrDrawHealthBars, &HookDrawBars, &g_origDrawBars, "CVXVisibleMgr::DrawHealthBars") && ok;
	ok = Hook(addr::kMapViewOnMouse, &HookOnMouse, &g_origOnMouse, "CVXMapView::OnMouse") && ok;
	ok = Hook(addr::kZoomMapShow, &HookShow, &g_origShow, "CVXZoomMap::Show") && ok;
	ok = Hook(addr::kBoxSelect, &HookBoxSelect, &g_origBoxSelect, "CSelectionManager::BoxSelect") && ok;
	ok = Hook(addr::kDcDrawRectPattern, &HookDrawRectPattern, &g_origDrawRectPattern, "CDC::DrawRectPattern") && ok;
	ok = Hook(addr::kDarkFrameDraw, &HookDarkFrame, &g_origDarkFrame, "CUIDarkFrame::Draw") && ok;
	ok = Hook(addr::kDarkenRect, &HookDarkenRect, &g_origDarkenRect, "DarkenRectRgb555") && ok;
	ok = Hook(addr::kPauseMenuBackground, &HookPauseBackground, &g_origPauseBackground, "CVXUIPauseMenu::DrawBackground") && ok;
	Hook(addr::kWorldDropTargetOnDrop, &HookItemDrop, &g_origItemDrop, "CVXWorldDropTarget::OnDrop");
	Hook(addr::kWorldDropTargetOnDragOver, &HookItemOver, &g_origItemOver, "CVXWorldDropTarget::OnDragOver");
	InstallMapCursor();
	Hook(addr::kShowRolloverText, &HookRolloverText, &g_origRolloverText, "ShowRolloverText");
	Hook(addr::kUpdatePlacementPreview, &HookPreview, &g_origPreview, "CSelectionManager::UpdatePlacementPreview");
	Hook(addr::kFeedbackSetPosition, &HookFeedbackSetPosition, &g_origFeedbackSetPosition, "CVXFeedback::SetPosition");
	Hook(addr::kVisibleEntitySetAnimFrame, &HookSetAnimFrame, &g_origSetAnimFrame, "CVXVisibleEntity::SetAnimFrame");
	Hook(addr::kNotificationMsgUpdateRect, &HookNoticeRect, &g_origNoticeRect, "CNotificationMsg::UpdateRect");
	Hook(addr::kNotificationMsgDrawAt, &HookNoticeDraw, &g_origNoticeDraw, "CNotificationMsg::DrawAt");
	Hook(addr::kScoreVisibleRelayout, &HookScoreLayout, &g_origScoreLayout, "CVXScoreVisible::Relayout");
	Hook(addr::kScoreVisibleDraw, &HookDrawScores, &g_origDrawScores, "CVXScoreVisible::DrawScores");
	ok = Hook(addr::kMapDtor, &HookMapDtor, &g_origMapDtor, "CVXMap::~CVXMap") && ok;
	g_ready = ok;
	if (ok) {
		TakeWheel();
		LoadCurtainBeforeMatch(&WorldZoomMatchLoaded);
		LoadCurtainOnMatchEnd(&WorldZoomMatchOver);
		LoadCurtainOnViewAgain(&WorldZoomViewAgain);
	}
	LogAt(ok ? kLogInfo : kLogError, "render", "continuous zoom: the game's world %s", ok ? "can be silenced" : "can NOT be silenced; the zoom stays off");
}

void WorldScoreboardPlace()
{
	__try {
		reinterpret_cast<RefreshScores_t>(addr::kRefreshTeamStatus)();
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		static bool warned = false;
		if (!warned) LogE("render", "world: ERROR placing the scoreboard again; it goes to its place with its next change");
		warned = true;
	}
}

const short *WorldItemDropPoint()
{
	return g_item.drop ? g_item.local : nullptr;
}

bool WorldHooksReady()
{
	return g_ready;
}

void WorldSilenceSet(bool on)
{
	if (on == g_silence) return;
	if (on && !g_ready) return;
	g_silence = on;
	char *mgr = *reinterpret_cast<char **>(addr::kVisibleMgr);
	__try {
		if (mgr) reinterpret_cast<Invalidate_t>(addr::kVisibleMgrInvalidateRect)(mgr, nullptr, reinterpret_cast<int *>(mgr + kViewRect));
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		LogW("render", "world: invalidating the game's view faulted");
	}
	LogI("render", "world: the game's own world %s", on ? "is no longer drawn" : "is drawn again");
}

void WorldSilenceDrop()
{
	if (!g_silence) return;
	g_silence = false;
	LogI("render", "world: the game's own world is drawn again");
}

void WorldSilenceRefreshLand(void *terrain)
{
	if (!g_landStale || !g_origRenderLand || !Field<void *>(terrain, kLandPicture)) return;
	g_landStale = false;
	int rect[4];
	memcpy(rect, static_cast<char *>(terrain) + kLandRect, sizeof(rect));
	g_origRenderLand(terrain, nullptr, rect);
}

bool WorldSilenceOn()
{
	return g_silence;
}

bool WorldSilencePainting()
{
	return g_painting > 0;
}

void WorldSilenceSetKey(uint16_t raw)
{
	g_key = raw;
}

uint16_t WorldSilenceKey()
{
	return g_key.load();
}

namespace {
// The game's box while it is open: the visible manager's first 16 bytes (BoxSelect's rectangle, projected, inclusive).
bool ReadBox(int box[4])
{
	__try {
		const char *selection = *reinterpret_cast<const char **>(addr::kSelectionManager);
		const int *mgr = *reinterpret_cast<const int **>(addr::kVisibleMgr);
		if (!selection || !mgr || !Field<int>(selection, kManagerBoxOpen) || mgr[0] > mgr[2] || mgr[1] > mgr[3]) return false;
		memcpy(box, mgr, 4 * sizeof(int));
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}
}

void WorldSelectionBoxRead()
{
	int box[4] = {};
	const bool on = WorldZoomCameraOn() && !g_mapPress.still && ReadBox(box);
	std::lock_guard<std::mutex> lock(g_boxLock);
	g_boxOn = on;
	if (on) memcpy(g_box, box, sizeof(box));
}

namespace {
// The game's release of the left button, where its mouse is.
void ReleaseBox()
{
	char *selection = *reinterpret_cast<char **>(addr::kSelectionManager);
	const char *mgr = *reinterpret_cast<const char **>(addr::kVisibleMgr);
	if (!selection || !mgr) return;
	const short local[2] = {static_cast<short>(Field<int>(selection, kManagerPoint) - Field<int>(mgr, kViewRect)),
		static_cast<short>(Field<int>(selection, kManagerPoint + 4) - Field<int>(mgr, kViewRect + 4))};
	uint32_t packed = 0;
	memcpy(&packed, local, sizeof(packed));
	HandleOverNothing(selection, reinterpret_cast<SelectionMessage_t>((*reinterpret_cast<void ***>(selection))[2]), kLeftUp, packed);
	g_mapPress = MapPress();
	WorldSelectionBoxRead();
}

bool BoxOpen()
{
	const char *selection = *reinterpret_cast<const char **>(addr::kSelectionManager);
	return selection && Field<int>(selection, kManagerBoxOpen);
}
}

void WorldSelectionBoxFinish()
{
	if (!WorldZoomCameraOn() || !BoxOpen()) return;
	ReleaseBox();
	g_releaseSpent = true;
}

void WorldSelectionBoxTick()
{
	// A release that never came (it was over another window) leaves the box open.
	static DWORD upSince = 0;
	const bool down = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON)) & 0x8000) != 0;
	if (down || !WorldZoomCameraOn() || !BoxOpen()) upSince = 0;
	else if (!upSince) upSince = GetTickCount() | 1;
	else if (GetTickCount() - upSince >= 250) {
		upSince = 0;
		LogI("controls", "selection box: its button came up out of the game, ended");
		ReleaseBox();
	}
	WorldSelectionBoxRead();
}

bool WorldSelectionBox(float out[4])
{
	std::lock_guard<std::mutex> lock(g_boxLock);
	if (!g_boxOn) return false;
	for (int i = 0; i < 4; i++) out[i] = static_cast<float>(g_box[i]);
	return true;
}
