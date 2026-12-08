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
std::optional<bool> g_stagedRule, g_replayRule, g_previousRule;
void *g_previousSettings = nullptr;

std::string ReplayPathKey(std::string path)
{
	for (char &c : path) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return path;
}

std::optional<bool> ReadReplayRule(const char *path)
{
	const std::string key = ReplayPathKey(path ? path : "");
	const std::string staged = std::exchange(g_stagedPath, {});
	if (!key.empty() && key == staged) return g_stagedRule;
	if (key.empty() || key.find("/spectator/") != std::string::npos) return std::nullopt;
	Json side;
	if (!ReadJsonFile(winpath::GameDir() + "\\" + path + ".mods.json", side) || !side.GetBool("online")) return std::nullopt;
	const Json *rule = side.Get("freeUnitAttachment");
	if (!rule || rule->type != Json::Bool) return std::nullopt;
	return rule->b;
}
}

bool GameIsMultiplayer()
{
	void *game = *reinterpret_cast<void **>(addr::kGame);
	return game && *reinterpret_cast<uintptr_t *>(game) == addr::kMultiplayerVtable;
}

std::optional<bool> GameReplayFreeAttachment()
{
	if (!g_replayRule && !g_previousRule) return std::nullopt;
	if (!reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)()) return std::nullopt;
	if (g_previousSettings && g_previousSettings == *reinterpret_cast<void **>(addr::kGameSettings)) return g_previousRule;
	return g_replayRule;
}

void GameStageReplayFreeAttachment(const std::string &vfsPath, std::optional<bool> freeAttach)
{
	g_stagedPath = ReplayPathKey(vfsPath);
	g_stagedRule = freeAttach;
}

void *GameLoadReplayWithRules(const char *vfsPath, void *(__cdecl *load)(const char *))
{
	g_previousRule = GameReplayFreeAttachment();
	g_previousSettings = *reinterpret_cast<void **>(addr::kGameSettings);
	g_replayRule = ReadReplayRule(vfsPath);
	void *error = load(vfsPath);
	if (error) g_replayRule = g_previousSettings == *reinterpret_cast<void **>(addr::kGameSettings) ? g_previousRule : std::nullopt;
	g_previousSettings = nullptr;
	g_previousRule.reset();
	return error;
}
