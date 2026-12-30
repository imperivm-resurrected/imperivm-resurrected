// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "hooks/gamestate.h"

#include <cctype>
#include <cstdint>
#include <utility>

#include "addr/net.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/json.h"
#include "core/winpath.h"

namespace {
// All three replay operations run on the game thread. The previous replay can still be alive while the new file is loading.
std::string g_stagedPath;
ReplayRules g_stagedRules;
std::optional<ReplayRules> g_replayRules, g_previousRules;
unsigned g_loads = 0;
void *g_previousSettings = nullptr;

std::string ReplayPathKey(std::string path)
{
	for (char &c : path) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return path;
}

ReplayRules ReadReplayRules(const char *path)
{
	ReplayRules rules;
	const std::string key = ReplayPathKey(path ? path : "");
	const std::string staged = std::exchange(g_stagedPath, {});
	if (!key.empty() && key == staged) return g_stagedRules;
	if (key.empty() || key.find("/spectator/") != std::string::npos) return rules;
	Json side;
	if (!ReadJsonFile(winpath::GameDir() + "\\" + path + ".mods.json", side)) return rules;
	rules.keepsRepeated = side.GetBool("keepsRepeatedOrders");
	rules.shortQueue = side.GetBool("shortOrderQueue");
	const Json *attach = side.Get("freeUnitAttachment");
	if (side.GetBool("online") && attach && attach->type == Json::Bool) rules.freeAttach = attach->b;
	return rules;
}
}

bool GameIsMultiplayer()
{
	void *game = *reinterpret_cast<void **>(addr::kGame);
	return game && *reinterpret_cast<uintptr_t *>(game) == addr::kMultiplayerVtable;
}

ReplayRules GameReplayRules()
{
	if (!g_replayRules && !g_previousRules) return {};
	if (!reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)()) return {};
	const bool previous = g_previousSettings && g_previousSettings == *reinterpret_cast<void **>(addr::kGameSettings);
	return (previous ? g_previousRules : g_replayRules).value_or(ReplayRules());
}

void GameStageReplayRules(const std::string &vfsPath, const ReplayRules &rules)
{
	g_stagedPath = ReplayPathKey(vfsPath);
	g_stagedRules = rules;
}

unsigned GameReplayLoads() { return g_loads; }

void *GameLoadReplayWithRules(const char *vfsPath, void *(__cdecl *load)(const char *))
{
	g_previousRules = GameReplayRules();
	g_previousSettings = *reinterpret_cast<void **>(addr::kGameSettings);
	g_replayRules = ReadReplayRules(vfsPath);
	void *error = load(vfsPath);
	g_loads++;
	if (error) g_replayRules = g_previousSettings == *reinterpret_cast<void **>(addr::kGameSettings) ? g_previousRules : std::nullopt;
	g_previousSettings = nullptr;
	g_previousRules.reset();
	return error;
}
