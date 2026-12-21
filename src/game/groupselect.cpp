// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/groupselect.h"

#define NOMINMAX
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "addr/script.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"

// CSelection::Add looks for the unit and for its hero in the whole list, so a selection of n units costs n*n. The box makes it twice for
// each move of the mouse (the box's own and the one shown), an order twice more and once again in every player's copy; and the units
// clicked on a building's bar went one by one through ApplySelection, which makes all of it again for each: n*n*n.
//
// Here the handles in the list are marked in a table while one of those goes on, ApplySelection is the mod's, and the units of a bar are
// applied once, at the end. The player's copy is part of the simulation: what gets in and its order are the game's own, and the first
// answers and some of the later ones are compared with the list.
namespace {
const unsigned kFirstChecks = 1000, kCheckEvery = 1024;
const DWORD kReportMs = 30000;

template <class T> T &At(void *p, size_t offset) { return *reinterpret_cast<T *>(static_cast<char *>(p) + offset); }

// CSelection: its level (units, or buildings and the like), its kind, whether it is the player's own, the player, and two lists with their
// head node and size: the handles and their classes.
const size_t kSelLevel = 4, kSelKind = 8, kSelOwn = 0xc, kSelPlayer = 0x10, kSelHandles = 0x14, kSelHead = 0x18, kSelSize = 0x1c, kSelClassHead = 0x24;
const int kLevelUnits = 3, kKindMixed = 3;
// CSelectionManager: the bars are out of date, a message to make them again is on its way, the selection, the box's, and both together.
const size_t kMgrStale = 4, kMgrPosted = 8, kMgrSelection = 0x6c, kMgrBox = 0x98, kMgrShown = 0xf0;
// CVXMapObj and CVXScriptObj.
const size_t kObjVisual = 0x18, kObjFlags = 0x2c, kObjClass = 0x3c, kObjPlayer = 0x70, kObjSelectedAs = 0x144, kObjHero = 0x170;
const uint32_t kFlagSelected = 0x10000, kFlagUnit = 0x400000, kFlagBuilding = 0x800000, kFlagHero = 0x1000000;
const uint16_t kNoHandle = 0xffff;
// CVXSettlement: the gold it owes.
const size_t kSettlementLoan = 0xec;
// CVXPlayer: its number, and what it lets each other player do.
const size_t kPlayerIndex = 8, kPlayerRights = 0x24;
const int kSlotSetFlags = 0x44 / 4, kSlotClearFlags = 0x48 / 4, kSlotIsDead = 0x50 / 4, kSlotInvalidate = 0x60 / 4, kSlotShowSelected = 0xd4 / 4;
const int kSlotPost = 0x20 / 4, kSlotClock = 0x5c / 4;
const uint32_t kMsgRebuildBars = 0x17050013;

struct Node {
	Node *next, *prev;
	union {
		uint16_t handle;
		void *cls;
	};
};

typedef void(__fastcall *Add_t)(void *selection, void *edx, const uint16_t *handle);
typedef void(__fastcall *AddAll_t)(void *selection, void *edx, void *from);
typedef void(__fastcall *Call_t)(void *self);
typedef void(__fastcall *SelectInRect_t)(void *functor, void *edx, int left, int top, int right, int bottom);
typedef void(__fastcall *Apply_t)(void *manager, void *edx, int now, int always);
typedef void(__cdecl *ObjCall_t)(void *object);
typedef void(__fastcall *Flags_t)(void *object, void *edx, uint32_t flags);
typedef void(__fastcall *Show_t)(void *object, void *edx, int on);
typedef int(__fastcall *Query_t)(void *self);
typedef void *(__fastcall *KindOf_t)(void *self, void *edx, const char *name);
Add_t g_origAdd = nullptr;
AddAll_t g_origAddAll = nullptr;
Call_t g_origRevalidate = nullptr, g_origSelAdd = nullptr, g_origSelFilter = nullptr, g_origGroup = nullptr;
SelectInRect_t g_origInRect = nullptr;
Apply_t g_origApply = nullptr;
ObjCall_t g_origSound = nullptr;

bool g_on = false;

struct Counts {
	DWORD since = 0;
	unsigned adds = 0, slow = 0, applied = 0, groups = 0;
	double worst = 0, all = 0;
	size_t most = 0;
};
Counts g_counts;

double Ms()
{
	static const double perMs = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f.QuadPart / 1000.0;
	}();
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart / perMs;
}

void Report()
{
	const DWORD now = GetTickCount();
	if (!g_counts.since) g_counts.since = now;
	if (now - g_counts.since < kReportMs) return;
	LogD("game", "selection: in %.0f s, %u objects added (%u the game's way), %u selections applied (%u of a bar) in %.1f ms, the longest %.2f ms, "
		"with %u objects at most", (now - g_counts.since) / 1000.0, g_counts.adds, g_counts.slow, g_counts.applied, g_counts.groups, g_counts.all,
		g_counts.worst, static_cast<unsigned>(g_counts.most));
	g_counts = Counts();
	g_counts.since = now;
}

