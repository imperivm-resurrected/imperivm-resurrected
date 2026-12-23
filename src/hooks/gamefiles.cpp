// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "hooks/gamefiles.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "addr/engine.h"

namespace {

typedef void *(__cdecl *VfsOpen_t)(const char *path, unsigned mode, void *err);
typedef const char *(__fastcall *CFileRead_t)(void *self, void *edx, void *buf, unsigned len, unsigned *read);
typedef void(__fastcall *CFileDelete_t)(void *self, void *edx, int flags);
typedef const char *(__cdecl *FindFirst_t)(void *find, const char *pattern);
typedef const char *(__cdecl *FindNext_t)(void *find);
typedef int(__cdecl *FindClose_t)(void *find);

// The game's search, larger than the 60 bytes it keeps on its own stack: whose it is, the entry's attributes and its name.
struct Find {
	void *service = nullptr;
	uint32_t unknown[2] = {};
	uint32_t attributes = 0;
	const char *name = nullptr;
	uint32_t rest[59] = {};
};
static_assert(offsetof(Find, attributes) == 0xc && offsetof(Find, name) == 0x10, "the game's file search");

}

bool ReadGameFile(const char *path, unsigned mode, std::vector<char> &out)
{
	auto open = *reinterpret_cast<VfsOpen_t *>(addr::kVfsOpenFilePtr);
	char err[64] = {};
	void *file = open ? open(path, mode, err) : nullptr;
	if (!file) {
		return false;
	}
	void **vtable = *reinterpret_cast<void ***>(file);
	auto read = reinterpret_cast<CFileRead_t>(vtable[0xc / 4]);
	auto destroy = reinterpret_cast<CFileDelete_t>(vtable[0x8 / 4]);
	out.clear();
	char buf[65536];
	for (;;) {
		unsigned got = 0;
		const char *e = read(file, nullptr, buf, sizeof(buf), &got);
		if (got) {
			out.insert(out.end(), buf, buf + got);
		}
		if (e || got == 0) {
			break;
		}
	}
	destroy(file, nullptr, 1);
	return true;
}

std::vector<std::string> ListGameFiles(const char *folder)
{
	std::vector<std::string> names;
	Find find;
	const char *err = reinterpret_cast<FindFirst_t>(addr::kVfsFindFirst)(&find, folder);
	if (err) return names;
	while (!err) {
		if (find.name && !(find.attributes & FILE_ATTRIBUTE_DIRECTORY)) {
			std::string name = find.name;
			std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
			names.push_back(name);
		}
		err = reinterpret_cast<FindNext_t>(addr::kVfsFindNext)(&find);
	}
	reinterpret_cast<FindClose_t>(addr::kVfsFindClose)(&find);
	// The same file in the game and in a mod is one.
	std::sort(names.begin(), names.end());
	names.erase(std::unique(names.begin(), names.end()), names.end());
	return names;
}
