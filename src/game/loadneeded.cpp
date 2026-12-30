// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/loadneeded.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "addr/state.h"
#include "core/config.h"
#include "core/log.h"
#include "game/civs.h"
#include "game/gamelayout.h"
#include "mods/hotswap.h"
#include "mods/mods.h"
#include "mods/needload.h"
#include "mods/needplan.h"

namespace {
std::vector<LoadNeededVeto> g_vetoes;
bool g_hiding = false;
// The class files this match leaves out (empty: it reads every pack), and what the game's class registry holds from the match before.
std::set<std::string> g_wanted;
NeedHeld g_held;

// settings+0xdac: the settings are those of a game being loaded (CVXBasicGame::StartGame reads it as the "loading" flag); settings+0xdbc: the seed of the
// game's shared generator, which CVXGame::StartGame hands to the game's generator and BuildGameSettings fills from the room (the same on every computer).
const size_t kSettingsLoading = 0xdac, kSettingsSyncSeed = 0xdbc;

// Why this game reads every pack, or nullptr.
const char *Why(GameKind kind, const char *settings)
{
	if (kind != GameKind::kSkirmish && kind != GameKind::kMultiplayer) return "it is not a skirmish or an online game";
	if (!settings) return "the game has no settings yet";
	if (*reinterpret_cast<const int *>(addr::kEditorMode)) return "the editor";
	if (*reinterpret_cast<const int *>(addr::kLoadingSavedGame) || *reinterpret_cast<const int *>(addr::kLoadRequest) || *reinterpret_cast<const int *>(addr::kReplayRequest) ||
		Field<int>(settings, kSettingsLoading)) {
		return "a saved game or a replay";
	}
	for (LoadNeededVeto veto : g_vetoes) {
		if (const char *why = veto()) return why;
	}
	return nullptr;
}

// The map the settings name (a std::string at +8): "Packs/RandomMap" for a random map. A premade map may place classes of a pack, so the pack that has it
// stays; a map of the game has only the game's; any other (a loose file, one received online) could name anything and every pack is read.
// Returns the pack to keep ("" for none) and false when the map is one that needs every pack.
bool MapPack(const char *settings, std::string &pack, std::string &name)
{
	pack.clear();
	name = layout::StringValue(settings + 8, 260);
	if (name.empty()) return false;
	std::string lower = name;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	if (lower.find("randommap") != std::string::npos) return true;
	const MapOrigin origin = ModsMapOrigin(name);
	if (origin.kind == kMapBase) return true;
	if (origin.kind != kMapMod) return false;
	pack = origin.modFolder;
	return true;
}

std::string Join(const std::vector<std::string> &items)
{
	std::string out;
	for (const std::string &s : items) out += (out.empty() ? "" : ", ") + s;
	return out.empty() ? "none" : out;
}
}

void LoadNeededAddVeto(LoadNeededVeto veto)
{
	g_vetoes.push_back(veto);
}

void LoadNeededPlan(void *game)
{
	g_hiding = false;
	g_wanted.clear();
	if (!GetConfig().loadNeeded || !game) return;
	char *settings = *reinterpret_cast<char **>(addr::kGameSettings);
	const GameKind kind = GameKindOfVtable(*reinterpret_cast<const uintptr_t *>(game));
	if (const char *why = Why(kind, settings)) {
		LogI("content", "load needed: every pack is loaded (%s)", why);
		return;
	}
	std::string mapPack, mapName;
	if (!MapPack(settings, mapPack, mapName)) {
		LogI("content", "load needed: every pack is loaded (the map \"%s\" is not the game's, a pack's or a random one)", mapName.c_str());
		return;
	}
	// Online, every computer has the same seed and so draws the same civilizations; alone, any seed will do.
	const uint32_t seed = kind == GameKind::kMultiplayer ? Field<uint32_t>(settings, kSettingsSyncSeed) : static_cast<uint32_t>(GetTickCount() * 2654435761u ^ GetCurrentProcessId());
	if (kind == GameKind::kMultiplayer && (seed == 0 || seed == 0xffffffffu)) {
		LogI("content", "load needed: every pack is loaded (the online game has no shared seed to draw the Random civilizations from)");
		return;
	}
	std::vector<int> played;
	const int drawn = CivsDrawAhead(settings, seed, &played);
	std::map<std::string, std::vector<int>> civsOfPack;
	for (const Civ &c : CivsList()) {
		if (c.index < 10 || c.modFolder.empty()) continue;
		std::string folder = c.modFolder;
		std::transform(folder.begin(), folder.end(), folder.begin(), [](unsigned char ch) { return static_cast<char>(tolower(ch)); });
		civsOfPack[folder].push_back(c.index);
	}
	NeedReport report;
	g_wanted = ModsNeedPlan(civsOfPack, played, mapPack, report);
	std::string seats;
	for (const int race : played) seats += (seats.empty() ? "" : " ") + std::to_string(race);
	LogI("content", "load needed: %d Random civilizations drawn (%s seed %08x); seats play %s; loaded: %s; left out: %s; %u class files hidden", drawn,
		kind == GameKind::kMultiplayer ? "shared" : "local", seed, seats.c_str(), Join(report.loaded).c_str(), Join(report.left).c_str(), report.hiddenClasses);
}

bool LoadNeededHeldDiffers(unsigned *missing, unsigned *extra)
{
	const NeedChange change = NeedReloadFor(g_held, g_wanted);
	*missing = change.missing;
	*extra = change.extra;
	return change.reload;
}

void LoadNeededBegin()
{
	g_hiding = !g_wanted.empty();
	if (g_hiding) ModsNeedHide(g_wanted);
}

void LoadNeededEnd(bool ok)
{
	if (g_hiding) {
		g_hiding = false;
		const unsigned asked = ModsNeedEnd();
		LogI("content", "load needed: the game asked for %u of the %u hidden class files while it read its data", asked, static_cast<unsigned>(g_wanted.size()));
	}
	// What the registry holds now, for the next match to compare with (and, if this read failed, not known).
	g_held = NeedHeldAfter(g_wanted, ok);
	g_wanted.clear();
}