// A set of handles, emptied at once.
class HandleSet {
public:
	void Clear()
	{
		if (++round_) return;
		std::fill(marks_.begin(), marks_.end(), 0u);
		round_ = 1;
	}
	void Put(uint16_t handle) { marks_[handle] = round_; }
	bool Has(uint16_t handle) const { return marks_[handle] == round_; }

private:
	std::vector<uint32_t> marks_ = std::vector<uint32_t>(0x10000);
	uint32_t round_ = 0;
};

void *ObjectOf(uint16_t handle) { return reinterpret_cast<void **>(addr::kHandleTable)[handle]; }

// The object as another class, through its virtual base.
void *KindOf(void *object, uintptr_t name)
{
	char *base = static_cast<char *>(object) + 4 + At<int>(At<void *>(object, 4), 4);
	return reinterpret_cast<KindOf_t>(At<void **>(base, 0)[1])(base, nullptr, *reinterpret_cast<const char *const *>(name));
}

template <class F> F Slot(void *object, int slot) { return reinterpret_cast<F>(At<void **>(object, 0)[slot]); }

// ---- The handles of a selection.

// Valid only inside a Filling: what changes the list there goes through Add.
struct Marks {
	void *selection = nullptr;
	Node *last = nullptr;
	int size = 0;
	HandleSet in;
};
Marks g_marks;
int g_filling = 0;

struct Filling {
	Filling()
	{
		if (!g_filling++) g_marks.selection = nullptr;
	}
	~Filling() { g_filling--; }
	Filling(const Filling &) = delete;
	Filling &operator=(const Filling &) = delete;
};

void Mark(void *selection)
{
	Node *head = At<Node *>(selection, kSelHead);
	if (g_marks.selection == selection && g_marks.size == At<int>(selection, kSelSize) && g_marks.last == head->prev) return;
	g_marks.in.Clear();
	for (Node *n = head->next; n != head; n = n->next) g_marks.in.Put(n->handle);
	g_marks.selection = selection;
	g_marks.size = At<int>(selection, kSelSize);
	g_marks.last = head->prev;
}

bool Listed(void *selection, uint16_t handle)
{
	static unsigned calls = 0;
	const bool in = g_marks.in.Has(handle);
	const unsigned n = calls++;
	if (n >= kFirstChecks && n % kCheckEvery) return in;
	const Node *head = At<Node *>(selection, kSelHead), *at = head->next;
	while (at != head && at->handle != handle) at = at->next;
	if ((at != head) == in) return in;
	g_on = false;
	LogE("game", "selection: the table does not match the list (call %u); the game's way from now on", n);
	return !in;
}

// Add for one more unit of a selection that has some already; false leaves it to the game.
bool AddUnit(void *selection, uint16_t handle)
{
	Mark(selection);
	if (Listed(selection, handle)) return true;
	if (At<int>(selection, kSelLevel) != kLevelUnits || !At<int>(selection, kSelOwn)) return false;
	void *object = ObjectOf(handle);
	object = object ? KindOf(object, addr::kScriptObjClassName) : nullptr;
	if (!object || Slot<Query_t>(object, kSlotIsDead)(object)) return true;
	void *cls = At<void *>(object, kObjClass);
	if (!cls) return true;
	const uint32_t flags = At<uint32_t>(object, kObjFlags);
	const uint16_t hero = At<uint16_t>(object, kObjHero);
	// A hero takes the units of its army out.
	if (!(flags & kFlagUnit) || (hero == kNoHandle && (flags & kFlagHero))) return false;
	const int viewer = At<int>(At<void *>(selection, kSelPlayer), kPlayerIndex);
	if (!(At<uint32_t>(At<void *>(object, kObjPlayer), kPlayerRights + viewer * 4) & 0x20)) return true;
	if (hero != kNoHandle && Listed(selection, hero)) return true;
	const Node *classes = At<Node *>(selection, kSelClassHead), *c = classes->next;
	while (c != classes && c->cls != cls) c = c->next;
	if (c == classes) return false;
	reinterpret_cast<Add_t>(addr::kHandleListPushBack)(static_cast<char *>(selection) + kSelHandles, nullptr, &handle);
	At<int>(selection, kSelKind) = kKindMixed;
	g_marks.in.Put(handle);
	g_marks.size = At<int>(selection, kSelSize);
	g_marks.last = At<Node *>(selection, kSelHead)->prev;
	return true;
}

