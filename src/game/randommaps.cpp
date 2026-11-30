// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include "game/randommaps.h"
#include "core/log.h"
#include "mods/downloads.h"
#include "mods/mods.h"

namespace {

std::string ReadAll(const std::string &path)
{
	std::ifstream in(path, std::ios::binary);
	return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The value of attribute `name` in a tag's text, after a blank; empty when it has none.
std::string Attr(const std::string &tag, const char *name)
{
	const std::string key = std::string(name) + "=\"";
	for (size_t at = tag.find(key); at != std::string::npos; at = tag.find(key, at + 1)) {
		if (at && !isspace(static_cast<unsigned char>(tag[at - 1]))) continue;
		const size_t from = at + key.size(), to = tag.find('"', from);
		return to == std::string::npos ? "" : tag.substr(from, to - from);
	}
	return "";
}

// Every tag named `name` in the text, each as its text up to its '>'.
std::vector<std::string> Tags(const std::string &text, const char *name)
{
	std::vector<std::string> out;
	const std::string open = std::string("<") + name;
	for (size_t at = text.find(open); at != std::string::npos; at = text.find(open, at + 1)) {
		const size_t end = text.find('>', at);
		if (end == std::string::npos) break;
		out.push_back(text.substr(at, end - at));
	}
	return out;
}

// The sizes a template opens to `players`, in the room's order.
std::vector<std::string> SizesFor(const std::vector<std::string> &limits, int players)
{
	std::vector<std::string> out;
	for (const char *size : {"small", "medium", "large"}) {
		for (const std::string &tag : limits) {
			if (Attr(tag, "map-size") == size && atoi(Attr(tag, "max-players").c_str()) >= players) {
				out.push_back(size);
				break;
			}
		}
	}
	return out;
}

// A text's translation in a mod's game.loc.xml (`result` of the entry whose `text` it is); empty when it has none.
std::string Translated(const std::string &loc, const std::string &english)
{
	for (const std::string &tag : Tags(loc, "translationtableentry")) {
		if (Attr(tag, "text") == english) return Attr(tag, "result");
	}
	return "";
}

std::string Lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return s;
}

}

std::vector<LeagueContentMapType> RandomMapTypesOfContent()
{
	const std::vector<ModInfo> mods = ModsList();
	std::vector<LeagueContentMapType> out;
	std::string names;
	for (const std::string &dir : ModsMountedDirs()) {
		const std::string folder = dir.substr(dir.find_last_of('\\') + 1);
		const auto mod = std::find_if(mods.begin(), mods.end(), [&folder](const ModInfo &m) { return Lower(m.folder) == Lower(folder); });
		std::map<std::string, std::string> locs;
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
			const std::string text = ReadAll(dir + "\\data\\randommap\\" + fd.cFileName);
			const std::vector<std::string> limits = Tags(text, "limit");
			t.sizes = SizesFor(limits, 2);
			t.sizes4 = SizesFor(limits, 4);
			if (t.sizes.empty()) continue;
			const std::vector<std::string> head = Tags(text, "map-template");
			t.nameEn = head.empty() ? std::string() : Attr(head.front(), "name");
			for (const char *lang : {"spanish", "italian"}) {
				std::string &loc = locs[lang];
				if (loc.empty()) loc = ReadAll(dir + "\\Local\\" + lang + "\\GAME.LOC.XML");
				(lang[0] == 's' ? t.nameEs : t.nameIt) = t.nameEn.empty() ? std::string() : Translated(loc, t.nameEn);
			}
			// The picture of its shape: the template's bitmap folder, coloured by what each colour of it means.
			const std::vector<std::string> bitmap = Tags(text, "bitmap");
			std::string folderOf = bitmap.empty() ? std::string() : Attr(bitmap.front(), "file");
			std::replace(folderOf.begin(), folderOf.end(), '/', '\\');
			if (!folderOf.empty()) t.bitmapDir = dir + "\\" + folderOf;
			for (const std::string &code : Tags(text, "color-code")) {
				const uint32_t rgb = static_cast<uint32_t>(atoi(Attr(code, "red").c_str()) & 0xff) << 16 | static_cast<uint32_t>(atoi(Attr(code, "green").c_str()) & 0xff) << 8 |
					static_cast<uint32_t>(atoi(Attr(code, "blue").c_str()) & 0xff);
				t.codes.push_back({rgb, Attr(code, "meaning")});
			}
			if (mod != mods.end()) {
				t.gbId = mod->gbId;
				t.gbFile = DlInstalledGbFile(*mod);
			}
			names += (names.empty() ? "" : ", ") + t.id;
			out.push_back(t);
		} while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	LogI("league", "random map types of the content: %s", names.empty() ? "none beyond the game's" : names.c_str());
	return out;
}
