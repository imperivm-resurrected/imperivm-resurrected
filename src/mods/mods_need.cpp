// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <algorithm>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "core/json.h"
#include "mods/gamefiles.h"
#include "mods/mods.h"
#include "mods/mods_internal.h"
#include "mods/needload.h"
#include "mods/needplan.h"
#include "mods/vfs.h"

using namespace mods_impl;

namespace {
std::string Lowered(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return s;
}

// The classes a pack gives, by the name of their files (needplan.h): data/classes/**/*.sc.xml that the game does not have, with the paths of the files of each name.
std::map<std::string, std::vector<std::string>> ClassesOf(const std::vector<std::string> &paths, const mods_impl::GameFileSet &game)
{
	static const char kFolder[] = "data/classes/", kSuffix[] = ".sc.xml";
	std::map<std::string, std::vector<std::string>> out;
	for (const std::string &p : paths) {
		if (p.size() <= sizeof(kFolder) - 1 + sizeof(kSuffix) - 1 || p.compare(0, sizeof(kFolder) - 1, kFolder) != 0) continue;
		if (p.compare(p.size() - (sizeof(kSuffix) - 1), sizeof(kSuffix) - 1, kSuffix) != 0 || game.count(p)) continue;
		const size_t slash = p.rfind('/');
		out[p.substr(slash + 1, p.size() - slash - 1 - (sizeof(kSuffix) - 1))].push_back(p);
	}
	return out;
}

// The id inside the class file at `path`, lowercase; empty when it cannot be read.
std::string IdOfClassFile(const std::string &path)
{
	std::string head(2048, '\0');
	FILE *f = nullptr;
	if (fopen_s(&f, path.c_str(), "rb") != 0 || !f) return "";
	head.resize(fread(&head[0], 1, head.size(), f));
	fclose(f);
	return NeedClassId(head);
}

std::mutex g_heldLock;
bool g_heldKnown = false;
std::vector<std::string> g_heldLeft;
}

std::set<std::string> ModsNeedPlan(const std::map<std::string, std::vector<int>> &civsOfPack, const std::vector<int> &played, const NeedAbout &about,
	NeedReport &out)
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
	std::vector<std::map<std::string, std::vector<std::string>>> classFiles;
	const mods_impl::GameFileSet &game = mods_impl::GameFiles();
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
		else if (!about.mapPack.empty() && _stricmp(about.mapPack.c_str(), m.folder.c_str()) == 0) p.keepWhy = "it has the map";
		files.push_back(m.paths);
		if (const ModLayer *layer = ModsActiveLayer(profile, m)) files.back().insert(files.back().end(), layer->paths.begin(), layer->paths.end());
		classFiles.emplace_back();
		if (about.map) classFiles.back() = ClassesOf(files.back(), game);
		for (const auto &c : classFiles.back()) p.classes.insert(c.first);
		packs.push_back(std::move(p));
	}
	const auto fileIds = [&](size_t pack, const std::string &name) {
		std::vector<std::string> ids;
		for (const std::string &rel : classFiles[pack][name]) ids.push_back(IdOfClassFile(ModsDir() + "\\" + infos[pack].folder + "\\" + rel));
		return ids;
	};
	const std::vector<NeedVerdict> verdicts = about.savedLeft ? NeedPlanSaved(packs, *about.savedLeft)
		: about.map ? NeedPlanChecked(packs, played, *about.map, fileIds) : NeedPlan(packs, played);
	std::vector<const std::vector<std::string> *> left, kept;
	for (size_t i = 0; i < packs.size(); i++) {
		const std::string name = infos[i].name.empty() ? infos[i].folder : infos[i].name;
		(verdicts[i].load ? kept : left).push_back(&files[i]);
		(verdicts[i].load ? out.loaded : out.left).push_back(name + " (" + (verdicts[i].load || about.savedLeft ? verdicts[i].why : "nothing the match plays or names needs it") + ")");
		if (!verdicts[i].load) out.leftFolders.push_back(infos[i].folder);
	}
	if (left.empty()) return {};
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

bool ModsNeedMapFile(const std::string &name, std::string &path, std::string &packFolder)
{
	path.clear();
	packFolder.clear();
	std::string rel = Lowered(name);
	std::replace(rel.begin(), rel.end(), '\\', '/');
	if (rel.size() < 5 || rel.compare(rel.size() - 5, 5, ".bfhp") != 0) rel += ".bfhp";
	if (rel.find('/') == std::string::npos) rel = "scenarios/" + rel;
	const MapOrigin origin = ModsMapOrigin(name);
	std::string root = GameDir();
	if (origin.kind == kMapMod) {
		packFolder = origin.modFolder;
		ModInfo m;
		// In a .pak the map is not a file of its own: the game's file system serves it.
		if (!ModsFind(origin.modFolder, m) || !std::binary_search(m.loosePaths.begin(), m.loosePaths.end(), rel)) return false;
		root = ModsDir() + "\\" + origin.modFolder;
	}
	path = root + "\\" + rel;
	std::replace(path.begin(), path.end(), '/', '\\');
	return modpaths::IsFile(path);
}

void ModsNeedSetHeld(bool known, const std::vector<std::string> &leftFolders)
{
	std::lock_guard<std::mutex> lock(g_heldLock);
	g_heldKnown = known;
	g_heldLeft = known ? leftFolders : std::vector<std::string>();
}

bool ModsNeedHeld(std::vector<std::string> &leftFolders)
{
	std::lock_guard<std::mutex> lock(g_heldLock);
	leftFolders = g_heldLeft;
	return g_heldKnown;
}

bool ModsNeedSavedLeft(const std::string &gamePath, std::vector<std::string> &leftFolders)
{
	leftFolders.clear();
	Json j;
	const bool absolute = gamePath.size() > 1 && (gamePath[1] == ':' || gamePath[0] == '\\' || gamePath[0] == '/');
	if (!ReadJsonFile((absolute ? gamePath : GameDir() + "\\" + gamePath) + ".mods.json", j)) return false;
	const Json *list = j.Get("needLeft");
	if (!list || list->type != Json::Array) return false;
	for (const Json &f : list->arr) {
		if (f.type == Json::String) leftFolders.push_back(f.str);
	}
	return true;
}
