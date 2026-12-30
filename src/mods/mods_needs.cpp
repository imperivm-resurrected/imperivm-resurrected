// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <algorithm>
#include "MinHook.h"
#include "hooks/hookcount.h"
#include "core/legacy.h"
#include "i18n/tr.h"
#include "core/log.h"
#include "core/sha256.h"
#include "core/pathsafe.h"
#include "mods/modvars.h"
#include "mods/civindices.h"
#include "addr/engine.h"

#include "mods/rulesetauto.h"
#include "mods/mods_internal.h"

using namespace mods_impl;

bool ModNeeds::Satisfied() const
{
	for (const ModNeed &m : mods) {
		if (!m.inProfile) return false;
	}
	return true;
}

bool ModNeeds::AllInstalled() const
{
	for (const ModNeed &m : mods) {
		if (!m.installed) return false;
	}
	return true;
}

std::vector<std::string> ModNeeds::Names(bool onlyMissing) const
{
	std::vector<std::string> out;
	for (const ModNeed &m : mods) {
		if (onlyMissing && m.inProfile) continue;
		out.push_back((m.name.empty() ? m.folder : m.name) + (m.version.empty() ? "" : " " + m.version));
	}
	return out;
}

ModNeeds ModsNeededFor(const std::string &gamePath, const std::string &profile)
{
	ModNeeds out;
	Json j;
	if (!ReadJsonFile(GameDir() + "\\" + gamePath + ".mods.json", j)) return out;
	out.profile = LegacyProfileName(j.GetString("profile"));
	const ModProfile p = profile.empty() ? ModsMountedProfile() : ModsLoadProfile(profile);
	const std::vector<ModInfo> installed = ModsList();
	const Json *mods = j.Get("mods");
	if (!mods) return out;
	for (const Json &e : mods->arr) {
		ModNeed n;
		n.folder = e.GetString("folder");
		n.id = e.GetString("id");
		n.name = e.GetString("name");
		n.version = e.GetString("version");
		n.ruleset = e.GetString("ruleset");
		n.packageEntry = n.ruleset.empty() && e.GetBool(kSaveRulesetPackageField, false);
		out.folders.push_back(n.folder);
		const Json *tp = e.Get("kind");
		const bool typed = tp && tp->type == Json::String && ModsKindFromId(tp->str) >= 0;
		// A package whose rules were in a ruleset counts as rules content whatever its root is.
		const bool ownRules = !n.ruleset.empty() || n.packageEntry;
		if (!ownRules && typed && ModsKindFromId(tp->str) != kModRules) continue;
		if (!ownRules && !typed) {
			const Json *gp = e.Get("gameplay");
			if (gp ? !gp->b : e.GetString("fingerprint").empty()) continue;
		}
		bool notRulesNow = false;
		for (const ModInfo &m : installed) {
			if ((!n.id.empty() && _stricmp(m.id.c_str(), n.id.c_str()) == 0) || _stricmp(m.folder.c_str(), n.folder.c_str()) == 0) {
				n.installed = true;
				n.installedFolder = m.folder;
				notRulesNow = !ModsIsRulesPack(m);
				break;
			}
		}
		if (!typed && notRulesNow && !ownRules) continue;
		for (const std::string &f : p.mods) {
			ModInfo m;
			if (_stricmp(f.c_str(), n.folder.c_str()) == 0 || (ModsFind(f, m) && !n.id.empty() && _stricmp(m.id.c_str(), n.id.c_str()) == 0)) {
				// Enabled, but with the ruleset the game was saved with (or with none, if it was saved with none).
				// The package itself as the ruleset has no layer id: it is its own case, not the game's own rules.
				const bool mountedEntry = p.ruleset.id.empty() && !p.ruleset.pack.empty() && _stricmp(p.ruleset.pack.c_str(), f.c_str()) == 0 && ModsFind(f, m) && ModsHasGlobalRoot(m);
				n.inProfile = _stricmp(ModsRulesetOf(p.ruleset, f).c_str(), n.ruleset.c_str()) == 0 && mountedEntry == n.packageEntry;
				break;
			}
		}
		if (ownRules && n.installed) {
			out.ruleset.pack = n.installedFolder;
			out.ruleset.id = n.ruleset;
		}
		out.mods.push_back(n);
	}
	return out;
}

