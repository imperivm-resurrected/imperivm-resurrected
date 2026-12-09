// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/gamefiles.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <mutex>
#include <vector>

#include "core/log.h"
#include "core/sha256.h"
#include "mods/mods_internal.h"
#include "mods/pak.h"

namespace mods_impl {

namespace {
struct PakRef {
	std::string pak;
	uint32_t offset = 0, size = 0;
};
// Every name of the game's paks and loose folders, by "<language>\n<name>": the language of a local pak (its file name up to the first '_' or '.'), nothing for
// the Packs folder and the loose files. pak is the file that holds it (the loose file itself for those, from offset 0).
std::map<std::string, PakRef> g_allRefs;

// Every file below dir (not the folders), as game paths relative to the game folder.
void AddLooseFiles(const std::string &dir, const std::string &rel, GameFileSet &out)
{
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		const std::string name = fd.cFileName;
		if (name == "." || name == "..") continue;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) AddLooseFiles(dir + "\\" + name, rel + name + "/", out);
		else {
			const std::string real = RootGamePath(rel + name);
			out.insert(real);
			g_allRefs["\n" + real] = {dir + "\\" + name, 0, fd.nFileSizeLow};
		}
	} while (FindNextFileA(h, &fd));
	FindClose(h);
}

std::map<std::string, PakRef> g_dataRefs;

std::string LanguageOfPak(const std::string &fileName)
{
	std::string out = fileName.substr(0, fileName.find_first_of("_."));
	for (char &c : out) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return out;
}

void AddPakNames(const std::string &dir, bool onlyCurrentLang, GameFileSet &out, unsigned &paks)
{
	WIN32_FIND_DATAA fd;
	HANDLE h = FindFirstFileA((dir + "\\*.pak").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		std::vector<PakEntry> entries;
		if (!ReadPakIndex(dir + "\\" + fd.cFileName, entries)) continue;
		paks++;
		for (const PakEntry &e : entries) {
			const std::string name = RootGamePath(e.name);
			if (!onlyCurrentLang || name.compare(0, 12, "currentlang/") == 0) out.insert(name);
			if (!onlyCurrentLang && name.compare(0, 5, "data/") == 0) g_dataRefs[name] = {dir + "\\" + fd.cFileName, e.offset, e.size};
			if (!onlyCurrentLang || name.compare(0, 12, "currentlang/") == 0) g_allRefs[(onlyCurrentLang ? LanguageOfPak(fd.cFileName) : std::string()) + "\n" + name] = {dir + "\\" + fd.cFileName, e.offset, e.size};
		}
	} while (FindNextFileA(h, &fd));
	FindClose(h);
}

GameFileSet Load()
{
	const DWORD start = GetTickCount();
	GameFileSet out;
	unsigned paks = 0;
	const std::string game = GameDir();
	AddPakNames(game + "\\Packs", false, out, paks);
	AddPakNames(game + "\\local", true, out, paks);
	AddLooseFiles(game + "\\Units", "units/", out);
	AddLooseFiles(game + "\\Currentlang", "currentlang/", out);
	LogI("content", "the game's own files: %u names from %u packs and the loose folders (%lu ms)", static_cast<unsigned>(out.size()), paks, static_cast<unsigned long>(GetTickCount() - start));
	return out;
}
}

const GameFileSet &GameFiles()
{
	static GameFileSet files;
	static std::once_flag once;
	std::call_once(once, [] { files = Load(); });
	return files;
}

std::string GameFileHash(const std::string &realPath, const std::string &language, uint64_t size)
{
	GameFiles();
	auto ref = g_allRefs.end();
	if (!language.empty()) ref = g_allRefs.find(language + "\n" + realPath);
	if (ref == g_allRefs.end()) ref = g_allRefs.find("\n" + realPath);
	if (ref == g_allRefs.end() || ref->second.size != size) return "";
	HANDLE h = CreateFileA(ref->second.pak.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	if (h == INVALID_HANDLE_VALUE) return "";
	Sha256 sha;
	std::vector<char> buffer(1 << 20);
	bool ok = SetFilePointer(h, static_cast<LONG>(ref->second.offset), nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER;
	for (uint32_t left = ref->second.size; ok && left > 0;) {
		DWORD got = 0;
		const DWORD want = left < buffer.size() ? left : static_cast<DWORD>(buffer.size());
		ok = ReadFile(h, buffer.data(), want, &got, nullptr) && got == want;
		if (ok) sha.Add(buffer.data(), got);
		left -= want;
	}
	CloseHandle(h);
	return ok ? sha.Hex() : "";
}

bool GameFileText(const std::string &realPath, std::string &out)
{
	GameFiles();
	const auto it = g_dataRefs.find(realPath);
	if (it == g_dataRefs.end()) return false;
	HANDLE h = CreateFileA(it->second.pak.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	out.assign(it->second.size, '\0');
	DWORD got = 0;
	const bool ok = SetFilePointer(h, static_cast<LONG>(it->second.offset), nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
		(out.empty() || ReadFile(h, &out[0], it->second.size, &got, nullptr)) && got == it->second.size;
	CloseHandle(h);
	if (!ok) out.clear();
	return ok;
}

}
