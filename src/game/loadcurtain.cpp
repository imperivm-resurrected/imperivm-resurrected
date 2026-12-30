// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "addr/engine.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/log.h"
#include "core/replaymap.h"
#include "game/loadcurtain.h"
#include "game/gamehook.h"
#include "game/matchcopy.h"
#include "hooks/gamefiles.h"
#include "hooks/gameload.h"
#include "hooks/gamestate.h"
#include "mods/vfs.h"
#include "mods/vfsstats.h"

// A match exists, with its bars and windows, before its view is painted for the first time: until then the screen keeps
// what was there (the menus, the dialog that started it) under the new bars. From the moment a match is created or loaded
// until its view has been painted and shown whole, the screen keeps its last picture.
namespace {
// The curtain goes up for a load that has stopped asking for files for kIdleMs, or after kMaxMs (a load that keeps opening files is working, not stuck: a
// match with 13 packs took 39 s and the curtain lifted at 30 over a match that was not painted yet).
const DWORD kMaxMs = 30000, kHardMs = 180000, kIdleMs = 10000;

std::atomic<bool> g_up{false}, g_painted{false};
std::atomic<DWORD> g_since{0};

typedef void *(__fastcall *CreateGame_t)(void *ecx, void *edx);
typedef void *(__cdecl *LoadReplay_t)(const char *path);
typedef bool(__cdecl *MainMenuLoop_t)(void *settings, int *args);
typedef void *(__fastcall *MapViewCtor_t)(void *self, void *edx, void *a, void *b, void *c, int d);
typedef int(__fastcall *MapViewRender_t)(void *self, void *edx);
typedef int(__fastcall *ConquestMap_t)(void *ecx, void *edx);
CreateGame_t g_origCreateGame = nullptr;
ConquestMap_t g_origConquestMap = nullptr;
LoadReplay_t g_origLoadReplay = nullptr;
MainMenuLoop_t g_origMainMenuLoop = nullptr;
MapViewCtor_t g_origMapViewCtor = nullptr;
MapViewRender_t g_origMapViewRender = nullptr;
std::string g_missingMap;
std::vector<void (*)()> g_onMatchView, g_beforeMatch, g_onMatchEnd, g_onViewAgain;

bool LowerOnly(const char *why)
{
	if (g_up) return false;
	g_painted = false;
	g_since = GetTickCount();
	g_up = true;
	VfsLogPhase(nullptr);
	LogI("render", "loading curtain: the screen keeps its picture (%s)", why);
	return true;
}

void Lower(const char *why)
{
	if (!LowerOnly(why)) return;
	for (void (*callback)() : g_onMatchEnd) callback();
}

void LowerForLoad() { Lower("a game is loaded"); }

void *__fastcall HookCreateGame(void *ecx, void *edx)
{
	Lower("a match is created");
	return g_origCreateGame(ecx, edx);
}

void *__cdecl LoadReplayOrCopy(const char *path)
{
	void *error = nullptr;
	return MatchCopyLoad(path, error) ? error : g_origLoadReplay(path);
}

void *__cdecl RefuseReplay(const char *path)
{
	LogW("game", "replay not loaded: its map %s is not here (%s)", g_missingMap.c_str(), path);
	return *reinterpret_cast<void **>(addr::kErrInvalidFormat);
}

// The game builds the match without looking at whether its map could be loaded, and closes with an error when it is not there.
std::string MissingMapOf(const char *path)
{
	typedef int(__cdecl *VfsFileExists_t)(const char *path);
	const unsigned kReadMode = 1;
	std::vector<char> replay;
	if (!path || !ReadGameFile(path, kReadMode, replay)) return std::string();
	const std::string map = ReplayMapOf(replay);
	if (_strnicmp(map.c_str(), "Scenarios", 9) != 0 || reinterpret_cast<VfsFileExists_t>(addr::kVfsFileExists)((map + ".bfhp").c_str())) return std::string();
	return map;
}

void *__cdecl HookLoadReplay(const char *path)
{
	g_missingMap = MissingMapOf(path);
	if (!g_missingMap.empty()) return GameLoadReplayWithRules(path, &RefuseReplay);
	Lower("a replay is loaded");
	return GameLoadReplayWithRules(path, &LoadReplayOrCopy);
}

bool __cdecl HookMainMenuLoop(void *settings, int *args)
{
	LoadCurtainLift("back in the menus");
	for (void (*callback)() : g_onMatchEnd) callback();
	return g_origMainMenuLoop(settings, args);
}

// A conquest opens its map of territories inside the match, before any battle is painted.
int __fastcall HookConquestMap(void *ecx, void *edx)
{
	LoadCurtainLift("the map of the conquest");
	return g_origConquestMap(ecx, edx);
}

void *__fastcall HookMapViewCtor(void *self, void *edx, void *a, void *b, void *c, int d)
{
	// With the curtain down already it is the view of the match that loads; else that of the match being played, whose window the game makes
	// again when the size of its picture changes.
	if (LowerOnly("the view of a match is created")) {
		for (void (*callback)() : g_onViewAgain) callback();
	}
	void *view = g_origMapViewCtor(self, edx, a, b, c, d);
	for (void (*callback)() : g_onMatchView) callback();
	return view;
}

// The frame of the first paint is copied to the screen after the paint: the next paint starts once it has been shown whole.
int __fastcall HookMapViewRender(void *self, void *edx)
{
	if (g_painted && g_up) {
		for (void (*callback)() : g_beforeMatch) callback();
		LoadCurtainLift("the match is on screen");
	}
	const int painted = g_origMapViewRender(self, edx);
	if (painted && g_up) g_painted = true;
	return painted;
}
}

