// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/tipsfiles.h"

#include <string>
#include <vector>

#include "core/log.h"
#include "hooks/gamefiles.h"
#include "mods/mods.h"
#include "mods/vfs.h"

namespace {

void Add(std::vector<std::vector<Tip>> &lists, const std::string &source, const std::string &where, const std::string &text)
{
	if (text.size() > kTipsMaxBytes) {
		LogW("ui", "tips: %s is %u bytes, over the limit of %u; skipped", where.c_str(), static_cast<unsigned>(text.size()), static_cast<unsigned>(kTipsMaxBytes));
		return;
	}
	std::vector<Tip> tips = ParseTipsXml(text, source);
	if (tips.empty()) {
		LogW("ui", "tips: %s has no tip it could read; skipped", where.c_str());
		return;
	}
	LogI("ui", "tips: %d from %s", static_cast<int>(tips.size()), where.c_str());
	lists.push_back(std::move(tips));
}

}

std::vector<Tip> TipsRead()
{
	std::vector<std::vector<Tip>> lists;
	std::string text;
	if (VfsReadGameOwn("currentlang/tips.xml", text)) Add(lists, std::string(), "the game's currentlang\\tips.xml", text);
	else LogI("ui", "tips: the game has no tips.xml for this language");
	const std::string &lang = ModsLanguage();
	if (!lang.empty()) {
		for (const std::string &dir : ModsMountedDirs()) {
			const std::string pack = ModsPackFolder(dir);
			// As the language files of a package are served (LangLooseFile): a root file that is ignored is not read.
			if (ModsRootFileIgnored(pack, "currentlang/tips.xml")) continue;
			std::vector<char> data;
			if (!ReadGameFile(("mods/" + ModsDirVfsName(dir) + "/Local/" + lang + "/tips.xml").c_str(), 1, data)) continue;
			ModInfo info;
			const std::string name = ModsFind(pack, info) && !info.name.empty() ? info.name : pack;
			Add(lists, name, "the package " + pack, std::string(data.begin(), data.end()));
		}
	}
	return MergeTips(lists);
}

std::string TipsSignature()
{
	std::string sig = ModsLanguage();
	for (const std::string &dir : ModsMountedDirs()) sig += "|" + dir;
	return sig;
}
