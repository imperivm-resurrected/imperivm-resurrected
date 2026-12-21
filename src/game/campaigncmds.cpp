// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/campaigncmds.h"

#include <windows.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "addr/ui.h"
#include "core/log.h"
#include "game/cmdcheck.h"
#include "game/controls.h"
#include "game/gamehook.h"
#include "game/i1engine.h"
#include "mods/mods_campaign.h"

namespace {

// A campaign's data mod gives its classes Imperivm I's or Imperivm II's commands in data/commands/imperivm1.xml or imperivm2.xml,
// under the names of the game's own ("trainCLibyanFootman", "God's Gift", "hireheroC"), with only its classes as sources. The game
// finds a command by name with the first of the registry that has it (CCmdRegistry::IndexOfName 004e9000): Settlement::Research,
// CanResearch, CanAfford, Obj::ExecCmd and the AI's recruiting ask for it so. The campaign's AI got the game's command, which its
// buildings do not have, and recruited nothing; a game with the data mod enabled gave the game's AI the campaign's.
// CCmdDesc: +8 its name (std::string). The registry's vector of descriptors is at this - 0x10 .. this - 0xc.
const size_t kDescName = 0x08;
const ptrdiff_t kDescsBegin = -0x10, kDescsEnd = -0x0c;
const size_t kMaxDescs = 10000;

typedef int(__fastcall *IndexOfName_t)(void *self, void *edx, const char *name);
IndexOfName_t g_origIndexOfName = nullptr;

std::mutex g_lock;
// The names several commands have -> the index of each, with the campaign (1, 2) or the game (0) whose file gave it.
struct Owner {
	int index, game;
};
std::unordered_map<std::string, std::vector<Owner>> g_shared;
size_t g_indexed = 0;
bool g_indexedLastFile = false;

int GameOfFile(const std::string &file)
{
	if (file == "IMPERIVM1") return 1;
	if (file == "IMPERIVM2") return 2;
	return 0;
}

bool Descs(void *self, uintptr_t *&begin, uintptr_t *&end)
{
	__try {
		begin = *reinterpret_cast<uintptr_t **>(static_cast<char *>(self) + kDescsBegin);
		end = *reinterpret_cast<uintptr_t **>(static_cast<char *>(self) + kDescsEnd);
		return begin && end >= begin && static_cast<size_t>(end - begin) < kMaxDescs;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// Read again whenever the registry has more commands, or the file of its last one is known (the file is noted once it is read
// whole): it is filled once, at start-up.
void Index(uintptr_t *begin, uintptr_t *end)
{
	const size_t count = static_cast<size_t>(end - begin);
	const bool lastFile = count && !ControlsCommandFile(count - 1).empty();
	if (count == g_indexed && lastFile == g_indexedLastFile) return;
	g_indexedLastFile = lastFile;
	std::unordered_map<std::string, std::vector<Owner>> all;
	for (size_t i = 0; i < count; i++) {
		if (!begin[i]) continue;
		all[GameStringAt(reinterpret_cast<const char *>(begin[i]) + kDescName)].push_back({static_cast<int>(i), GameOfFile(ControlsCommandFile(i))});
	}
	g_shared.clear();
	int campaign = 0;
	for (auto &e : all) {
		if (e.second.size() < 2) continue;
		for (const Owner &o : e.second) campaign += o.game != 0;
		g_shared.emplace(e.first, std::move(e.second));
	}
	g_indexed = count;
	if (campaign) LogI("game", "commands: %d names shared by the game and a campaign's data mod, found as the campaign's only in its games", static_cast<int>(g_shared.size()));
}

int __fastcall HookIndexOfName(void *self, void *edx, const char *name)
{
	const int first = g_origIndexOfName(self, edx, name);
	if (first < 0 || !name) return first;
	uintptr_t *begin = nullptr, *end = nullptr;
	if (!Descs(self, begin, end)) return first;
	std::lock_guard<std::mutex> lock(g_lock);
	Index(begin, end);
	const auto it = g_shared.find(name);
	if (it == g_shared.end()) return first;
	// The AI prices its units as a match starts, before any unit tells which game it is.
	const int session = ModsCampaignSession(), game = session ? session : I1EngineGame();
	for (const int want : {game, 0}) {
		for (const Owner &o : it->second) {
			if (o.game == want) return o.index;
		}
	}
	return first;
}

}

void InstallCampaignCommands(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kCmdIndexOfName, &HookIndexOfName, &g_origIndexOfName))
		LogE("game", "commands: could not hook CCmdRegistry::IndexOfName; a campaign's commands and the game's of the same name are mixed up");
}