void __fastcall HookAdd(void *selection, void *edx, const uint16_t *handle)
{
	g_counts.adds++;
	if (g_on && g_filling && AddUnit(selection, *handle)) return;
	g_counts.slow++;
	g_origAdd(selection, edx, handle);
	g_marks.selection = nullptr;
}

void __fastcall HookAddAll(void *selection, void *edx, void *from)
{
	const Filling filling;
	g_origAddAll(selection, edx, from);
}

void __fastcall HookRevalidate(void *selection)
{
	const Filling filling;
	g_origRevalidate(selection);
}

void __fastcall HookSelAdd(void *command)
{
	const Filling filling;
	g_origSelAdd(command);
}

void __fastcall HookSelFilter(void *command)
{
	const Filling filling;
	g_origSelFilter(command);
}

void __fastcall HookInRect(void *functor, void *edx, int left, int top, int right, int bottom)
{
	const Filling filling;
	g_origInRect(functor, edx, left, top, right, bottom);
}

// ---- The selection shown.

std::vector<uint16_t> g_before, g_after;
HandleSet g_wasIn, g_isIn;

void HandlesOf(void *selection, std::vector<uint16_t> &out, HandleSet &set)
{
	out.clear();
	set.Clear();
	const Node *head = At<Node *>(selection, kSelHead);
	for (const Node *n = head->next; n != head; n = n->next) {
		out.push_back(n->handle);
		set.Put(n->handle);
	}
}

void Redraw(void *object)
{
	Slot<Call_t>(object, kSlotInvalidate)(object);
	if (At<uint32_t>(object, kObjFlags) & kFlagHero) reinterpret_cast<ObjCall_t>(addr::kRefreshHeroArmyVisuals)(object);
}

// The bars are made again when the messages are next gone through, however many times it is asked before that.
void PostRebuild(void *manager)
{
	if (At<int>(manager, kMgrPosted)) return;
	At<int>(manager, kMgrPosted) = 1;
	void *os = *reinterpret_cast<void **>(addr::kWinOs), *heap = *reinterpret_cast<void **>(addr::kMessageHeap);
	struct {
		uint32_t slot = 3;
		void *to;
		uint32_t fromSlot = 3;
		void *from;
		uint32_t id = kMsgRebuildBars, first = 0, second = 0, when, posted;
	} message;
	message.to = message.from = manager;
	message.when = message.posted = static_cast<uint32_t>(Slot<Query_t>(os, kSlotClock)(os));
	Slot<AddAll_t>(heap, kSlotPost)(heap, nullptr, &message);
}

// CSelectionManager::ApplySelection: the selection and the box's, together, are the ones shown. An object that stays selected is left
// as it is; the game took its mark off and put it back.
void Apply(void *manager, bool now, bool always)
{
	const bool remember = !reinterpret_cast<int(__cdecl *)()>(addr::kMultiHumans)() && !*reinterpret_cast<const int *>(addr::kEditorMode);
	void *icons = reinterpret_cast<void *(__cdecl *)()>(addr::kGetQuickIconBar)();
	if (icons && now) reinterpret_cast<Call_t>(addr::kQuickIconBarRefreshAll)(icons);
	const bool tell = *reinterpret_cast<const int *>(addr::kObjectsShowSelected) != 0, all = always || tell;
	char *shown = static_cast<char *>(manager) + kMgrShown;
	HandlesOf(shown, g_before, g_wasIn);
	reinterpret_cast<Call_t>(addr::kSelectionClear)(shown);
	HookAddAll(shown, nullptr, static_cast<char *>(manager) + kMgrSelection);
	HookAddAll(shown, nullptr, static_cast<char *>(manager) + kMgrBox);
	HandlesOf(shown, g_after, g_isIn);
	bool changed = always;
	for (const uint16_t handle : g_before) {
		const bool stays = g_isIn.Has(handle);
		changed = changed || !stays;
		void *object = ObjectOf(handle);
		if (!object || (stays && !all)) continue;
		Slot<Flags_t>(object, kSlotClearFlags)(object, nullptr, kFlagSelected);
		if (tell) Slot<Show_t>(object, kSlotShowSelected)(object, nullptr, 0);
		Redraw(object);
	}
	for (const uint16_t handle : g_after) {
		void *object = ObjectOf(handle);
		if (!object) continue;
		if (remember) At<int>(object, kObjSelectedAs) = *At<int *>(object, kObjVisual);
		if (g_wasIn.Has(handle) && !all && (At<uint32_t>(object, kObjFlags) & kFlagSelected)) continue;
		Slot<Flags_t>(object, kSlotSetFlags)(object, nullptr, kFlagSelected);
		Redraw(object);
		if (tell) Slot<Show_t>(object, kSlotShowSelected)(object, nullptr, 1);
	}
	// The first one that is new flashes, when it is a building or has something inside.
	const auto fresh = std::find_if(g_after.begin(), g_after.end(), [](uint16_t handle) { return !g_wasIn.Has(handle); });
	if (fresh != g_after.end()) {
		changed = true;
		void *object = ObjectOf(*fresh);
		const uint32_t flags = object ? At<uint32_t>(object, kObjFlags) : 0;
		if ((flags & kFlagSelected) && ((flags & kFlagBuilding) || KindOf(object, addr::kItemHolderClassName)))
			reinterpret_cast<ObjCall_t>(addr::kStartObjectBrightness)(object);
	}
	if (!changed) return;
	At<int>(manager, kMgrStale) = 1;
	if (now) {
		reinterpret_cast<Call_t>(addr::kRebuildCommandList)(manager);
		reinterpret_cast<Call_t>(addr::kUpdateBarsVisibility)(manager);
	} else {
		PostRebuild(manager);
	}
}

