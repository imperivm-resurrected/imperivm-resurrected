// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "addr/script.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/herokeys.h"
#include "game/itemuse.h"

namespace {
typedef int(__cdecl *IsDemoPlayback_t)();
typedef void(__cdecl *CloseRollover_t)();
typedef int(__fastcall *Self_t)(void *self);
typedef void(__fastcall *UpdateBars_t)(void *manager);
typedef void(__cdecl *SwitchTab_t)(int tab, int backAfter);
typedef int(__fastcall *SendNotify_t)(void *self, void *edx, int target, unsigned message, int a, int b, int delay);
typedef void(__fastcall *ItemClick_t)(void *bag, void *edx, unsigned index, unsigned how);
typedef void(__fastcall *BagMouse_t)(void *bag, void *edx, unsigned message, short *at);
typedef void *(__fastcall *BeginDrag_t)(void *target, void *edx, short *at);
typedef void(__fastcall *ItemRect_t)(void *bag, void *edx, short *rect, unsigned index);

ItemClick_t g_origItemClick = nullptr;
BagMouse_t g_origBagMouse = nullptr;
BeginDrag_t g_origBeginDrag = nullptr;

// CWindow.
const ptrdiff_t kParent = 0x0c, kRect = 0x10, kNext = 0x18, kFirstChild = 0x20, kFlags = 0x28;
const unsigned kVisible = 2;
const int kSlotId = 0x1c / 4, kSlotSendNotify = 0x6c / 4;
// CVXUIHeroSkills and its icons.
const ptrdiff_t kIcons = 0x6c, kIconSkill = 0x58, kIconLevel = 0x5c, kIconCanImprove = 0x60;
const int kIconCount = 25;
const unsigned kMaxLevel = 10, kImproveSkill = 0x1700ffc3;
// CVXUIInventory: a list of its items and where their icons stand in it.
const ptrdiff_t kBagIconTop = 0x5c, kBagIconHeight = 0x98, kBagItems = 0xa0, kBagCount = 0xa4, kBagFilter = 0xac, kNodeItem = 0x2c;
const int kMostItems = 64, kMostWindows = 4096;
// The item's class, and which scripts of use it has (on its own, on an object, on a place).
const ptrdiff_t kItemClass = 0x24, kItemScripts = 0x1d8;
const unsigned kUseScripts = 7, kUseOnItsOwn = 1;
// The text of the first of them: a std::string's characters, or where they are, its size and its room.
const ptrdiff_t kUseText = 0xe0, kUseTextSize = 0xf0, kUseTextRoom = 0xf4;
const unsigned kMostText = 0x10000;
// CSelectionManager's selection and the objects in it.
const ptrdiff_t kSelection = 0xf0, kSelectionList = 0x18, kSelectionCount = 0x1c, kNodeHandle = 8, kObjHandle = 8, kObjFlags = 0x2c;
const unsigned kFlagUnit = 0x400000, kFlagHero = 0x1000000;
const ptrdiff_t kGameLocked = 0x22c;
const int kPlaying = 1;
// The two tabs of a hero's bar; the game's button leaves the skills' one open this long.
const int kItemsTab = 0, kSkillsTab = 1, kSkillsTabMs = 20000;

// What the mouse did on an icon of the bag.
const unsigned kClick = 0, kCtrlClick = 1, kDoubleClick = 8, kLeftDown = 0x111;

template <class T> T &Field(void *p, ptrdiff_t at) { return *reinterpret_cast<T *>(static_cast<char *>(p) + at); }

struct Icon {
	char *window;
	int index;
	RECT r;
	bool usable;
};

char *Object(uint16_t handle) { return handle == 0xffff ? nullptr : reinterpret_cast<char **>(addr::kHandleTable)[handle]; }

// The window and those it is in, but for the desktop.
bool Shown(char *window)
{
	for (; Field<char *>(window, kParent); window = Field<char *>(window, kParent)) {
		if (!(Field<unsigned>(window, kFlags) & kVisible)) return false;
	}
	return true;
}

// The first object selected when the local player may give it orders, or null.
char *Commanded()
{
	char *game = *reinterpret_cast<char **>(addr::kGame), *manager = *reinterpret_cast<char **>(addr::kSelectionManager);
	if (!game || !manager || reinterpret_cast<IsDemoPlayback_t>(addr::kIsDemoPlayback)()) return nullptr;
	char *player = Field<char *>(game, layout::kGameLocalPlayer);
	if (!player || Field<int>(player, layout::kPlayerState) != kPlaying) return nullptr;
	char *selection = manager + kSelection;
	if (!Field<int>(selection, kSelectionCount) || !reinterpret_cast<Self_t>(addr::kSelectionControllable)(selection)) return nullptr;
	char *node = *Field<char **>(selection, kSelectionList);
	return Object(Field<uint16_t>(node, kNodeHandle));
}

int ReadSkills(Icon *out)
{
	char *hero = Commanded(), *panel = *reinterpret_cast<char **>(addr::kHeroSkillsPanel);
	if (!hero || !(Field<unsigned>(hero, kObjFlags) & kFlagHero) || !panel || !Shown(panel)) return 0;
	int n = 0;
	for (int i = 0; i < kIconCount; i++) {
		char *icon = Field<char *>(panel, kIcons + 4 * i);
		if (!icon || !(Field<unsigned>(icon, kFlags) & kVisible)) continue;
		const short *r = &Field<short>(icon, kRect);
		out[n++] = {icon, 0, {r[0], r[1], r[2] + 1, r[3] + 1}, Field<int>(icon, kIconCanImprove) && Field<unsigned>(icon, kIconLevel) < kMaxLevel};
	}
	return n;
}

// The bag on the screen that has something: a window of the bar the skills are in.
char *ShownBag(char *window, int &left)
{
	for (; window && left-- > 0; window = Field<char *>(window, kNext)) {
		if (!(Field<unsigned>(window, kFlags) & kVisible)) continue;
		if (Field<uintptr_t>(window, 0) == addr::kInventoryVtable) {
			// What it had stays in its list for a while after its tab closes.
			if (Field<int>(window, kBagCount) > 0 && reinterpret_cast<Self_t>(addr::kInfoBarFilterActive)(window + kBagFilter)) return window;
			continue;
		}
		if (char *bag = ShownBag(Field<char *>(window, kFirstChild), left)) return bag;
	}
	return nullptr;
}

bool OnlyDiscards(const std::string &script)
{
	static std::map<std::string, bool> known;
	if (known.size() > 1024) known.clear();
	const auto it = known.find(script);
	return it != known.end() ? it->second : known[script] = ItemUseOnlyDiscards(script);
}

// What using this item does, by its class: nothing, something, or only leave its bearer without it.
enum class Use { kNone, kActs, kDiscards };

Use UseOf(char *kind)
{
	const unsigned scripts = Field<unsigned>(kind, kItemScripts) & kUseScripts;
	if (!scripts) return Use::kNone;
	const unsigned size = Field<unsigned>(kind, kUseTextSize);
	if (scripts != kUseOnItsOwn || size > kMostText) return Use::kActs;
	const char *text = Field<unsigned>(kind, kUseTextRoom) < 16 ? kind + kUseText : Field<char *>(kind, kUseText);
	return OnlyDiscards(std::string(text, size)) ? Use::kDiscards : Use::kActs;
}

int ReadItems(Icon *out)
{
	char *hero = Commanded(), *panel = *reinterpret_cast<char **>(addr::kHeroSkillsPanel);
	if (!hero || !(Field<unsigned>(hero, kObjFlags) & kFlagUnit) || !panel) return 0;
	char *bar = Field<char *>(panel, kParent);
	int windows = kMostWindows;
	char *bag = bar && Shown(bar) ? ShownBag(Field<char *>(bar, kFirstChild), windows) : nullptr;
	if (!bag) return 0;
	int n = 0, index = 0;
	char *head = Field<char *>(bag, kBagItems);
	for (char *node = Field<char *>(head, 0); node != head && index < kMostItems; node = Field<char *>(node, 0), index++) {
		char *item = Object(Field<uint16_t>(node, kNodeItem)), *kind = item ? Field<char *>(item, kItemClass) : nullptr;
		if (!kind || UseOf(kind) != Use::kActs) continue;
		// Only its sides: the game leaves the bag's top out of the other two.
		short r[4];
		reinterpret_cast<ItemRect_t>(addr::kQueueItemRect)(bag, nullptr, r, static_cast<unsigned>(index));
		const int top = Field<short>(bag, kRect + 2) + Field<int>(bag, kBagIconTop);
		out[n++] = {bag, index, {r[0], top, r[2] + 1, top + Field<int>(bag, kBagIconHeight)}, true};
	}
	return n;
}

int Read(HeroKeyKind kind, Icon *out)
{
	__try {
		return kind == kHeroSkill ? ReadSkills(out) : ReadItems(out);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}

const int kMostIcons = std::max(kIconCount, kMostItems);

// The icons of the panel, from the left.
std::vector<Icon> Icons(HeroKeyKind kind)
{
	Icon icons[kMostIcons];
	const int n = Read(kind, icons);
	std::vector<Icon> out(icons, icons + n);
	std::stable_sort(out.begin(), out.end(), [](const Icon &a, const Icon &b) { return a.r.left < b.r.left; });
	return out;
}

// Opens the tab of these icons, as its button does, when a hero is selected and the other one is open.
void OpenTab(HeroKeyKind kind)
{
	const int tab = kind == kHeroSkill ? kSkillsTab : kItemsTab;
	if (*reinterpret_cast<int *>(addr::kInfoBarTab) == tab) return;
	char *hero = Commanded();
	if (!hero || !(Field<unsigned>(hero, kObjFlags) & kFlagHero)) return;
	if (kind == kHeroSkill && reinterpret_cast<Self_t>(addr::kHeroAvailableSkillPoints)(hero) <= 0) return;
	reinterpret_cast<SwitchTab_t>(addr::kSwitchInfoBarTab)(tab, kind == kHeroSkill ? kSkillsTabMs : -1);
	reinterpret_cast<UpdateBars_t>(addr::kUpdateBarsVisibility)(*reinterpret_cast<void **>(addr::kSelectionManager));
}

// The bag uses an item with a double click or Ctrl and a click. Here one click does, unless the item was dragged and let go where it was.
bool g_dragged = false;

void __fastcall HookBagMouse(void *bag, void *edx, unsigned message, short *at)
{
	if (message == kLeftDown) g_dragged = false;
	g_origBagMouse(bag, edx, message, at);
}

void *__fastcall HookBeginDrag(void *target, void *edx, short *at)
{
	void *dragged = g_origBeginDrag(target, edx, at);
	if (dragged) g_dragged = true;
	return dragged;
}

// The handle of the item of the bag that using it would only take away; kNoItem for any other.
const uint16_t kNoItem = 0xffff;
uint16_t ThrownAway(void *bag, unsigned index)
{
	__try {
		if (index >= Field<unsigned>(bag, kBagCount)) return kNoItem;
		char *node = Field<char *>(Field<char *>(bag, kBagItems), 0);
		while (index--) node = Field<char *>(node, 0);
		const uint16_t handle = Field<uint16_t>(node, kNodeItem);
		char *item = Object(handle), *kind = item ? Field<char *>(item, kItemClass) : nullptr;
		return kind && UseOf(kind) == Use::kDiscards ? handle : kNoItem;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return kNoItem;
	}
}

uint16_t g_clicked = kNoItem;

// An item that works by being carried still takes the game's double click, both of them on it.
void __fastcall HookItemClick(void *bag, void *edx, unsigned index, unsigned how)
{
	if (how == kDoubleClick) {
		const uint16_t first = g_clicked;
		g_clicked = kNoItem;
		// The first click used any other item, and another one may be in its place by now.
		if (first == kNoItem || ThrownAway(bag, index) != first) return;
	}
	else if (how == kClick) {
		g_clicked = ThrownAway(bag, index);
		if (g_clicked == kNoItem && !g_dragged) how = kCtrlClick;
	}
	g_origItemClick(bag, edx, index, how);
}
}

std::vector<HeroKeySpot> HeroKeySpots()
{
	std::vector<HeroKeySpot> out;
	for (HeroKeyKind kind : {kHeroSkill, kHeroItem}) {
		const std::vector<Icon> icons = Icons(kind);
		for (size_t i = 0; i < icons.size(); i++) {
			if (icons[i].usable) out.push_back({kind, static_cast<int>(i), icons[i].r});
		}
	}
	return out;
}

void HeroKeyUse(HeroKeyKind kind, int index)
{
	OpenTab(kind);
	const std::vector<Icon> icons = Icons(kind);
	if (index < 0 || index >= static_cast<int>(icons.size()) || !icons[index].usable) return;
	const Icon &icon = icons[index];
	char *hero = Commanded();
	if (!hero || Field<int>(*reinterpret_cast<char **>(addr::kGame), kGameLocked)) return;
	if (kind == kHeroSkill) {
		// What the icon sends when its plus button is clicked.
		char *panel = Field<char *>(icon.window, kParent);
		const int target = reinterpret_cast<Self_t>((*reinterpret_cast<void ***>(panel))[kSlotId])(panel);
		reinterpret_cast<SendNotify_t>((*reinterpret_cast<void ***>(icon.window))[kSlotSendNotify])(icon.window, nullptr, target, kImproveSkill,
			Field<int>(icon.window, kIconSkill), Field<uint16_t>(hero, kObjHandle), 0);
		return;
	}
	(g_origItemClick ? g_origItemClick : reinterpret_cast<ItemClick_t>(addr::kInventoryItemClick))(icon.window, nullptr,
		static_cast<unsigned>(icon.index), kCtrlClick);
	// A click leaves the item's tooltip open.
	reinterpret_cast<CloseRollover_t>(addr::kCloseRolloverText)();
}

void InstallHeroKeys(bool knownExe)
{
	if (!knownExe) return;
	// Without these two a drag let go on its own icon would use the item.
	const bool ok = HookFunction(addr::kInventoryOnMouse, &HookBagMouse, &g_origBagMouse) &&
		HookFunction(addr::kInventoryBeginDrag, &HookBeginDrag, &g_origBeginDrag) &&
		HookFunction(addr::kInventoryItemClick, &HookItemClick, &g_origItemClick);
	LogAt(ok ? kLogInfo : kLogError, "controls", "items are used with %s", ok ? "one click" : "a double click: a hook failed");
}
