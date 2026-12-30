// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "mods/gamefiles.h"
#include "mods/mods.h"
#include "mods/needload.h"
#include "mods/needplan.h"
#include "mods/vfs.h"

namespace {
std::string Lowered(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return s;
}
}

std::set<std::string> ModsNeedPlan(const std::map<std::string, std::vector<int>> &civsOfPack, const std::vector<int> &played, const std::string &mapPack, NeedReport &out)
{
	out = NeedReport();
	const ModProfile profile = ModsMountedProfile();
	std::vector<ModInfo> infos;
	for (const std::string &folder : profile.mods) {
		ModInfo m;
		if (ModsFind(folder, m) && m.forbidden.empty()) infos.push_back(std::move(m));
	}
	std::vector<NeedPack> packs;
	// The files a pack gives while it is mounted: its root and, for the package of the ruleset in use, that ruleset.
	std::vector<std::vector<std::string>> files;
	for (const ModInfo &m : infos) {
		NeedPack p;
		p.folder = m.folder;
		if (const auto it = civsOfPack.find(Lowered(m.folder)); it != civsOfPack.end()) p.civs = it->second;
		for (const ModDependency &d : m.requires) {
			for (const ModInfo &other : infos) {
				if (ModsIsMod(other, d.id, 0)) p.requires.push_back(other.folder);
			}
		}
		if (const ModLayer *layer = ModsActiveLayer(profile, m)) p.keepWhy = "its ruleset \"" + layer->id + "\" is in use";
		else if (!mapPack.empty() && _stricmp(mapPack.c_str(), m.folder.c_str()) == 0) p.keepWhy = "it has the map";
		packs.push_back(std::move(p));
		files.push_back(m.paths);
		if (const ModLayer *layer = ModsActiveLayer(profile, m)) files.back().insert(files.back().end(), layer->paths.begin(), layer->paths.end());
	}
	const std::vector<NeedVerdict> verdicts = NeedPlan(packs, played);
	std::vector<const std::vector<std::string> *> left, kept;
	for (size_t i = 0; i < packs.size(); i++) {
		const std::string name = infos[i].name.empty() ? infos[i].folder : infos[i].name;
		(verdicts[i].load ? kept : left).push_back(&files[i]);
		(verdicts[i].load ? out.loaded : out.left).push_back(name + " (" + (verdicts[i].load ? verdicts[i].why : "no seat plays its civilizations") + ")");
	}
	if (left.empty()) return {};
	const mods_impl::GameFileSet &game = mods_impl::GameFiles();
	std::set<std::string> hidden = NeedHidden(left, kept, [&](const std::string &path) { return game.count(path) != 0; });
	out.hiddenClasses = static_cast<unsigned>(hidden.size());
	return hidden;
}

void ModsNeedHide(const std::set<std::string> &hidden)
{
	VfsSetHiddenExtra(hidden);
}

unsigned ModsNeedEnd()
{
	return VfsSetHiddenExtra({});
}
