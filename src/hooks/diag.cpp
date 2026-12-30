// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <intrin.h>

#include <cstring>
#include <set>
#include <string>
#include <cstdint>

#include "hooks/hookcount.h"
#include "hooks/diag.h"
#include "core/crashlog.h"
#include "core/log.h"
#include "hooks/tweaks.h"
#include "addr/engine.h"
#include "addr/state.h"
#include "addr/net.h"
#include "addr/script.h"
#include "addr/world.h"

namespace {
typedef void(__fastcall *SetPaused_t)(void *game, void *edx, int paused);
SetPaused_t g_origSetPaused = nullptr;

void __fastcall HookSetPaused(void *game, void *edx, int paused)
{
	const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress());
	if (ret == addr::kAdvanceTickCaller && TweaksOnlyHumanOnline(game) && !TweaksTurnMayPause()) {
		static int ignored = 0;
		if (ignored++ < 10) {
			const char *t = *reinterpret_cast<char **>(addr::kTransport);
			const int req = t ? *reinterpret_cast<int *>(const_cast<char *>(t) + 0x3f8) : -1, last = t ? *reinterpret_cast<int *>(const_cast<char *>(t) + 0x68) : -1;
			const int p90 = t ? *reinterpret_cast<int *>(const_cast<char *>(t) + 0x90) : -1, p94 = t ? *reinterpret_cast<int *>(const_cast<char *>(t) + 0x94) : -1;
			LogW("game", "pause: the network wanted to toggle the pause (to SetPaused(%d)); ignored because you are the only human in the game. Transport: request of this tick %d, of the previous %d, +0x90 %d, +0x94 %d", paused, req, last, p90, p94);
		}
		return;
	}
	g_origSetPaused(game, edx, paused);
}

typedef const char *(__cdecl *CreateEntityImage_t)(const char *path, int a, int b, int c, void **out);
CreateEntityImage_t g_origCreateEntityImage = nullptr;

const char *__cdecl HookCreateEntityImage(const char *path, int a, int b, int c, void **out)
{
	const char *err = g_origCreateEntityImage(path, a, b, c, out);
	static int logged = 0;
	if (err && logged++ < 20) {
		char what[80];
		if (reinterpret_cast<uintptr_t>(err) > 0x10000 && !IsBadStringPtrA(err, 64)) snprintf(what, sizeof(what), "%.60s", err);
		else snprintf(what, sizeof(what), "code %p", static_cast<const void *>(err));
		LogW("game", "diagnostics: could not load image '%s' of an entity (%s). If the game closes now, this is why: the .rle or .bmp file with that name is missing in the mod",
			path ? path : "?", what);
	}
	return err;
}
const char *(*g_classNameMapper)(void *registry, const char *name, std::string &buffer) = nullptr;
typedef void *(__fastcall *CreateObject_t)(void *self, void *edx, const char *name, void **out);
CreateObject_t g_origCreateObject = nullptr;

void *__fastcall HookCreateObject(void *self, void *edx, const char *name, void **out)
{
	std::string translated;
	const char *actual = name && g_classNameMapper ? g_classNameMapper(self, name, translated) : name;
	void *r = g_origCreateObject(self, edx, actual, out);
	if (out && *out == nullptr) {
		static std::set<std::string> seen;
		static int count = 0;
		if (name && count < 100 && seen.insert(name).second) {
			count++;
			LogW("script", "could not create an object of class '%s' (that class does not exist or cannot be created)", name);
		}
	}
	return r;
}

}

void DiagSetClassNameMapper(const char *(*mapper)(void *registry, const char *name, std::string &buffer))
{
	g_classNameMapper = mapper;
}

// The game can close with no crash at all (the log ends "cleanly"): these say who asked for it.
typedef void(WINAPI *ExitProcess_t)(UINT);
ExitProcess_t g_origExitProcess = nullptr;
typedef void(WINAPI *PostQuitMessage_t)(int);
PostQuitMessage_t g_origPostQuit = nullptr;

void WINAPI HookExitProcess(UINT code)
{
	LogI("crash", "exit: ExitProcess(%u)", code);
	CrashLogCaller("exit");
	g_origExitProcess(code);
}

void WINAPI HookPostQuitMessage(int code)
{
	LogI("crash", "exit: PostQuitMessage(%d)", code);
	CrashLogCaller("exit");
	g_origPostQuit(code);
}

void InstallExitTrace()
{
	const auto exitProcess = reinterpret_cast<void *>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "ExitProcess"));
	const auto postQuit = reinterpret_cast<void *>(GetProcAddress(GetModuleHandleA("user32.dll"), "PostQuitMessage"));
	if (exitProcess) HookInstall(exitProcess, reinterpret_cast<void *>(&HookExitProcess), reinterpret_cast<void **>(&g_origExitProcess));
	if (postQuit) HookInstall(postQuit, reinterpret_cast<void *>(&HookPostQuitMessage), reinterpret_cast<void **>(&g_origPostQuit));
}

void InstallDiag(bool knownExe)
{
	InstallExitTrace();
	if (!knownExe) return;
	if (!HookInstall(addr::kSetPaused, &HookSetPaused, &g_origSetPaused)) {
		LogE("game", "diagnostics: could not hook SetPaused");
	}
	if (!HookInstall(addr::kCreateEntityImage, &HookCreateEntityImage, &g_origCreateEntityImage)) {
		LogE("game", "diagnostics: could not hook CreateEntityImage");
	}
	if (!HookInstall(addr::kCreateObject, &HookCreateObject, &g_origCreateObject)) {
		LogE("game", "diagnostics: could not hook CreateObject");
	}
}