void TimedApply(void *manager, bool now, bool always)
{
	const double start = Ms();
	Apply(manager, now, always);
	const double took = Ms() - start;
	g_counts.applied++;
	g_counts.all += took;
	g_counts.worst = std::max(g_counts.worst, took);
	g_counts.most = std::max(g_counts.most, g_after.size());
	Report();
}

// ---- The units of a building's bar.

// While the game adds them: the ApplySelection of each waits for the last one, and one of them speaks, as with the box.
struct Group {
	bool open = false, now = false, spoke = false;
	void *manager = nullptr;
};
Group g_group;

void __fastcall HookApply(void *manager, void *edx, int now, int always)
{
	const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress());
	if (!g_on) {
		g_origApply(manager, edx, now, always);
		return;
	}
	if (g_group.open && ret == addr::kAddToSelectionApplied) {
		g_group.manager = manager;
		g_group.now = g_group.now || now;
		return;
	}
	// While the box is dragged the bars follow with the game's messages, once for all the moves of the mouse before them.
	TimedApply(manager, now && ret != addr::kBoxDragApplied, always != 0);
}

void __cdecl HookSound(void *object)
{
	if (g_group.open) {
		if (g_group.spoke) return;
		g_group.spoke = true;
	}
	g_origSound(object);
}

void __fastcall HookGroup(void *holder)
{
	if (!g_on || g_group.open) {
		g_origGroup(holder);
		return;
	}
	const Filling filling;
	g_group = Group();
	g_group.open = true;
	g_origGroup(holder);
	g_group.open = false;
	if (!g_group.manager) return;
	g_counts.groups++;
	TimedApply(g_group.manager, g_group.now, false);
}

// ---- The orders' bar.

// Each settlement that makes gold pays its loan first, and a payment that ends the loan makes the orders' bar again, for the orders a
// loan forbids. The game takes having none for one that ends: with an army selected, every settlement of the map ran the checks of
// every order over the whole of it each time it made gold. Without a loan the bar is made again now and then, as it was in passing,
// and not once for each settlement.
const DWORD kBarEveryMs = 1000;
typedef int(__fastcall *RepayLoan_t)(void *settlement, void *, int gold);
RepayLoan_t g_origRepayLoan = nullptr;
DWORD g_barAt = 0;

int __fastcall HookRepayLoan(void *settlement, void *edx, int gold)
{
	if (gold > 0 && At<int>(settlement, kSettlementLoan) == 0) {
		const DWORD now = GetTickCount();
		if (now - g_barAt < kBarEveryMs) return gold;
		g_barAt = now;
	}
	return g_origRepayLoan(settlement, edx, gold);
}
}

void InstallGroupSelect(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kRepayLoan, &HookRepayLoan, &g_origRepayLoan)) LogE("game", "orders' bar: the settlements' gold could not be hooked");
	g_on = HookFunction(addr::kSelectionAdd, &HookAdd, &g_origAdd) && HookFunction(addr::kSelectionAddAll, &HookAddAll, &g_origAddAll) &&
		HookFunction(addr::kSelectionRevalidate, &HookRevalidate, &g_origRevalidate) && HookFunction(addr::kSelAddExecute, &HookSelAdd, &g_origSelAdd) &&
		HookFunction(addr::kSelFilterExecute, &HookSelFilter, &g_origSelFilter) && HookFunction(addr::kSelectInRect, &HookInRect, &g_origInRect) &&
		HookFunction(addr::kPlayObjectSelectSound, &HookSound, &g_origSound) && HookFunction(addr::kApplyGroupSelection, &HookGroup, &g_origGroup) &&
		HookFunction(addr::kApplySelection, &HookApply, &g_origApply);
	LogAt(g_on ? kLogInfo : kLogError, "game", "selection: %s", g_on ? "found by table and applied once" : "could not be hooked; the game's way");
}
