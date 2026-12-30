// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/campaignclasses.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "addr/script.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/campaignnames.h"
#include "game/gamehook.h"
#include "game/i1engine.h"
#include "hooks/codepatch.h"
#include "hooks/gamefiles.h"
#include "mods/mods_campaign.h"

namespace {

// CVXScriptClass: its id is a std::string at +4 (text +8, size +0x18, capacity +0x1c), its parent is at +0xe4.
const int kClassText = 0x08, kClassSize = 0x18, kClassCapacity = 0x1c, kClassParent = 0xe4, kObjClass = 0x3c;
const unsigned kInlineText = 0x10;
// CVXSettlement: the handle of its central building. CVXWarehouse: the handle of its settlement.
const int kSettlementBuilding = 0x8c, kWarehouseSettlement = 0x0c;
const int kByShip = 1;
// CVXScriptObj: its own handle and its player. CVXUnit: the handle of the CVXHolder it is in, which has that of its settlement.
// CVXCatapult: the handle of what it was built to besiege.
const int kObjHandle = 0x08, kObjPlayer = 0x70, kUnitHolder = 0x154, kHolderSettlement = 0x0c, kCatapultTarget = 0x228;
const unsigned kReadMode = 1;
const int kObjFlags = 0x2c;
const unsigned kFlagUnit = 0x400000, kFlagDying = 0x2000000, kNoHandle = 0xffff;
// CVXBuilding: the handle of its settlement. CVXSettlement: that of its CVXHolder, which counts its units.
const int kBuildingSettlement = 0x148, kSettlementHolder = 0x5e, kHolderCount = 0x14;
// CCmdDesc: the script that gives the order to a whole group and the method an object needs for it. CVXScriptObj: the slot that tells if it has it.
const int kCmdGroupDispatch = 0x168, kCmdMethod = 0x1e4, kSlotCommandEnabled = 0xd8;

template <typename T>
T &At(const void *p, int offset)
{
	return *reinterpret_cast<T *>(const_cast<char *>(static_cast<const char *>(p)) + offset);
}

char *ClassText(const void *cls)
{
	return At<unsigned>(cls, kClassCapacity) < kInlineText ? &At<char>(cls, kClassText) : At<char *>(cls, kClassText);
}

void *ClassOf(const void *obj) { return obj ? At<void *>(obj, kObjClass) : nullptr; }

char *FromHandle(unsigned handle) { return reinterpret_cast<char **>(addr::kHandleTable)[handle & 0xffff]; }

typedef void *(__fastcall *FindClass_t)(void *registry, void *edx, const char *name);

void *FindCopy(int game, const std::string &original)
{
	void *registry = *reinterpret_cast<void **>(addr::kRegistry);
	return registry && game ? reinterpret_cast<FindClass_t>(addr::kFindClassByName)(registry, nullptr, CampaignCopyName(game, original).c_str()) : nullptr;
}

// The game of the object the engine is building something for (CampaignScopedClass).
int g_buildingFor = 0;

struct BuildingFor {
	const int before = g_buildingFor;
	explicit BuildingFor(int game) { g_buildingFor = game; }
	~BuildingFor() { g_buildingFor = before; }
	BuildingFor(const BuildingFor &) = delete;
	BuildingFor &operator=(const BuildingFor &) = delete;
};

// Gives a campaign's class the id of the class it stands for while a function of the engine that compares ids runs.
struct UnderOriginalName {
	void *cls;
	explicit UnderOriginalName(void *c) : cls(c && CampaignGameOfName(ClassText(c)) ? c : nullptr)
	{
		if (!cls) return;
		memcpy(prefix, ClassText(cls), kCampaignPrefix);
		Shift(0, static_cast<int>(kCampaignPrefix), -static_cast<int>(kCampaignPrefix));
	}
	~UnderOriginalName()
	{
		if (!cls) return;
		Shift(static_cast<int>(kCampaignPrefix), 0, static_cast<int>(kCampaignPrefix));
		memcpy(ClassText(cls), prefix, kCampaignPrefix);
	}
	UnderOriginalName(const UnderOriginalName &) = delete;
	UnderOriginalName &operator=(const UnderOriginalName &) = delete;

private:
	char prefix[kCampaignPrefix] = {};
	void Shift(int to, int from, int grow)
	{
		char *text = ClassText(cls);
		unsigned &size = At<unsigned>(cls, kClassSize);
		const unsigned kept = grow < 0 ? size - kCampaignPrefix : size;
		memmove(text + to, text + from, kept + 1);
		size += grow;
	}
};

typedef int(__cdecl *Native_t)(int *sp);
typedef int(__fastcall *Method1_t)(char *self, void *edx, void *arg);
typedef int(__fastcall *RunHelper_t)(void *self, void *edx, const char *name, const char *script, unsigned params, int a, int b, int c, int d, int e, int f, int g);
typedef void(__cdecl *DoSiege_t)(char *list, char *target, unsigned machines, unsigned state);

// Natives that compare the id of their object's class: they take it from the top of the script's stack.
struct IdNative {
	uintptr_t at;
	bool settlement;
	const char *what;
	Native_t orig;
};
IdNative g_idNatives[] = {
	{addr::kScriptFnSettlementIsTeutonTent, true, "Settlement::IsTeutonTent", nullptr},
	{addr::kScriptFnSettlementIsCity, true, "Settlement::IsCity", nullptr},
	{addr::kScriptFnSetCarryWaterAnim, false, "Unit::SetCarryWaterAnim", nullptr},
	{addr::kScriptFnSetCarryGoodsAnim, false, "Unit::SetCarryGoodsAnim", nullptr},
};

template <int N>
int __cdecl HookIdNative(int *sp)
{
	const unsigned *arg = reinterpret_cast<const unsigned *>(*sp) - 2;
	char *base = FromHandle(arg[0]);
	const char *obj = base ? base + static_cast<int>(arg[1]) : nullptr;
	if (obj && g_idNatives[N].settlement) obj = FromHandle(At<unsigned short>(obj, kSettlementBuilding));
	UnderOriginalName name(ClassOf(obj));
	return g_idNatives[N].orig(sp);
}

const Native_t kIdNativeHooks[] = {&HookIdNative<0>, &HookIdNative<1>, &HookIdNative<2>, &HookIdNative<3>};
static_assert(sizeof(kIdNativeHooks) / sizeof(kIdNativeHooks[0]) == sizeof(g_idNatives) / sizeof(g_idNatives[0]), "one hook per native");

Method1_t g_origSetPlayer = nullptr, g_origTakeDamage = nullptr, g_origTransportType = nullptr, g_origOutpostTowers = nullptr, g_origCatapultTowers = nullptr;
RunHelper_t g_origRunHelper = nullptr;
DoSiege_t g_origDoSiege = nullptr;
typedef int(__fastcall *GiveCommand_t)(char *unit, void *edx, void *command, unsigned replace);
typedef void(__fastcall *OfObject_t)(char *obj);
typedef int(__fastcall *CommandEnabled_t)(char *obj, void *edx, int method);
GiveCommand_t g_origGiveCommand = nullptr;

// Looks for who captures what an independent player owns, except in the towers of an outpost.
int __fastcall HookSetPlayer(char *self, void *edx, void *player)
{
	void *cls = ClassOf(self);
	UnderOriginalName name(cls && CampaignStandsFor(ClassText(cls), "FakeTower") ? cls : nullptr);
	return g_origSetPlayer(self, edx, player);
}

// The towers of an outpost take the damage themselves, not its garrison.
int __fastcall HookTakeDamage(char *self, void *edx, void *damage)
{
	void *cls = ClassOf(self);
	if (!cls || !CampaignStandsFor(ClassText(cls), "FakeTower")) return g_origTakeDamage(self, edx, damage);
	void *&tower = *reinterpret_cast<void **>(addr::kFakeTowerType);
	void *const before = tower;
	tower = cls;
	const int r = g_origTakeDamage(self, edx, damage);
	tower = before;
	return r;
}

int __fastcall HookOutpostTowers(char *outpost, void *edx, void *unused)
{
	BuildingFor scope(CampaignGameOf(outpost));
	return g_origOutpostTowers(outpost, edx, unused);
}

int __fastcall HookCatapultTowers(char *catapult, void *edx, void *unused)
{
	BuildingFor scope(CampaignGameOf(catapult));
	return g_origCatapultTowers(catapult, edx, unused);
}

// The wagon or ship a settlement sends its gold and food in: Imperivm I and II have one wagon for every race.
int __fastcall HookTransportType(char *warehouse, void *edx, void *how)
{
	const char *settlement = FromHandle(At<unsigned short>(warehouse, kWarehouseSettlement));
	const int game = settlement ? CampaignGameOf(FromHandle(At<unsigned short>(settlement, kSettlementBuilding))) : 0;
	if (game) {
		if (void *copy = FindCopy(game, reinterpret_cast<int>(how) == kByShip ? "ShipS" : "Trader")) return reinterpret_cast<int>(copy);
	}
	return g_origTransportType(warehouse, edx, how);
}

// A game saved with an older conversion of the campaign goes on with the scripts it was saved with, and they ask for Great Battles of
// Rome's siege and guard orders. Those leave a gate alone once it is broken and Imperivm I's go on, so a mission that waits for the
// gate to fall would wait for ever.
int __fastcall HookRunHelper(void *self, void *edx, const char *name, const char *script, unsigned params, int a, int b, int c, int d, int e, int f, int g)
{
	const std::string own = script ? CampaignHelperName(ModsCampaignSession(), script) : std::string();
	if (!own.empty()) {
		static std::map<std::string, bool> there;
		const auto it = there.find(own);
		const bool known = it != there.end();
		std::vector<char> bytes;
		const bool exists = known ? it->second : ReadGameFile(("data/ai helpers/" + own + ".vs").c_str(), kReadMode, bytes);
		if (!known) {
			there[own] = exists;
			LogI("game", "the campaign asks for the AI helper \"%s\": %s", script, exists ? ("\"" + own + "\" runs").c_str() : "the campaign has none of its own");
		}
		if (exists) return g_origRunHelper(self, edx, name, own.c_str(), params, a, b, c, d, e, f, g);
	}
	return g_origRunHelper(self, edx, name, script, params, a, b, c, d, e, f, g);
}

// The handles of an ObjList: a deque of blocks of 8 (+0x0c its blocks, +0x10 how many, +0x14 where it starts, +0x18 its size).
unsigned short &ListHandle(char *list, unsigned i)
{
	const unsigned at = At<unsigned>(list, 0x14) + i, blocks = At<unsigned>(list, 0x10);
	const unsigned block = at / 8 >= blocks ? at / 8 - blocks : at / 8;
	return At<unsigned short **>(list, 0x0c)[block][at % 8];
}

bool ServesSiege(unsigned handle, const char *target)
{
	const char *unit = FromHandle(handle);
	const unsigned holderHandle = unit && (At<unsigned>(unit, kObjFlags) & kFlagUnit) ? At<unsigned short>(unit, kUnitHolder) : kNoHandle;
	const char *holder = holderHandle != kNoHandle ? FromHandle(holderHandle) : nullptr;
	const char *settlement = holder ? FromHandle(At<unsigned short>(holder, kHolderSettlement)) : nullptr;
	const char *machine = settlement ? FromHandle(At<unsigned short>(settlement, kSettlementBuilding)) : nullptr;
	return machine && At<uintptr_t>(machine, 0) == addr::kCatapultVtable && At<unsigned short>(machine, kCatapultTarget) == At<unsigned short>(target, kObjHandle) &&
		At<void *>(machine, kObjPlayer) == At<void *>(unit, kObjPlayer);
}

// The siege order counts the crew of a machine that already besieges the target, and then sends away every unit it gives nothing to do,
// that crew with them: an order given again (Imperivm I's helpers do after each fight) emptied the machine, and the gate was repaired.
void __cdecl HookDoSiege(char *list, char *target, unsigned machines, unsigned state)
{
	std::vector<unsigned short> all;
	if (list && target && ModsCampaignSession()) {
		const unsigned size = At<unsigned>(list, 0x18);
		all.reserve(size);
		for (unsigned i = 0; i < size; i++) all.push_back(ListHandle(list, i));
	}
	unsigned kept = 0;
	for (const unsigned short handle : all) {
		if (!ServesSiege(handle, target)) ListHandle(list, kept++) = handle;
	}
	if (kept == all.size()) {
		g_origDoSiege(list, target, machines, state);
		return;
	}
	LogD("game", "siege: the %u soldiers that serve a machine stay in it, %u get the order", static_cast<unsigned>(all.size()) - kept, kept);
	At<unsigned>(list, 0x18) = kept;
	if (kept) g_origDoSiege(list, target, machines, state);
	At<unsigned>(list, 0x18) = static_cast<unsigned>(all.size());
	for (unsigned i = 0; i < all.size(); i++) ListHandle(list, i) = all[i];
}

// The engines of Imperivm I and II take down a siege engine when its last soldier leaves it. Great Battles of Rome's does nothing and
// leaves it to its catapult_idle.vs, whose lines for it are not in the older games' script.
void __fastcall HookCatapultUnitLeft(char *catapult, void *, unsigned)
{
	if ((At<unsigned>(catapult, kObjFlags) & kFlagDying) || !CampaignGameOf(catapult)) return;
	const char *settlement = FromHandle(At<unsigned short>(catapult, kBuildingSettlement));
	const char *holder = settlement ? FromHandle(At<unsigned short>(settlement, kSettlementHolder)) : nullptr;
	if (holder && At<int>(holder, kHolderCount) == 0) reinterpret_cast<OfObject_t>(addr::kCatapultBeginDeath)(catapult);
}

// Only Imperivm I's engine takes a soldier out of its hero's army when it gets an order of its own; II's scripts do it themselves.
bool LeavesHeroOnOrder(const char *obj)
{
	return obj && (At<unsigned>(obj, kObjFlags) & kFlagUnit) && CampaignGameOf(obj) == 1;
}

int __fastcall HookGiveCommand(char *unit, void *edx, void *command, unsigned replace)
{
	if (ModsCampaignSession() == 1 && LeavesHeroOnOrder(unit)) reinterpret_cast<OfObject_t>(addr::kUnitDetachHero)(unit);
	return g_origGiveCommand(unit, edx, command, replace);
}

// Imperivm I has one siege engine, and one ghost for it, whatever the race of who builds it: the Gauls' in Great Battles of Rome.
const char *__cdecl PlacementGhost(const char *chosen)
{
	return ModsCampaignSession() == 1 ? "gcatapult_placing" : chosen;
}

void *g_ghostChosenCont = nullptr;

__declspec(naked) void HookGhostChosen()
{
	__asm {
		pushad
		push ebx
		call PlacementGhost
		add esp, 4
		mov [esp+0x10], eax
		popad
		jmp dword ptr [g_ghostChosenCont]
	}
}

}

