// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/helpfiles.h"

#include <fstream>
#include <set>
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
	std::set<std::string> aboutDone;
	for (const std::string &dir : ModsMountedDirs()) {
		const std::string pack = ModsPackFolder(dir);
		ModInfo info;
		const bool known = ModsFind(pack, info);
		const std::string name = known && !info.name.empty() ? info.name : pack;
		HelpText t;
		t.name = name;
		// As the language files of a package are served (LangLooseFile): a root file that is ignored is not read.
		std::vector<char> data;
		if (!ModsRootFileIgnored(pack, "currentlang/help.xml") && ReadGameFile(("mods/" + ModsDirVfsName(dir) + "/Local/" + lang + "/help.xml").c_str(), 1, data)) {
			t.text.assign(data.begin(), data.end());
		}
		// The About page goes with the first folder of the package that is mounted (a ruleset's folder comes after its package's own).
		if (known && aboutDone.insert(pack).second) {
			std::vector<std::string> names;
			for (const Civ &c : civs) {
				if (_stricmp(c.modFolder.c_str(), pack.c_str()) == 0) names.push_back(CivDisplayName(c));
			}
			t.about = HelpAboutEntries(info, names);
		}
		if (!t.text.empty() || !t.about.empty()) out.push_back(std::move(t));
	}
	return out;
}
