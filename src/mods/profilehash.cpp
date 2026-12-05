// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/profilehash.h"

#include <string.h>

#include "mods/modrules.h"
#include "mods/rootrules.h"

std::string ProfileGameplayHash(const ModProfile &p, const std::vector<ModInfo> &mods)
{
	std::vector<mods_impl::RulesPart> parts;
	for (const std::string &folder : p.mods) {
		for (const ModInfo &m : mods) {
			// Mounting finds the folder ignoring case (ModsFind): a profile that says "mymod" for "MyMod" still plays its rules.
			if (_stricmp(m.folder.c_str(), folder.c_str()) != 0) continue;
			// "." marks a package whose root files that replace the game's are mounted (its own ruleset is in use): the key of a room has to say so,
			// or two computers with the same files would play with different ones (mods/rootrules.h). Packages that have no such files are unchanged.
			if (m.gameplay) parts.push_back({m.id, m.gameplayHash, ModsHasGlobalRoot(m) && mods_impl::RootGlobalApplies(m.folder, p.ruleset.pack) ? "." : ""});
			// The ruleset the profile mounts is part of what the players share, hashed apart from the package's root.
			const ModLayer *layer = ModsActiveLayer(p, m);
			if (layer && layer->gameplay) parts.push_back({m.id, layer->gameplayHash, layer->id});
		}
	}
	return mods_impl::RulesFingerprint(parts);
}