void CampaignGroupOrder(const char *list, const void *command)
{
	if (ModsCampaignSession() != 1 || !list || !command || !At<int>(command, kCmdGroupDispatch)) return;
	for (unsigned i = 0; i < At<unsigned>(list, 0x18); i++) {
		char *unit = FromHandle(ListHandle(const_cast<char *>(list), i));
		if (!LeavesHeroOnOrder(unit)) continue;
		const auto enabled = At<CommandEnabled_t>(At<void *>(unit, 0), kSlotCommandEnabled);
		if (enabled(unit, nullptr, At<int>(command, kCmdMethod))) reinterpret_cast<OfObject_t>(addr::kUnitDetachHero)(unit);
	}
}

bool CampaignKindOfName(const void *cls, const char *original)
{
	// Out of a campaign there are none of its classes: the game asks this thousands of times a second.
	if (!ModsCampaignSession()) return false;
	for (; cls; cls = At<void *>(cls, kClassParent)) {
		if (CampaignStandsFor(ClassText(cls), original)) return true;
	}
	return false;
}

bool CampaignKindOf(const void *cls, const void *original)
{
	return original && ModsCampaignSession() && CampaignKindOfName(cls, ClassText(original));
}

std::string CampaignUnitName(const char *original)
{
	const int game = ModsCampaignSession();
	return game ? CampaignUnitCopy(game, original) : std::string();
}

