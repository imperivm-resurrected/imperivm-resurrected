// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/matchdiag.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "addr/classcache.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/crashlog.h"
#include "core/diagcap.h"
#include "core/log.h"
#include "game/civs.h"
#include "game/cmdcheck.h"
#include "game/gamelayout.h"
#include "mods/spritediag.h"
#include "mods/spritesize.h"

// The class registry is a tree of CVXScriptClass (its id at +4, its entity file at +0x74, as in unitpreload.cpp). Every map object that has a handle is
// in the handle table (addr::kHandleTable, 65536 words: a pointer to the object, or a number while the slot is free) with its class at +0x3c. Whether the trees
// and the other decorations of a random map are in that table is a guess: the game keeps them as numbers of g_decorEntities (see LoadDecorsIni), so the count
// of the decor types is logged apart.

namespace {

const unsigned kHandles = 0x10000, kMaxClasses = 65536, kDecorTypes = 256, kMinPointer = 0x10000;
const int kTop = 10, kOddLines = 5;

void Collect(char *node, char *head, std::vector<char *> &out, int depth)
{
	if (!node || node == head || depth > 128 || out.size() >= kMaxClasses) return;
	Collect(*reinterpret_cast<char **>(node), head, out, depth + 1);
	if (char *cls = *reinterpret_cast<char **>(node + 0x28)) out.push_back(cls);
	Collect(*reinterpret_cast<char **>(node + 8), head, out, depth + 1);
}

// Only plain data in here, so the __try can protect it. The class of the object a handle slot holds, or null.
char *ClassOfSlot(unsigned slot)
{
	__try {
		char *object = reinterpret_cast<char **>(addr::kHandleTable)[slot];
		if (reinterpret_cast<uintptr_t>(object) < kMinPointer) return nullptr;
		return *reinterpret_cast<char **>(object + 0x3c);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return nullptr;
	}
}

unsigned Word(uintptr_t address)
{
	return *reinterpret_cast<volatile unsigned *>(address);
}

struct Counted {
	std::string id, entity;
	unsigned count = 0;
};

void LogCounts(char *registry, const std::vector<char *> &classes, int preloaded)
{
	unsigned decors = 0;
	for (unsigned i = 0; i < kDecorTypes; i++) {
		if (reinterpret_cast<void *const *>(addr::kDecorEntities)[i]) decors++;
	}
	int lowest = 0, highest = 0;
	size_t modCivs = 0;
	for (const Civ &c : CivsList()) {
		if (!modCivs++ || c.index < lowest) lowest = c.index;
		highest = (std::max)(highest, c.index);
	}
	std::string players;
	for (int player = 1; player <= layout::kSettingsEntryCount; player++) {
		const int race = CivsPlayerCiv(player);
		if (race >= 0) players += (players.empty() ? "" : " ") + std::to_string(player) + ":" + std::to_string(race);
	}
	LogI("game", "match: %d classes registered (%zu walked), %u entities cached by name and %u by pointer, %u decor types set, %d unit classes preloaded; %zu mod civilizations, index %d..%d; players %s",
		*reinterpret_cast<int *>(registry + 0xc), classes.size(), Word(addr::kEntityNameCount), Word(addr::kEntityPointerCount), decors, preloaded, modCivs, lowest, highest,
		players.c_str());
}

void LogObjects(const std::vector<char *> &classes)
{
	std::set<char *> known(classes.begin(), classes.end());
	std::map<char *, unsigned> counts;
	unsigned objects = 0;
	g_crashLogQuiet++;
	for (unsigned slot = 0; slot < kHandles; slot++) {
		char *cls = ClassOfSlot(slot);
		if (cls && known.count(cls)) {
			counts[cls]++;
			objects++;
		}
	}
	g_crashLogQuiet--;
	std::vector<Counted> list;
	for (const auto &c : counts) list.push_back({GameStringAt(c.first + 4), GameStringAt(c.first + 0x74), c.second});
	std::sort(list.begin(), list.end(), [](const Counted &a, const Counted &b) { return a.count != b.count ? a.count > b.count : a.id < b.id; });
	std::string top;
	for (size_t i = 0; i < list.size() && i < static_cast<size_t>(kTop); i++) top += (i ? " " : "") + list[i].id + "=" + std::to_string(list[i].count);
	if (DiagCapTake(kDiagMatch, "game")) LogI("game", "match: %u objects of %zu classes in the handle table; the most numerous: %s", objects, list.size(), top.c_str());
	// The objects whose entity has a sprite the engine found too big or too thin (the entity folder is where its sprites are: a guess that holds for the game's own).
	int odd = 0;
	for (const Counted &c : list) {
		if (!SpriteDiagFolderIsOdd(SpriteEntityFolder(c.entity))) continue;
		if (odd++ >= kOddLines || !DiagCapTake(kDiagMatch, "game")) break;
		LogI("game", "match: %u objects of the class %s use the entity %s, which has an oversized sprite", c.count, c.id.c_str(), c.entity.c_str());
	}
}

}

void MatchDiagLog(int preloaded)
{
	char *registry = *reinterpret_cast<char **>(addr::kRegistry);
	if (!registry) return;
	char *head = *reinterpret_cast<char **>(registry + 4);
	if (!head) return;
	std::vector<char *> classes;
	Collect(*reinterpret_cast<char **>(head + 4), head, classes, 0);
	if (DiagCapTake(kDiagMatch, "game")) LogCounts(registry, classes, preloaded);
	LogObjects(classes);
}
