// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/helpfiles.h"

#include "core/log.h"
#include "hooks/gamefiles.h"
#include "mods/mods.h"
#include "mods/vfs.h"

bool HelpGameOwnText(std::string &out)
{
	if (VfsReadGameOwn("currentlang/help.xml", out)) return true;
	LogI("ui", "help: the game has no help.xml for this language");
	return false;
}

std::vector<HelpText> HelpPackTexts()
{
	std::vector<HelpText> out;
	const std::string &lang = ModsLanguage();
	if (lang.empty()) return out;
	for (const std::string &dir : ModsMountedDirs()) {
		const std::string pack = ModsPackFolder(dir);
		// As the language files of a package are served (LangLooseFile): a root file that is ignored is not read.
		if (ModsRootFileIgnored(pack, "currentlang/help.xml")) continue;
		std::vector<char> data;
		if (!ReadGameFile(("mods/" + ModsDirVfsName(dir) + "/Local/" + lang + "/help.xml").c_str(), 1, data)) continue;
		ModInfo info;
		out.push_back({ModsFind(pack, info) && !info.name.empty() ? info.name : pack, std::string(data.begin(), data.end())});
	}
	return out;
}