bool CampaignNeverTarget(const void *target)
{
	const void *cls = ClassOf(target);
	return cls && CampaignStandsFor(ClassText(cls), "Fish");
}

void *CampaignScopedClass(const char *name)
{
	const int game = g_buildingFor;
	if (!game || !name) return nullptr;
	BuildingFor none(0);
	return FindCopy(game, name);
}

void *CampaignSiegeMachine(void *machine)
{
	const int game = ModsCampaignSession();
	if (!game) return machine;
	void *own = machine ? FindCopy(game, ClassText(machine)) : nullptr;
	// Imperivm I has one for every race.
	if (!own) own = FindCopy(game, "Catapult");
	return own ? own : machine;
}

void InstallCampaignClasses(bool knownExe)
{
	if (!knownExe) return;
	const struct {
		uintptr_t at;
		void *hook;
		void **orig;
		const char *lost;
	} hooks[] = {
		{addr::kScriptObjSetPlayer, reinterpret_cast<void *>(&HookSetPlayer), reinterpret_cast<void **>(&g_origSetPlayer), "an outpost's towers look for who captures them"},
		{addr::kBuildingTakeDamage, reinterpret_cast<void *>(&HookTakeDamage), reinterpret_cast<void **>(&g_origTakeDamage), "an outpost's towers pass their damage to its garrison"},
		{addr::kOutpostCreateTowers, reinterpret_cast<void *>(&HookOutpostTowers), reinterpret_cast<void **>(&g_origOutpostTowers), "outposts get Great Battles of Rome's towers"},
		{addr::kCatapultCreateTowers, reinterpret_cast<void *>(&HookCatapultTowers), reinterpret_cast<void **>(&g_origCatapultTowers), "siege machines get Great Battles of Rome's towers"},
		{addr::kWarehouseTransportType, reinterpret_cast<void *>(&HookTransportType), reinterpret_cast<void **>(&g_origTransportType), "settlements send Great Battles of Rome's wagons"},
		{addr::kAIHelperRun, reinterpret_cast<void *>(&HookRunHelper), reinterpret_cast<void **>(&g_origRunHelper), "old saved games besiege with Great Battles of Rome's orders"},
		{addr::kDoSiege, reinterpret_cast<void *>(&HookDoSiege), reinterpret_cast<void **>(&g_origDoSiege), "a siege given again empties its machines"},
		{addr::kUnitGiveCommand, reinterpret_cast<void *>(&HookGiveCommand), reinterpret_cast<void **>(&g_origGiveCommand), "Imperivm I's soldiers stay tied to their hero when ordered away"},
		{addr::kPlacementGhostChosen, reinterpret_cast<void *>(&HookGhostChosen), &g_ghostChosenCont, "Imperivm I's siege engine is placed with another race's picture"},
	};
	for (const auto &h : hooks) {
		if (!HookFunction(h.at, h.hook, h.orig)) LogE("game", "could not hook the campaigns' classes: %s", h.lost);
	}
	const uintptr_t nothing = addr::kNothingRet4, unitLeft = reinterpret_cast<uintptr_t>(&HookCatapultUnitLeft);
	if (!PatchCode(addr::kCatapultUnitLeft, &nothing, &unitLeft, sizeof(unitLeft))) LogE("game", "could not patch the campaigns' classes: empty siege engines stay");
	for (size_t i = 0; i < sizeof(g_idNatives) / sizeof(g_idNatives[0]); i++) {
		if (!HookFunction(g_idNatives[i].at, kIdNativeHooks[i], &g_idNatives[i].orig)) LogE("game", "could not hook %s for the campaigns' classes", g_idNatives[i].what);
	}
}