bool ModsSavedRuleset(const std::string &gamePath, AutoEntry &out)
{
	out = AutoEntry();
	Json j;
	const bool absolute = gamePath.size() > 1 && (gamePath[1] == ':' || gamePath[0] == '\\' || gamePath[0] == '/');
	if (!ReadJsonFile((absolute ? gamePath : GameDir() + "\\" + gamePath) + ".mods.json", j)) return false;
	// Another schema is a note written by a version that did not record the ruleset the way this one reads it.
	const Json *mods = j.Get("mods");
	if (static_cast<int>(j.GetNumber("schema", 1)) != kRulesSchema || !mods || mods->type != Json::Array) return false;
	for (const Json &e : mods->arr) {
		const std::string id = e.GetString("ruleset");
		if (id.empty() && !e.GetBool(kSaveRulesetPackageField, false)) continue;
		out.pack = e.GetString("folder");
		out.id = id;
		// The folder it is installed in now, if it was renamed.
		const std::string packId = e.GetString("id");
		for (const ModInfo &m : ModsList()) {
			if ((!packId.empty() && _stricmp(m.id.c_str(), packId.c_str()) == 0) || _stricmp(m.folder.c_str(), out.pack.c_str()) == 0) {
				out.pack = m.folder;
				break;
			}
		}
		break;
	}
	// shortcut: the note is trusted without comparing its gameplay hash (other packs enabled now than at the save are told by ModsCheckSaveOnLoad); a ruleset that is
	// not installed or not enabled is refused by ModsAutoRulesetStart and the game plays as today.
	return true;
}

bool ModsCanSwitchForNeeds(const ModNeeds &needs)
{
	if (needs.Satisfied() || needs.mods.empty()) return false;
	const ModProfile mounted = ModsMountedProfile();
	for (const ModNeed &n : needs.mods) {
		if (n.inProfile) continue;
		// Only the ruleset may differ: the package is installed and enabled.
		if (!n.installed || std::none_of(mounted.mods.begin(), mounted.mods.end(), [&](const std::string &f) { return _stricmp(f.c_str(), n.installedFolder.c_str()) == 0; })) {
			return false;
		}
	}
	return !ModsSameMount(needs.ruleset, mounted.ruleset) && ModsCanSwitchWithoutRestart(needs.ruleset);
}

bool ModsSwitchForNeeds(const ModNeeds &needs)
{
	return ModsCanSwitchForNeeds(needs) && ModsSwitchRulesetAndRemember(needs.ruleset);
}

std::string ModsActivateProfileFor(const ModNeeds &needs, const std::string &label)
{
	if (!needs.AllInstalled()) return "";
	auto covers = [&](const std::string &name) {
		const ModProfile p = ModsLoadProfile(name);
		for (const ModNeed &n : needs.mods) {
			bool found = false;
			for (const std::string &f : p.mods) {
				if (_stricmp(f.c_str(), n.installedFolder.c_str()) == 0) found = true;
			}
			if (!found) return false;
		}
		return ModsSameMount(p.ruleset, needs.ruleset);
	};
	const std::vector<std::string> names = ModsProfileNames();
	if (!needs.profile.empty() && std::find(names.begin(), names.end(), needs.profile) != names.end() && covers(needs.profile)) {
		ModsSetActiveProfileName(needs.profile);
		return needs.profile;
	}
	std::vector<std::string> folders;
	const std::vector<ModInfo> installed = ModsList();
	for (const std::string &f : needs.folders) {
		for (const ModInfo &m : installed) {
			if (_stricmp(m.folder.c_str(), f.c_str()) == 0) folders.push_back(m.folder);
		}
	}
	for (const ModNeed &n : needs.mods) {
		if (std::find(folders.begin(), folders.end(), n.installedFolder) == folders.end()) folders.push_back(n.installedFolder);
	}
	const ModProfile p = ModsLooseProfileWith(folders, needs.ruleset);
	if (!ModsSaveProfile(p)) return "";
	ModsSetActiveProfileName(p.name);
	LogI("content", "\"%s\" with %u mods to load \"%s\"", p.name.c_str(), static_cast<unsigned>(p.mods.size()), label.c_str());
	return p.name;
}

ModProfile ModsLooseProfileWith(const std::vector<std::string> &folders, const ModRuleset &ruleset)
{
	ModProfile p;
	p.name = kNoProfile;
	p.mods = folders;
	p.ruleset = ruleset;
	const std::vector<ModInfo> installed = ModsList();
	const ModProfile active = ModsLoadProfile(ModsActiveProfileName());
	p.choices = active.choices;
	p.files = active.files;
	for (const std::string &f : active.mods) {
		bool cosmetic = false;
		for (const ModInfo &m : installed) {
			if (_stricmp(m.folder.c_str(), f.c_str()) == 0) cosmetic = !ModsIsRulesPack(m) && m.forbidden.empty();
		}
		if (cosmetic && std::find(p.mods.begin(), p.mods.end(), f) == p.mods.end()) p.mods.push_back(f);
	}
	return p;
}

