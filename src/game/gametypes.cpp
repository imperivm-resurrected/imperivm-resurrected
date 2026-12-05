// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include "game/gametypes.h"
#include "core/log.h"
#include "core/winpath.h"
#include "mods/lang.h"
#include "mods/mods.h"
#include "mods/pak.h"
#include "mods/vfs.h"

namespace {

struct Script {
	int order = 0;
	std::string words;
	bool needsLimit = false;
};

std::string Lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return s;
}

bool HasLimit(const std::string &text)
{
	return text.find("ScoreLimit") != std::string::npos || text.find("TimeLimit") != std::string::npos;
}

// "2 [CM] COMPETITIVE CONQUEST.VS": its number and its words.
bool ParseName(const std::string &file, Script &s)
{
	std::string stem = file.substr(file.find_last_of("\\/") + 1);
	const size_t dot = stem.find_last_of('.');
	if (dot == std::string::npos || _stricmp(stem.c_str() + dot, ".vs") != 0) return false;
	stem.resize(dot);
	size_t i = 0;
	while (i < stem.size() && isdigit(static_cast<unsigned char>(stem[i]))) i++;
	s.order = i ? atoi(stem.substr(0, i).c_str()) : 1000;
	while (i < stem.size() && stem[i] == ' ') i++;
	s.words = stem.substr(i);
	return !s.words.empty() && _stricmp(s.words.c_str(), "alternative") != 0;
}

std::vector<GameTypeChoice> Read()
{
	std::map<std::string, Script> byWords;
	std::vector<PakEntry> entries;
	ReadPakIndex(winpath::GameDir() + "\\Packs\\data.pak", entries);
	for (const PakEntry &e : entries) {
		std::string rel = Lower(e.name);
		std::replace(rel.begin(), rel.end(), '\\', '/');
		if (rel.compare(0, 17, "data/gamescripts/") != 0 || rel.find('/', 17) != std::string::npos || VfsIsHidden(rel)) continue;
		Script s;
		if (!ParseName(e.name, s)) continue;
		std::string text;
		s.needsLimit = VfsReadUnpatched(rel, text) && HasLimit(text);
		byWords[Lower(s.words)] = s;
	}
	for (const std::string &dir : ModsMountedDirs()) {
		WIN32_FIND_DATAA fd;
		HANDLE h = FindFirstFileA((dir + "\\data\\gamescripts\\*.vs").c_str(), &fd);
		if (h == INVALID_HANDLE_VALUE) continue;
		do {
			Script s;
			if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !ParseName(fd.cFileName, s)) continue;
			std::ifstream in(dir + "\\data\\gamescripts\\" + fd.cFileName, std::ios::binary);
			s.needsLimit = HasLimit(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
			byWords[Lower(s.words)] = s;
		} while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	std::vector<Script> list;
	for (const auto &entry : byWords) list.push_back(entry.second);
	std::stable_sort(list.begin(), list.end(), [](const Script &a, const Script &b) { return a.order < b.order; });
	std::vector<GameTypeChoice> out;
	std::string names;
	for (const Script &s : list) {
		GameTypeChoice c;
		c.key = LangGameTextKeyOfWords(s.words);
		c.shown = GameTypeShown(c.key);
		c.needsLimit = s.needsLimit;
		names += (names.empty() ? "" : ", ") + c.key + (c.needsLimit ? " (limit)" : "");
		out.push_back(c);
	}
	LogI("room", "game types of the content: %s", names.empty() ? "none found" : names.c_str());
	return out;
}

}

std::vector<GameTypeChoice> GameTypesOfContent()
{
	static std::mutex lock;
	static std::vector<GameTypeChoice> types;
	static bool read = false;
	std::lock_guard<std::mutex> guard(lock);
	if (!read) {
		types = Read();
		read = !types.empty();
	}
	return types;
}

std::string GameTypeShown(const std::string &key)
{
	const std::string shown = LangGameTextShown(key);
	if (shown != key) return shown;
	// An English game without a table: the script's words, as a sentence.
	std::string words = Lower(key);
	if (!words.empty() && words[0] != '[') words[0] = static_cast<char>(toupper(static_cast<unsigned char>(words[0])));
	return words;
}
