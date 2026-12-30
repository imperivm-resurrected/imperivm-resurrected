// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/loadneeded.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "addr/state.h"
#include "core/config.h"
#include "core/hpfs.h"
#include "core/log.h"
#include "game/civs.h"
#include "game/gamelayout.h"
#include "mods/hotswap.h"
#include "mods/mods.h"
#include "mods/needload.h"
#include "mods/needplan.h"
#include "mods/needscan.h"

namespace {
std::vector<LoadNeededVeto> g_vetoes;
bool g_hiding = false;
// The class files this match leaves out (empty: it reads every pack), and what the game's class registry holds from the match before.
std::set<std::string> g_wanted;
NeedHeld g_held;
// The folders of the packs the plan of this match leaves out (for the note beside a save, see ModsNeedSetHeld).
std::vector<std::string> g_leftFolders;

// settings+0xdac: the settings are those of a game being loaded (CVXBasicGame::StartGame reads it as the "loading" flag); settings+0xdbc: the seed of the
// game's shared generator, which CVXGame::StartGame hands to the game's generator and BuildGameSettings fills from the room (the same on every computer).
const size_t kSettingsLoading = 0xdac, kSettingsSyncSeed = 0xdbc;

// What a game's classes can be told from before they are read.
enum class Scope {
	kAll,   // nothing: every pack is read
	kNew,   // a new game: its seats, and what its map names
	kSaved, // what the game that wrote the save or the replay held
};

// The scope of this game; for kAll, why in `why`.
Scope ScopeOf(GameKind kind, const char *settings, const char **why)
{
	*why = nullptr;
	if (!settings) *why = "the game has no settings yet";
	else if (kind == GameKind::kEditor || *reinterpret_cast<const int *>(addr::kEditorMode)) *why = "the editor lists every class of every pack";
	for (size_t i = 0; i < g_vetoes.size() && !*why; i++) *why = g_vetoes[i]();
	if (*why) return Scope::kAll;
	if (*reinterpret_cast<const int *>(addr::kLoadingSavedGame) || *reinterpret_cast<const int *>(addr::kLoadRequest) || *reinterpret_cast<const int *>(addr::kReplayRequest) ||
		Field<int>(settings, kSettingsLoading)) {
		return Scope::kSaved;
	}
	if (kind == GameKind::kUnknown) *why = "it is not a kind of game that is known";
	return *why ? Scope::kAll : Scope::kNew;
}

// What the map the settings name asks of the plan. The name is a std::string at +8 for every kind of game (a conquest's file is read there too, the game's crash
// report calls it "Adventure/scenario"). "Packs/RandomMap" is a random map, and a map of the game has only the game's classes: neither names a pack's. A pack's own
// map may place its classes, so that pack stays. Any other (a loose file, one received online) could name anything and has to be read; so has an adventure or a
// conquest, which is always a file.
struct MapUse {
	bool read = false;
	std::string pack;
};

MapUse UseOfMap(GameKind kind, const std::string &name)
{
	MapUse use;
	std::string lower = name;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	if (lower.find("randommap") != std::string::npos) return use;
	const MapOrigin origin = ModsMapOrigin(name);
	if (origin.kind == kMapMod) use.pack = origin.modFolder;
	use.read = kind == GameKind::kAdventure || kind == GameKind::kConquest || origin.kind == kMapLoose || origin.kind == kMapReceived;
	return use;
}

std::string Join(const std::vector<std::string> &items)
{
	std::string out;
	for (const std::string &s : items) out += (out.empty() ? "" : ", ") + s;
	return out.empty() ? "none" : out;
}

// Reads the map file at `path` and what it names. A map can be 100 MB (its voices), and this runs when the process is short of address space: only the pages of
// the files that are scanned are read, through a block of the file that is kept.
bool ScanMapFile(const std::string &path, NeedMapFacts &out)
{
	const HANDLE file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
	if (file == INVALID_HANDLE_VALUE) return false;
	LARGE_INTEGER size = {};
	const size_t kBlock = 64 * 1024;
	std::vector<unsigned char> block(kBlock);
	uint64_t blockAt = ~0ull;
	size_t blockLen = 0;
	const HpfsReader reader = [&](uint64_t at, void *dst, size_t n) {
		unsigned char *to = static_cast<unsigned char *>(dst);
		while (n) {
			if (at < blockAt || at - blockAt >= blockLen) {
				LARGE_INTEGER pos;
				pos.QuadPart = static_cast<LONGLONG>(at / kBlock * kBlock);
				DWORD got = 0;
				blockAt = static_cast<uint64_t>(pos.QuadPart);
				blockLen = 0;
				if (!SetFilePointerEx(file, pos, nullptr, FILE_BEGIN) || !ReadFile(file, block.data(), static_cast<DWORD>(kBlock), &got, nullptr)) return false;
				blockLen = got;
				if (at - blockAt >= blockLen) return false;
			}
			const size_t left = blockLen - static_cast<size_t>(at - blockAt), take = n < left ? n : left;
			memcpy(to, block.data() + (at - blockAt), take);
			to += take;
			at += take;
			n -= take;
		}
		return true;
	};
	HpfsFile map;
	const bool ok = GetFileSizeEx(file, &size) && map.OpenReader(reader, static_cast<uint64_t>(size.QuadPart)) && NeedScanMap(map, out);
	CloseHandle(file);
	return ok;
}

// Every pack is read: says why, in the log.
void AllPacks(const char *why)
{
	LogI("content", "load needed: every pack is loaded (%s)", why);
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
	g_leftFolders.clear();
	if (!GetConfig().loadNeeded || !game) return;
	char *settings = *reinterpret_cast<char **>(addr::kGameSettings);
	const GameKind kind = GameKindOfVtable(*reinterpret_cast<const uintptr_t *>(game));
	const char *why = nullptr;
	const Scope scope = ScopeOf(kind, settings, &why);
	if (scope == Scope::kAll) {
		AllPacks(why);
		return;
	}
	NeedAbout about;
	NeedMapFacts mapFacts;
	std::vector<std::string> savedLeft;
	std::vector<int> played;
	std::string source, seats;
	if (scope == Scope::kSaved) {
		const std::string save = layout::StringValue(reinterpret_cast<const char *>(addr::kSaveName), 260);
		if (save.empty() || !ModsNeedSavedLeft(save, savedLeft)) {
			AllPacks("a saved game or a replay with no note of the packs its game left out (written by an older version, or by a game that read every pack)");
			return;
		}
		about.savedLeft = &savedLeft;
		source = "\"" + save + "\" left out " + Join(savedLeft);
	}
	else {
		const std::string name = layout::StringValue(settings + 8, 260);
		if (name.empty()) {
			AllPacks("the game names no map");
			return;
		}
		source = "the map \"" + name + "\" is the game's, a pack's or a random one";
		const MapUse use = UseOfMap(kind, name);
		about.mapPack = use.pack;
		if (use.read) {
			std::string path;
			if (!ModsNeedMapFile(name, path, about.mapPack) || !ScanMapFile(path, mapFacts)) {
				AllPacks(("the map \"" + name + "\" could not be read here (it is not a file of the game folder or of a pack's, or is damaged)").c_str());
				return;
			}
			about.map = &mapFacts.facts;
			played = mapFacts.civs;
			source = "the map \"" + name + "\" names " + std::to_string(mapFacts.facts.names.size()) + " strings in " + std::to_string(mapFacts.files) + " files";
		}
		if (kind == GameKind::kAdventure || kind == GameKind::kConquest) {
			// The settings of these are not ours to change (what the game does with a Random or Mutable seat of an adventure is not known): a seat that asks for its
			// civilization to be drawn could play any, and every pack is read. A conquest's Mutable seat takes the civilization of its territory.
			if (const int asking = CivsSeatsRead(settings, kind != GameKind::kConquest, &played)) {
				AllPacks((std::to_string(asking) + " seats ask the game to draw their civilization, which could be any").c_str());
				return;
			}
		}
		else {
			// Online, every computer has the same seed and so draws the same civilizations; alone, any seed will do.
			const uint32_t seed = kind == GameKind::kMultiplayer ? Field<uint32_t>(settings, kSettingsSyncSeed) : static_cast<uint32_t>(GetTickCount() * 2654435761u ^ GetCurrentProcessId());
			if (kind == GameKind::kMultiplayer && (seed == 0 || seed == 0xffffffffu)) {
				AllPacks("the online game has no shared seed to draw the Random civilizations from");
				return;
			}
			char drawn[96];
			sprintf_s(drawn, "%d Random civilizations drawn (%s seed %08x)", CivsDrawAhead(settings, seed, &played), kind == GameKind::kMultiplayer ? "shared" : "local", seed);
			source += std::string("; ") + drawn;
		}
		for (const int race : played) seats += (seats.empty() ? "" : " ") + std::to_string(race);
	}
	std::map<std::string, std::vector<int>> civsOfPack;
	for (const Civ &c : CivsList()) {
		if (c.index < 10 || c.modFolder.empty()) continue;
		std::string folder = c.modFolder;
		std::transform(folder.begin(), folder.end(), folder.begin(), [](unsigned char ch) { return static_cast<char>(tolower(ch)); });
		civsOfPack[folder].push_back(c.index);
	}
	NeedReport report;
	g_wanted = ModsNeedPlan(civsOfPack, played, about, report);
	g_leftFolders = report.leftFolders;
	LogI("content", "load needed (%s game): %s; seats play %s; loaded: %s; left out: %s; %u class files hidden", GameKindName(kind), source.c_str(), seats.empty() ? "none" : seats.c_str(),
		Join(report.loaded).c_str(), Join(report.left).c_str(), report.hiddenClasses);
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
	ModsNeedSetHeld(ok, g_leftFolders);
	g_wanted.clear();
	g_leftFolders.clear();
}