std::string ModsCheckCivIndices(const std::string &gamePath)
{
	const bool absolute = gamePath.size() > 1 && (gamePath[1] == ':' || gamePath[0] == '\\' || gamePath[0] == '/');
	const std::string file = absolute ? gamePath : GameDir() + "\\" + gamePath;
	Json side;
	ReadJsonFile(file + ".mods.json", side);
	const Json *table = side.Get("civIndices");
	switch (CivIndicesCheckSaved(table, side.GetString("civSaveHash"), table ? HashFile(file) : "")) {
	case CivIndicesStatus::Missing:
		return Tr("This saved game has no civilization index table. Activate its original content profile; automatic civilizations require the .mods.json file beside the save.");
	case CivIndicesStatus::Invalid:
		return Tr("This saved game has an invalid civilization index table. Restore its .mods.json file before loading it.");
	case CivIndicesStatus::Mismatch:
		return Tr("The enabled civilizations do not match this saved game's index table. Activate its original content profile before loading it.");
	case CivIndicesStatus::DifferentFile:
		return Tr("The civilization index table belongs to a different or incomplete save file. Restore its matching .mods.json file, or save again.");
	case CivIndicesStatus::Compatible:
		return "";
	}
	return "";
}

std::string ModsCheckSaveOnLoad(const std::string &gamePath)
{
	const std::string side = GameDir() + "\\" + gamePath + ".mods.json";
	const ModProfile p = ModsMountedProfile();
	Json j;
	if (!ReadJsonFile(side, j)) {
		return "";
	}
	const std::string savedName = LegacyProfileName(j.GetString("profile"));
	const std::string savedHash = j.GetString("gameplayFingerprint");
	if (static_cast<int>(j.GetNumber("schema", 1)) != kRulesSchema) {
		return "";
	}
	const std::string now = ModsProfileGameplayHash(p);
	if (savedHash.empty() || now.empty() || savedHash == now) {
		return "";
	}
	// The save was made under another ruleset of the packages that are enabled, and that alone is what differs: loading it switches the
	// ruleset in place (the Saves screen and the rooms do it before the game starts), so there is nothing to warn about. A real mismatch,
	// or a ruleset that would need the restart, keeps the warning. (The engine also opens saves to read their headers, so this runs for
	// every save of the list, not only for the one that is loaded.)
	if (const Json *mods = j.Get("mods"); mods && mods->type == Json::Array) {
		// The ruleset the save was made with: a layer, or the package itself, or (nothing recorded) the game's own rules.
		ModRuleset saved;
		for (const Json &e : mods->arr) {
			const std::string id = e.GetString("ruleset");
			if (id.empty() && !e.GetBool(kSaveRulesetPackageField, false)) continue;
			saved.pack = e.GetString("folder");
			saved.id = id;
			break;
		}
		ModProfile asSaved = p;
		asSaved.ruleset = saved;
		if (ModsProfileGameplayHash(asSaved) == savedHash && ModsCanSwitchWithoutRestart(saved)) return "";
	}
	if (savedName == p.name) {
		return Tr("This game was saved with different content than the one you have enabled. It may not load properly.");
	}
	return Tr("This game was saved with the profile \"") + savedName + Tr("\" and you are now using \"") + p.name +
		Tr("\". It may not load properly; switch profiles in Options > Content.");
}

std::vector<std::string> ModsMountedLocalDirs()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_mount.localDirs;
}

std::vector<std::string> ModsMountedDirs()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_mount.dirs;
}

std::string ModsPackFolder(const std::string &mountedDir)
{
	return PackFolderOfDir(ModsDir(), mountedDir);
}

std::string ModsDirVfsName(const std::string &mountedDir)
{
	return ModDirVfsName(ModsDir(), mountedDir);
}

std::string ModsLocalizedText(const Json &j, const char *key, const std::string &def)
{
	return LocalizedText(j, key, def);
}

const std::string &ModsLanguage()
{
	return LanguageRef();
}

void InstallModsHooks(bool knownExe)
{
	GameDir();
	if (!knownExe) {
		ModsScan();
		return;
	}
	void *target = reinterpret_cast<void *>(addr::kMountPakFilesInDir);
	if (HookCreate(target, reinterpret_cast<void *>(&HookMountPakFilesInDir),
			reinterpret_cast<void **>(&g_origMountPakFilesInDir)) == MH_OK &&
		HookEnable(target) == MH_OK) {
		LogI("content", "ready to mount profile \"%s\"", ModsActiveProfileName().c_str());
	}
	else {
		LogE("content", "could not hook MountPakFilesInDir; mods will not be loaded");
	}
	InstallRleHook();
}

bool ModsAllowedFile(const std::string &relPath)
{
	return pathsafe::SafeRelative(relPath) && AllowedExtension(NormPath(relPath));
}

std::string ModsFolderPath()
{
	return ModsDir();
}
