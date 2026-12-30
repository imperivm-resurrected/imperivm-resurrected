// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/mapcursor.h"

#include <cstring>

#include "addr/script.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/worldzoom.h"
#include "game/zoomheroes.h"

namespace {
typedef char *(__cdecl *PickAt_t)(const uint32_t *point);
typedef char *(__fastcall *UpdateHover_t)(char *manager, void *edx, const uint32_t *point);
// The rectangle of the hint (-1 for each side: by the object or the point) and whether Ctrl is down.
typedef void(__fastcall *UpdateCursor_t)(char *manager, void *edx, int left, int top, int right, int bottom, int ctrl);
typedef void(__fastcall *SelectSimilar_t)(char *manager);
typedef void(__cdecl *SetCursor_t)(const char *name);
typedef void(__cdecl *CloseHint_t)();
typedef void(__fastcall *OnMessage_t)(char *manager, void *edx, unsigned message, unsigned point, unsigned wheel);
typedef int(__fastcall *UnderMouse_t)(void *window, void *edx, int deep);
typedef void(__stdcall *ScreenToMap_t)(unsigned *out, const unsigned *in);

PickAt_t g_origPickAt = nullptr;
UpdateHover_t g_origUpdateHover = nullptr;
UpdateCursor_t g_origUpdateCursor = nullptr;
SelectSimilar_t g_origSelectSimilar = nullptr;
SetCursor_t g_origSetCursor = nullptr;

// CSelectionManager: the projected point under the mouse and the same on the map, the object there, the head of the list (std::list of
// handles) of what is selected and the order that waits for its target.
const ptrdiff_t kManagerPoint = 0x1c, kManagerMapPoint = 0x24, kManagerHover = 0x3c, kManagerSelected = 0x108, kManagerArmed = 0x11c;
// CVXMapObj: its handle and its flags.
const ptrdiff_t kObjHandle = 8, kObjFlags = 0x2c;
const unsigned kFlagBuilding = 0x800000;
// CWindow: its slot that tells whether the mouse is over it, and what holds the map view's mouse (+0x20).
const int kSlotUnderMouse = 0x40 / 4;
const ptrdiff_t kViewHeld = 0x20;
const char kPlainCursor[] = "default";
// The message the game's timer sends the manager every 400 ms.
const unsigned kMsgLookAtCursor = 0x17050014;

// Inside the game's UpdateCursorAtMouse, and the cursor it asked for (empty: none).
bool g_deciding = false;
char g_asked[32] = {};
// The cursor there is was put by UpdateCursorAtMouse, and how many times something else put one.
bool g_ours = false;
uint64_t g_others = 0;
// The object under the mouse the manager was last given, and its handle then.
const char *g_hover = nullptr;
uint16_t g_hoverHandle = 0;

template <class Work> void EachSelected(const char *manager, const Work &work)
{
	struct Node {
		Node *next, *prev;
		uint16_t handle;
	};
	const Node *head = Field<const Node *>(manager, kManagerSelected);
	int guard = 0;
	for (const Node *n = head ? head->next : nullptr; n && n != head && guard < 0xffff; n = n->next, guard++) work(n->handle);
}

// Only the selection manager's own point: the editor and what is dragged look for their object as the game does.
bool PicksOurs(const uint32_t *point, char **object)
{
	const char *manager = *reinterpret_cast<const char **>(addr::kSelectionManager);
	return manager && reinterpret_cast<const char *>(point) == manager + kManagerPoint && WorldZoomPick(object);
}

char *__cdecl HookPickAt(const uint32_t *point)
{
	char *object = nullptr;
	return PicksOurs(point, &object) ? object : g_origPickAt(point);
}

char *__fastcall HookUpdateHover(char *manager, void *edx, const uint32_t *point)
{
	char *object = nullptr;
	if (PicksOurs(point, &object)) *reinterpret_cast<char **>(manager + kManagerHover) = object;
	else object = g_origUpdateHover(manager, edx, point);
	g_hover = object;
	g_hoverHandle = object ? Field<uint16_t>(object, kObjHandle) : 0;
	return object;
}

// The game keeps a bare pointer to the object under the mouse and a double click follows it as the first click left it: when that object
// died between the two, the game read memory it had freed and crashed. A dead object has given its handle back: nothing is under the mouse.
void __fastcall HookSelectSimilar(char *manager)
{
	const char *hover = Field<const char *>(manager, kManagerHover);
	if (hover && (hover != g_hover || reinterpret_cast<const char *const *>(addr::kHandleTable)[g_hoverHandle] != hover)) {
		*reinterpret_cast<char **>(manager + kManagerHover) = nullptr;
		LogI("game", "map cursor: a double click on an object that had just died (handle %u) left alone", g_hoverHandle);
	}
	g_origSelectSimilar(manager);
}

void PointUnderMouse(char *manager)
{
	int point[2];
	if (!WorldZoomPointer(point)) return;
	const unsigned on[2] = {static_cast<unsigned>(point[0]), static_cast<unsigned>(point[1])};
	unsigned at[2] = {};
	reinterpret_cast<ScreenToMap_t>(addr::kScreenToMap)(at, on);
	memcpy(manager + kManagerPoint, on, sizeof(on));
	memcpy(manager + kManagerMapPoint, at, sizeof(at));
}

// The mouse is over the map itself: over the interface the cursor is that window's.
bool MouseOnMap()
{
	char *view = *reinterpret_cast<char **>(addr::kMapView);
	return view && (*reinterpret_cast<UnderMouse_t **>(view))[kSlotUnderMouse](view, nullptr, 0) && !Field<int>(view, kViewHeld);
}

// With no order waiting: a building that is selected itself.
bool OverItself(const char *manager)
{
	const char *object = Field<const char *>(manager, kManagerHover);
	if (!object || Field<const void *>(manager, kManagerArmed) || !(Field<unsigned>(object, kObjFlags) & kFlagBuilding)) return false;
	const uint16_t handle = Field<uint16_t>(object, kObjHandle);
	bool selected = false;
	EachSelected(manager, [&](uint16_t h) { selected = selected || h == handle; });
	return selected;
}

void __cdecl HookSetCursor(const char *name)
{
	if (g_deciding) {
		strncpy_s(g_asked, name ? name : kPlainCursor, _TRUNCATE);
		return;
	}
	g_ours = false;
	g_others++;
	// Over a hero of the big map, the order it would get.
	const char *aim = ZoomHeroesAimCursor();
	g_origSetCursor(aim ? aim : name);
}

void __fastcall HookUpdateCursor(char *manager, void *edx, int left, int top, int right, int bottom, int ctrl)
{
	if (g_deciding || !MouseOnMap()) {
		g_origUpdateCursor(manager, edx, left, top, right, bottom, ctrl);
		return;
	}
	PointUnderMouse(manager);
	g_asked[0] = 0;
	g_deciding = true;
	g_origUpdateCursor(manager, edx, left, top, right, bottom, ctrl);
	g_deciding = false;
	const bool itself = g_asked[0] && strcmp(g_asked, kPlainCursor) != 0 && OverItself(manager);
	if (itself) reinterpret_cast<CloseHint_t>(addr::kCloseRolloverText)();
	if (!g_asked[0] && !g_ours) return;
	g_ours = true;
	g_origSetCursor(g_asked[0] && !itself ? g_asked : kPlainCursor);
}

template <class D, class O> bool Hook(uintptr_t at, D detour, O *orig, const char *name)
{
	if (HookFunction(at, detour, orig)) return true;
	LogE("game", "map cursor: %s could not be hooked", name);
	return false;
}
}

