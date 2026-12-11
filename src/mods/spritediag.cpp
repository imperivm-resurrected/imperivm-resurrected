// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/spritediag.h"

#include <windows.h>

#include <cctype>
#include <mutex>
#include <set>
#include <string>

#include "addr/world.h"
#include "core/diagcap.h"
#include "core/log.h"
#include "hooks/hookcount.h"
#include "mods/mods.h"
#include "mods/spritesize.h"

namespace {

// LoadRLE is decompiled as (stream, error out) and its only caller pushes two arguments, but the decompiler also shows a read of one more stack word: the detour
// passes on four, which a cdecl function that takes two never looks at, so a third one would reach it too.
typedef void *(__cdecl *LoadRle_t)(void *a, void *b, void *c, void *d);
typedef void *(__cdecl *LoadRleFile_t)(const char *path, void **image);
LoadRle_t g_origLoadRle = nullptr;
LoadRleFile_t g_origLoadRleFile = nullptr;

// The file LoadRleFile is reading on this thread: it opens it and LoadRLE then reads its cells, on the same thread. Empty for a sprite that comes from
// another stream (a map's, a saved game's).
thread_local std::string t_file;

std::mutex g_lock;
std::set<std::string> g_logged;       // files already reported
std::set<std::string> g_oddFolders;   // folders of every odd sprite, reported or not

// The packs that have the file as a loose file (the game asks for "x.rle" and is given "x.rle.mmp" when it has one), or "game" when none does: it is the game's.
std::string PacksWith(const std::string &rel)
{
	std::string out;
	std::string disk;
	for (const std::string &dir : ModsMountedDirs()) {
		disk = dir + "\\" + rel;
		for (char &c : disk) {
			if (c == '/') c = '\\';
		}
		if (GetFileAttributesA(disk.c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributesA((disk + ".mmp").c_str()) == INVALID_FILE_ATTRIBUTES) continue;
		out += (out.empty() ? "" : ",") + ModsPackFolder(dir);
	}
	return out.empty() ? "game" : out;
}

// Plain data only: the pointer is the CRLE the game just made (width at +4, height at +8), read from a place this DLL does not own.
bool ReadSize(const void *rle, int &w, int &h)
{
	__try {
		w = *reinterpret_cast<const int *>(static_cast<const char *>(rle) + 4);
		h = *reinterpret_cast<const int *>(static_cast<const char *>(rle) + 8);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void NoteCell(const void *rle)
{
	int w = 0, h = 0;
	if (!ReadSize(rle, w, h) || !SpriteSizeReadable(w, h)) return;
	const bool thin = SpriteIsThin(w, h), big = SpriteIsBig(w, h);
	if (!thin && !big) return;
	const std::string file = t_file.empty() ? std::string("(not a sprite file)") : t_file;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!t_file.empty()) g_oddFolders.insert(SpriteFolder(t_file));
		if (!g_logged.insert(file).second) return;
	}
	if (!DiagCapTake(thin ? kDiagThinSprite : kDiagBigSprite, "content")) return;
	LogI("content", "graphics: oversized sprite %s %dx%d (%s, pack %s)", file.c_str(), w, h, thin ? "thin" : "big", file[0] == '(' ? "?" : PacksWith(file).c_str());
}

void *__cdecl HookLoadRle(void *a, void *b, void *c, void *d)
{
	void *rle = g_origLoadRle(a, b, c, d);
	if (rle) NoteCell(rle);
	return rle;
}

void *__cdecl HookLoadRleFile(const char *path, void **image)
{
	std::string before = t_file;
	if (path) {
		t_file = path;
		for (char &c : t_file) c = c == '\\' ? '/' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
	}
	void *result = g_origLoadRleFile(path, image);
	t_file = before;
	return result;
}

}

bool SpriteDiagFolderIsOdd(const std::string &folder)
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_oddFolders.count(folder) != 0;
}

void InstallSpriteDiag(bool knownExe)
{
	if (!knownExe) return;
	if (!HookInstall(addr::kLoadRle, &HookLoadRle, &g_origLoadRle) || !HookInstall(addr::kLoadRleFile, &HookLoadRleFile, &g_origLoadRleFile)) {
		LogW("content", "graphics: could not hook the reading of sprites; odd sprites are not reported");
	}
}