bool LoadCurtainUp()
{
	if (!g_up) return false;
	const DWORD age = GetTickCount() - g_since;
	if (age < kMaxMs) return true;
	if (age < kHardMs && vfsstats::IdleMs() < kIdleMs) return true;
	LoadCurtainLift("too long without painting the match");
	return false;
}

std::string LoadCurtainTakeMissingMap()
{
	return std::exchange(g_missingMap, {});
}

void LoadCurtainLift(const char *why)
{
	if (!g_up.exchange(false)) return;
	LogI("render", "loading curtain: lifted after %lu ms (%s)", GetTickCount() - g_since, why);
	VfsLogPhase("match load");
}

void LoadCurtainOnMatchView(void (*callback)())
{
	g_onMatchView.push_back(callback);
}

void LoadCurtainBeforeMatch(void (*callback)())
{
	g_beforeMatch.push_back(callback);
}

void LoadCurtainOnMatchEnd(void (*callback)())
{
	g_onMatchEnd.push_back(callback);
}

void LoadCurtainOnViewAgain(void (*callback)())
{
	g_onViewAgain.push_back(callback);
}

void InstallLoadCurtain(bool knownExe)
{
	if (!knownExe) return;
	const bool ok = HookFunction(addr::kCreateGameFromSettings, &HookCreateGame, &g_origCreateGame) &&
		HookFunction(addr::kLoadReplayFile, &HookLoadReplay, &g_origLoadReplay) &&
		HookFunction(addr::kRunMainMenuLoop, &HookMainMenuLoop, &g_origMainMenuLoop) &&
		HookFunction(addr::kMapViewCtor, &HookMapViewCtor, &g_origMapViewCtor) &&
		HookFunction(addr::kMapViewRender, &HookMapViewRender, &g_origMapViewRender) &&
		HookFunction(addr::kShowConquestGameDialog, &HookConquestMap, &g_origConquestMap) &&
		InstallGameLoadHook(knownExe);
	if (ok) OnGameLoading(&LowerForLoad);
	LogAt(ok ? kLogInfo : kLogError, "render", "loading curtain: %s", ok ? "ready" : "NOT available");
}
