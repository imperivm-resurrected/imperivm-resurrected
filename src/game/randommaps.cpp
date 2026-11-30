// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include "game/randommaps.h"
#include "core/log.h"
#include "mods/mods.h"

namespace {

// The value of attribute `name` in a tag's text, empty when it has none.
std::string Attr(const std::string &tag, const char *name)
{
	const std::string key = std::string(name) + "=\"";
	const size_t at = tag.find(key);
	if (at == std::string::npos) return "";
	const size_t from = at + key.size(), to = tag.find('"', from);
	return to == std::string::npos ? "" : tag.substr(from, to - from);
}

// The sizes a template opens to `players`, in the room's order.
std::vector<std::string> SizesFor(const std::string &text, int players)
{
	std::vector<std::string> out;
	for (const char *size : {"small", "medium", "large"}) {
		for (size_t at = text.find("<limit"); at != std::string::npos; at = text.find("<limit", at + 1)) {
			const std::string tag = text.substr(at, text.find('>', at) - at);
			if (Attr(tag, "map-size") == size && atoi(Attr(tag, "max-players").c_str()) >= players) {
				out.push_back(size);
				break;
			}
		}
	}
	return out;
}

}

std::vector<LeagueContentMapType> RandomMapTypesOfContent()
{
	std::vector<LeagueContentMapType> out;
	std::string names;
	for (const std::string &dir : ModsMountedDirs()) {
		WIN32_FIND_DATAA fd;
		HANDLE h = FindFirstFileA((dir + "\\data\\randommap\\*.rm.xml").c_str(), &fd);
		if (h == INVALID_HANDLE_VALUE) continue;
		do {
			if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
			LeagueContentMapType t;
			t.id = LeagueMapIdOfTemplate(fd.cFileName);
			// A type the game has: the mod only changes it.
			if (t.id.empty() || LeagueMapName(t.id)) continue;
			if (std::any_of(out.begin(), out.end(), [&t](const LeagueContentMapType &x) { return x.id == t.id; })) continue;
			std::ifstream in(dir + "\\data\\randommap\\" + fd.cFileName, std::ios::binary);
			const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
			t.sizes = SizesFor(text, 2);
			t.sizes4 = SizesFor(text, 4);
			if (t.sizes.empty()) continue;
			names += (names.empty() ? "" : ", ") + t.id;
			out.push_back(t);
		} while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	LogI("league", "random map types of the content: %s", names.empty() ? "none beyond the game's" : names.c_str());
	return out;
}
