// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/helpfiles.h"

#include <fstream>
#include <algorithm>
#include <map>
#include <sstream>

#include "core/log.h"
#include "core/winpath.h"
#include "game/civs.h"
#include "game/helpabout.h"
#include "hooks/gamefiles.h"
#include "mods/mods.h"
#include "mods/vfs.h"

using winpath::GameDir;

bool HelpGameOwnText(std::string &out)
{
	if (VfsReadGameOwn("currentlang/help.xml", out)) return true;
	LogI("ui", "help: the game has no help.xml for this language");
	return false;
}

bool HelpEngineOwnText(std::string &out)
{
	// Only English: the game has no help.xml for it, and the other languages the game has none for (French...) have no text of ours.
	if (ModsLanguage() != "english") return false;
	std::ifstream in(GameDir() + "\\imperivm-resurrected\\help\\english.xml", std::ios::binary);
	if (!in) {
		LogW("ui", "help: imperivm-resurrected\\help\\english.xml is missing; English has no base help");
		return false;
	}
	std::ostringstream all;
	all << in.rdbuf();
	out = all.str();
	return !out.empty();
}

std::vector<HelpText> HelpPackTexts()
{
	std::vector<HelpText> out;
	const std::string &lang = ModsLanguage();
	if (lang.empty()) return out;
	const std::vector<Civ> civs = CivsList();
	// One entry per package: a ruleset mounts a folder of its own, before or after its package's (a hot switch puts it before).
	std::map<std::string, size_t> entryOf;
	for (const std::string &dir : ModsMountedDirs()) {
		const std::string pack = ModsPackFolder(dir);
		ModInfo info;
		const bool known = ModsFind(pack, info);
		const std::string name = known && !info.name.empty() ? info.name : pack;
		const auto added = entryOf.emplace(pack, out.size());
		if (added.second) out.push_back({name, {}, {}});
		HelpText &t = out[added.first->second];
		// As the language files of a package are served (LangLooseFile): a root file that is ignored is not read.
		std::vector<char> data;
		if (t.text.empty() && !ModsRootFileIgnored(pack, "currentlang/help.xml") && ReadGameFile(("mods/" + ModsDirVfsName(dir) + "/Local/" + lang + "/help.xml").c_str(), 1, data)) {
			t.text.assign(data.begin(), data.end());
		}
		if (known && added.second) {
			std::vector<std::string> names;
			for (const Civ &c : civs) {
				if (_stricmp(c.modFolder.c_str(), pack.c_str()) == 0) names.push_back(CivDisplayName(c));
			}
			t.about = HelpAboutEntries(info, names);
		}
	}
	out.erase(std::remove_if(out.begin(), out.end(), [](const HelpText &t) { return t.text.empty() && t.about.empty(); }), out.end());
	return out;
}
