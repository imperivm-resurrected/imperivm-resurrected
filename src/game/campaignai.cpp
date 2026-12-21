// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/campaignai.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/campaignnames.h"
#include "game/campaignraces.h"
#include "game/gamehook.h"
#include "hooks/codepatch.h"
#include "hooks/gamefiles.h"
#include "mods/mods_campaign.h"

namespace {

typedef void(__cdecl *InitCounterUnits_t)();
typedef int(__fastcall *FindCounterClass_t)(void *table, void *edx, const char *name);
typedef int(__cdecl *Native_t)(int *sp);
InitCounterUnits_t g_origInitCounterUnits = nullptr;
FindCounterClass_t g_origFindCounterClass = nullptr;

const unsigned kReadMode = 1;
// CVXSettlement: the handle of its CVXWarehouse, which holds its gold and its food.
const int kSettlementWarehouse = 0x5c, kWarehouseGold = 0x18, kWarehouseFood = 0x1c;

const char *FromHandle(unsigned handle) { return reinterpret_cast<char **>(addr::kHandleTable)[handle & 0xffff]; }

// The content of a campaign is mounted for the whole life of the process (ModsCampaignSession), so its names stay once written.
void UseCampaignRaces(int game)
{
	const struct {
		uintptr_t table;
		const char *const (*names)[kCampaignUnitKinds];
	} tables[] = {
		{addr::kRaceUnitClasses, kCampaignUnitClasses},
		{addr::kRaceUnitTechs, kCampaignUnitTechs},
		{addr::kRaceTrainCommands, kCampaignTrainCommands},
	};
	for (const auto &t : tables) {
		const char **to = reinterpret_cast<const char **>(t.table);
		for (int race = 0; race < kCampaignOwnRaces; race++) {
			for (int kind = 0; kind < kCampaignUnitKinds; kind++) to[race * kCampaignUnitKinds + kind] = t.names[race][kind];
		}
	}
	*reinterpret_cast<const char **>(addr::kRaceArenaClasses) = kCampaignGaulArenaClass;
	*reinterpret_cast<const char **>(addr::kRaceArenaCommands) = kCampaignGaulArenaCommand;
	LogI("game", "campaign %d: the AI trains its units, under their names", game);
}

// Imperivm II's table of which unit beats which, instead of the game's, which lacks some of its classes.
void UseCampaignCounters(int game)
{
	static std::string file;
	file = "data/mod/imperivm" + std::to_string(game) + "/counterunits.xml";
	std::vector<char> bytes;
	if (!ReadGameFile(file.c_str(), kReadMode, bytes)) return;
	const uint32_t theirs = static_cast<uint32_t>(addr::kCounterUnitsPath), own = reinterpret_cast<uint32_t>(file.c_str());
	if (!PatchCode(addr::kCounterUnitsPathPush, &theirs, &own, sizeof(own))) LogE("game", "campaign %d: its AI counters units by Great Battles of Rome's table", game);
}

// Run as the AI of a match, new or loaded, starts and before any of its scripts.
void __cdecl HookInitCounterUnits()
{
	static bool done = false;
	const int game = ModsCampaignSession();
	if (game && !done) {
		done = true;
		UseCampaignRaces(game);
		UseCampaignCounters(game);
	}
	g_origInitCounterUnits();
}

// An outpost names its sentries by the campaign's classes ("I2RHastatus"), the table by the game's.
int __fastcall HookFindCounterClass(void *table, void *edx, const char *name)
{
	return g_origFindCounterClass(table, edx, CampaignGameOfName(name) ? name + kCampaignPrefix : name);
}

// Settlement::SetGold and SetFood keep what they are given in Imperivm I (Imperivm.exe 00505250, 005051e0) and II (Imperivm II.exe
// 00509460, 005093f0), and at most the settlement's maximum in gbr.exe. Wagons and ships unload with them, so a settlement of the
// campaigns goes over the 10000 its production stops at, and the Punic Wars ask for 20000 in a shipyard.
struct Store {
	uintptr_t at;
	int held;
	const char *what;
	Native_t orig;
};
Store g_stores[] = {
	{addr::kScriptFnSettlementSetFood, kWarehouseFood, "Settlement::SetFood", nullptr},
	{addr::kScriptFnSettlementSetGold, kWarehouseGold, "Settlement::SetGold", nullptr},
};

template <int N>
int __cdecl HookSetStore(int *sp)
{
	const int *top = reinterpret_cast<const int *>(*sp);
	const int amount = top[-1];
	const char *base = FromHandle(static_cast<unsigned>(top[-3]));
	const char *settlement = base ? base + top[-2] : nullptr;
	const int r = g_stores[N].orig(sp);
	if (!settlement || !ModsCampaignSession()) return r;
	const char *warehouse = FromHandle(*reinterpret_cast<const unsigned short *>(settlement + kSettlementWarehouse));
	if (warehouse) *reinterpret_cast<int *>(const_cast<char *>(warehouse) + g_stores[N].held) = amount;
	return r;
}

}

void InstallCampaignAi(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kInitCounterUnits, &HookInitCounterUnits, &g_origInitCounterUnits))
		LogE("game", "could not hook the AI's start: the campaigns' Romans and Gauls train few of their units");
	if (!HookFunction(addr::kFindCounterClass, &HookFindCounterClass, &g_origFindCounterClass))
		LogE("game", "could not hook the AI's table of units: it does not counter the outposts of the campaigns");
	const Native_t hooks[] = {&HookSetStore<0>, &HookSetStore<1>};
	for (size_t i = 0; i < sizeof(g_stores) / sizeof(g_stores[0]); i++) {
		if (!HookFunction(g_stores[i].at, hooks[i], &g_stores[i].orig)) LogE("game", "could not hook %s: a campaign's settlements hold no more than their maximum", g_stores[i].what);
	}
}