bool InstallMapCursor()
{
	bool ok = Hook(addr::kPickScriptObjAt, &HookPickAt, &g_origPickAt, "PickScriptObjAt");
	ok = Hook(addr::kUpdateHoverObject, &HookUpdateHover, &g_origUpdateHover, "CSelectionManager::UpdateHoverObject") && ok;
	// It needs the other one, which notes the object's handle.
	ok = ok && Hook(addr::kSelectSimilarOrArmy, &HookSelectSimilar, &g_origSelectSimilar, "CSelectionManager::SelectSimilarOrArmy");
	// The second needs the first: it takes the cursor's name from it.
	return Hook(addr::kSetCursorByName, &HookSetCursor, &g_origSetCursor, "SetCursorByName") &&
		Hook(addr::kUpdateCursorAtMouse, &HookUpdateCursor, &g_origUpdateCursor, "CSelectionManager::UpdateCursorAtMouse") && ok;
}

uint64_t MapCursorState()
{
	const char *manager = *reinterpret_cast<const char **>(addr::kSelectionManager);
	if (!manager) return 0;
	uint64_t state = 1469598103934665603ull;
	const auto add = [&](uint64_t v) { state = (state ^ v) * 1099511628211ull; };
	add(reinterpret_cast<uintptr_t>(Field<const void *>(manager, kManagerArmed)));
	EachSelected(manager, add);
	add(g_others);
	return state;
}

void MapCursorRefresh(bool hint)
{
	char *manager = *reinterpret_cast<char **>(addr::kSelectionManager);
	if (!manager || !g_origUpdateCursor) return;
	reinterpret_cast<OnMessage_t>(addr::kSelectionOnMessage)(manager, nullptr, kMsgLookAtCursor, 0, 0);
	if (!hint) reinterpret_cast<CloseHint_t>(addr::kCloseRolloverText)();
}
