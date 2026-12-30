// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <mutex>
#include <set>
#include <unordered_set>
#include <algorithm>
#include "MinHook.h"
#include "mods/mods_campaign.h"
#include "mods/downloads.h"
#include "mods/lang.h"
#include "i18n/tr.h"
#include "core/log.h"
#include "core/winpath.h"
#include "mods/features.h"
#include "mods/patch.h"
#include "addr/engine.h"
#include "hooks/media.h"
#include "mods/hidefiles.h"
#include "mods/menuart.h"
#include "mods/vfs.h"
#include "mods/volumes.h"
#include "mods/layerindex.h"
#include "mods/vfsstats.h"
#include "core/config.h"
#include <memory>

#include "mods/mods_internal.h"

using namespace mods_impl;

namespace mods_impl {
namespace {
// The root files that replace the game's and are ignored now, by the loose layer that would serve them and by the pack's folder. Made again (and
// the old one left, a few kilobytes) whenever the profile or its ruleset changes; read by the threads that open files.
struct RootRefusalMap {
	std::map<void *, std::unordered_set<std::string>> byLayer;
	std::map<std::string, std::unordered_set<std::string>> byFolder;
};
std::atomic<const RootRefusalMap *> g_refusals{nullptr};

// What each mounted loose layer has, by layer object (made again with the layers, see PublishLayerIndex). A layer without an entry goes to the disk for everything.
std::mutex g_indexLock;
std::map<void *, std::shared_ptr<const LayerFileIndex>> g_layerIndex;

// The index said "not here" and the disk had the file: the index is not used again until the next publish... which is made from the same scan, so not at all.
std::atomic<bool> g_indexDropped{false};

void DropLayerIndex(const char *path)
{
	if (g_indexDropped.exchange(true)) return;
	LogE("content", "loose layer index: it said a layer does not have %s but the disk does; the index is off for this session (set [Mods] LayerIndex=0 and tell us)", path);
	std::lock_guard<std::mutex> lock(g_indexLock);
	g_layerIndex.clear();
}

std::shared_ptr<const LayerFileIndex> IndexOfLayer(void *layer)
{
	if (g_indexDropped.load()) return nullptr;
	std::lock_guard<std::mutex> lock(g_indexLock);
	const auto it = g_layerIndex.find(layer);
	return it == g_layerIndex.end() ? nullptr : it->second;
}

void *__fastcall RoOpen(void *self, void *edx, const char *path, unsigned mode, void *err)
{
	if (mode & 2) {
		return nullptr;
	}
	// The main menu screen is always the game's: a pack's copy is passed over and the search goes on to the game's.
	if (path && IsMenuShellFile(path)) {
		static std::set<std::string> logged;
		static std::mutex lock;
		std::lock_guard<std::mutex> guard(lock);
		if (logged.insert(Lower(path)).second) LogI("content", "main menu: a content pack's %s is not used, the game's is", path);
		return nullptr;
	}
	typedef void *(__fastcall * Open_t)(void *, void *, const char *, unsigned, void *);
	// A global file of this layer's pack is not mounted under the ruleset in use: the layer does not have it, and the engine asks the next one. The
	// layer is asked for a name it never has, in its own folder, so it fails the way it does for any file it lacks.
	if (const RootRefusalMap *refusals = g_refusals.load(); refusals && path && !refusals->byLayer.empty()) {
		const auto layer = refusals->byLayer.find(self);
		if (layer != refusals->byLayer.end() && RootRefuses(layer->second, path)) {
			return reinterpret_cast<Open_t>(g_readOnly.origTransOpen)(self, edx, "refused.by.rootrules", mode, err);
		}
	}
	// The layer has no file of that name in the folder the scan listed: no need to ask the disk (with 13 packs, 13 failed opens per file the engine opens).
	// The first few answers, and one in 512 after them, are checked against the disk anyway: if the disk has the file, the index is wrong about this machine
	// (the layer reads names another way than the folder on disk), the file is served and the index is dropped for the session.
	bool checking = false;
	if (path) {
		const std::shared_ptr<const LayerFileIndex> index = IndexOfLayer(self);
		if (index && index->Has(path) == LayerHas::kNo) {
			static std::atomic<unsigned> answers{0};
			const unsigned n = answers++;
			checking = n < 32 || n % 512 == 0;
			if (!checking) {
				vfsstats::LayerIndexed();
				return nullptr;
			}
		}
	}
	const long long start = vfsstats::NowUs();
	void *file = reinterpret_cast<Open_t>(g_readOnly.origTransOpen)(self, edx, path, mode, err);
	vfsstats::LayerDisk(file != nullptr, vfsstats::NowUs() - start);
	if (checking && file) DropLayerIndex(path);
	return file;
}
const char *__fastcall RoFail1(void *, void *, const char *) { return kReadOnlyError; }
const char *__fastcall RoFail2(void *, void *, const char *, const void *) { return kReadOnlyError; }
const char *__fastcall RoFail3(void *, void *, const char *, const void *, const void *) { return kReadOnlyError; }

void *GameNew(size_t n) { return reinterpret_cast<OperatorNew_t>(addr::kOperatorNew)(n); }

void *CreateLooseLayer(const std::string &prefix)
{
	void *winfs = GameNew(4);
	void *trans = GameNew(0x108);
	if (!winfs || !trans || prefix.size() >= 0x100) {
		return nullptr;
	}
	reinterpret_cast<Ctor0_t>(addr::kCWinFileServiceCtor)(winfs);
	reinterpret_cast<CTransFSCtor_t>(addr::kCTransFSCtor)(trans, nullptr, prefix.c_str(), winfs);
	if (!g_readOnly.vtableReady) {
		memcpy(g_readOnly.vtable, *reinterpret_cast<void ***>(trans), sizeof(g_readOnly.vtable));
		g_readOnly.origTransOpen = g_readOnly.vtable[3];
		g_readOnly.vtable[3] = reinterpret_cast<void *>(&RoOpen);
		g_readOnly.vtable[5] = reinterpret_cast<void *>(&RoFail1);
		g_readOnly.vtable[6] = reinterpret_cast<void *>(&RoFail2);
		g_readOnly.vtable[7] = reinterpret_cast<void *>(&RoFail2);
		g_readOnly.vtable[8] = reinterpret_cast<void *>(&RoFail2);
		g_readOnly.vtable[13] = reinterpret_cast<void *>(&RoFail3);
		g_readOnly.vtableReady = true;
	}
	*reinterpret_cast<void ***>(trans) = g_readOnly.vtable;
	return trans;
}

void ListPushFront(void *list, void *value)
{
	auto node = static_cast<void **>(GameNew(8));
	if (!node) {
		return;
	}
	char *l = static_cast<char *>(list);
	node[0] = value;
	node[1] = *reinterpret_cast<void **>(l + 0x10);
	*reinterpret_cast<void **>(l + 0x10) = node;
	*reinterpret_cast<int *>(l + 0xc) += 1;
}

bool ListUnlink(void *list, void *value)
{
	char *l = static_cast<char *>(list);
	void **link = reinterpret_cast<void **>(l + 0x10);
	while (*link) {
		void **node = static_cast<void **>(*link);
		if (node[0] == value) {
			*link = node[1];
			*reinterpret_cast<int *>(l + 0xc) -= 1;
			return true;
		}
		link = &node[1];
	}
	return false;
}

bool ContainsFolder(const std::vector<std::string> &list, const std::string &folder)
{
	return std::find_if(list.begin(), list.end(), [&](const std::string &f) { return _stricmp(f.c_str(), folder.c_str()) == 0; }) != list.end();
}

std::string ReadGameLanguage()
{
	const char *base = reinterpret_cast<const char *>(kLanguageName);
	const unsigned cap = *reinterpret_cast<const unsigned *>(base + 0x18);
	const unsigned size = *reinterpret_cast<const unsigned *>(base + 0x14);
	const char *text = cap < 0x10 ? base + 4 : *reinterpret_cast<const char *const *>(base + 4);
	if (!text || size == 0 || size > 64) {
		return "";
	}
	return Lower(std::string(text, size));
}

namespace {
std::string LayerPakKey(const std::string &folder, const std::string &sub)
{
	std::string key = Lower(folder) + "/" + Lower(sub);
	while (!key.empty() && key.back() == '/') key.pop_back();
	return key;
}

// The values of the engine's list in order.
std::vector<void *> ListValues(void *list)
{
	std::vector<void *> values;
	void **node = *reinterpret_cast<void ***>(static_cast<char *>(list) + 0x10);
	for (unsigned guard = 0; node && guard < 100000; guard++) {
		values.push_back(node[0]);
		node = static_cast<void **>(node[1]);
	}
	return values;
}

// The engine's own mount of the *.pak of one folder; only plain data in here so the __try can protect it.
bool CallMountPaks(const char *dir, void *list, const char *lang)
{
	bool ok = true;
	__try {
		g_origMountPakFilesInDir(dir, list, lang);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	return ok;
}

// Puts the file systems in the list right below the loose layers (which are at its front), in order: they win over every pak mounted at start.
void ListInsertBelowLoose(void *list, const std::vector<void *> &values, const std::set<void *> &loose)
{
	char *l = static_cast<char *>(list);
	void **link = reinterpret_cast<void **>(l + 0x10);
	while (*link && loose.count(static_cast<void **>(*link)[0])) link = &static_cast<void **>(*link)[1];
	for (void *value : values) {
		auto node = static_cast<void **>(GameNew(8));
		if (!node) return;
		node[0] = value;
		node[1] = *link;
		*link = node;
		link = &node[1];
		*reinterpret_cast<int *>(l + 0xc) += 1;
	}
}
}

}

// Mounts the paks of the folders of a package's folder or ruleset the way the engine does at start. Returns the file systems it added to the list (it
// appends them) in `added`. language is the one the game runs in.
bool MountPaksOf(const std::string &vfsBase, const std::string &diskBase, void *list, const std::string &language, std::vector<void *> &added)
{
	const size_t before = ListValues(list).size();
	bool ok = true;
	if (IsDir(diskBase + "Local")) ok = CallMountPaks((vfsBase + "Local/").c_str(), list, language.c_str()) && ok;
	if (IsDir(diskBase + "Patches")) ok = CallMountPaks((vfsBase + "Patches/").c_str(), list, nullptr) && ok;
	if (IsDir(diskBase + "Packs")) ok = CallMountPaks((vfsBase + "Packs/").c_str(), list, nullptr) && ok;
	const std::vector<void *> all = ListValues(list);
	added.assign(all.begin() + (std::min)(before, all.size()), all.end());
	return ok;
}

bool MountLayerPaks(const std::string &folder, const std::string &sub)
{
	const std::string key = LayerPakKey(folder, sub);
	void *list = nullptr;
	std::set<void *> loose;
	LayerPakMount mount;
	bool known = false;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.known || !g_mount.layerList) return false;
		list = g_mount.layerList;
		for (const auto &kv : g_mount.looseLayers) loose.insert(kv.second);
		const auto it = g_mount.layerPaks.find(key);
		if (it != g_mount.layerPaks.end()) {
			if (it->second.linked) return true;
			mount = it->second;
			known = true;
		}
	}
	const DWORD start = GetTickCount();
	if (!known) {
		// The first time this session: the engine mounts them (it appends them to its list), and they are moved to where they belong.
		std::string diskSub = sub;
		std::replace(diskSub.begin(), diskSub.end(), '/', '\\');
		const std::string diskBase = ModsDir() + "\\" + folder + "\\" + diskSub;
		const bool ok = MountPaksOf("mods/" + folder + "/" + sub, diskBase, list, ReadGameLanguage(), mount.fileSystems);
		for (void *fs : mount.fileSystems) ListUnlink(list, fs);
		if (!ok) {
			LogE("content", "the engine faulted while mounting the paks of %s/%s; %u of them were taken out again", folder.c_str(), sub.c_str(),
				static_cast<unsigned>(mount.fileSystems.size()));
			return false;
		}
	}
	ListInsertBelowLoose(list, mount.fileSystems, loose);
	mount.linked = true;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_mount.layerPaks[key] = mount;
	}
	LogI("content", "ruleset %s/%s: %u pak file systems %s the engine's list, below the loose layers (%lu ms)", folder.c_str(), sub.c_str(),
		static_cast<unsigned>(mount.fileSystems.size()), known ? "put back in" : "mounted in", static_cast<unsigned long>(GetTickCount() - start));
	return true;
}

void UnmountLayerPaks(const std::string &folder, const std::string &sub)
{
	const std::string key = LayerPakKey(folder, sub);
	void *list = nullptr;
	LayerPakMount mount;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const auto it = g_mount.layerPaks.find(key);
		if (it == g_mount.layerPaks.end() || !it->second.linked || !g_mount.layerList) return;
		list = g_mount.layerList;
		mount = it->second;
		it->second.linked = false;
	}
	for (void *fs : mount.fileSystems) ListUnlink(list, fs);
	LogI("content", "ruleset %s/%s: %u pak file systems taken out of the engine's list", folder.c_str(), sub.c_str(), static_cast<unsigned>(mount.fileSystems.size()));
}

namespace {


std::string ShowStartupPicker(const std::string &current);

std::atomic<const std::map<std::string, std::string> *> g_chosenFiles{nullptr};

void PublishChosenFiles(const ModProfile &p)
{
	const std::map<std::string, std::string> chosen = ChosenFolders(p, ModsList());
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_mount.chosen = chosen;
	}
	if (chosen.empty()) return;
	auto *open = new std::map<std::string, std::string>();
	const std::string lang = LanguageLower();
	std::string layerFolder, layerPath;
	{
		ModInfo owner;
		if (!p.ruleset.Empty() && ModsFind(p.ruleset.pack, owner)) {
			if (const ModLayer *layer = ModsActiveLayer(p, owner)) {
				layerFolder = owner.folder;
				layerPath = layer->path;
			}
		}
	}
	for (const auto &c : chosen) {
		std::vector<std::string> tries;
		if (StartsWith(c.first, "currentlang/")) tries.push_back("mods/" + c.second + "/local/" + lang + "/" + c.first.substr(12));
		if (!layerPath.empty() && _stricmp(layerFolder.c_str(), c.second.c_str()) == 0) tries.push_back("mods/" + c.second + "/" + layerPath + "/" + c.first);
		tries.push_back("mods/" + c.second + "/" + c.first);
		for (const std::string &t : tries) {
			std::string disk = GameDir() + "\\" + t;
			std::replace(disk.begin(), disk.end(), '/', '\\');
			const DWORD a = GetFileAttributesA(disk.c_str());
			if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) continue;
			(*open)[Lower(c.first)] = t;
			LogD("content", "%s comes from %s (chosen by the player)", c.first.c_str(), c.second.c_str());
			break;
		}
	}
	LogI("content", "%u of %u shared files come from the pack the player chose", static_cast<unsigned>(open->size()), static_cast<unsigned>(chosen.size()));
	g_chosenFiles.store(open);
}

std::atomic<const std::map<std::string, std::string> *> g_volumeFiles{nullptr};
}

void PublishRootRefusals(const ModProfile &p)
{
	auto *map = new RootRefusalMap();
	for (const std::string &folder : p.mods) {
		ModInfo m;
		if (!ModsFind(folder, m) || !m.forbidden.empty()) continue;
		const std::vector<std::string> ignored = RootIgnoredOf(p, m);
		if (ignored.empty()) {
			if (!m.globalLoose.empty()) LogI("content", "%s: %u files of its root replace the game's and are mounted, because its own ruleset is in use", m.folder.c_str(), static_cast<unsigned>(m.globalLoose.size()));
			continue;
		}
		const std::unordered_set<std::string> refusals = RootRefusals(ignored);
		map->byFolder[Lower(m.folder)] = refusals;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			const auto layer = g_mount.looseLayers.find(Lower("mods/" + m.folder + "/"));
			if (layer != g_mount.looseLayers.end()) map->byLayer[layer->second] = refusals;
		}
		LogI("content", "%s: %u files of its root replace the game's and are ignored (the ruleset in use is %s): the game's own are used; they apply only under a ruleset of this package",
			m.folder.c_str(), static_cast<unsigned>(ignored.size()), p.ruleset.pack.empty() ? "the game's own" : (p.ruleset.pack + (p.ruleset.id.empty() ? "" : ":" + p.ruleset.id)).c_str());
		for (size_t i = 0; i < ignored.size() && i < 5; i++) LogD("content", "  ignored: %s", ignored[i].c_str());
	}
	g_refusals.store(map);
}

// shortcut: the index is the scan made when the layer was mounted; a file a modder adds to a mounted folder while the game runs is seen after the next
// switch or restart (or with [Mods] LayerIndex=0), upgrade by watching the folders if that is ever asked for.
void PublishLayerIndex(const ModProfile &p)
{
	std::map<void *, std::shared_ptr<const LayerFileIndex>> made;
	if (GetConfig().layerIndex && !g_indexDropped.load()) {
		auto add = [&](const std::string &folder, const std::string &sub) {
			void *layer = nullptr;
			{
				std::lock_guard<std::mutex> lock(g_lock);
				const auto it = g_mount.looseLayers.find(Lower("mods/" + folder + "/" + sub));
				if (it != g_mount.looseLayers.end()) layer = it->second;
			}
			std::vector<std::string> files;
			if (layer && ModsFolderFiles(folder, sub, files)) made[layer] = std::make_shared<const LayerFileIndex>(files);
		};
		for (const std::string &folder : p.mods) {
			ModInfo m;
			if (!ModsFind(folder, m) || !m.forbidden.empty() || m.linkedFolders) continue;
			if (const ModLayer *layer = ModsActiveLayer(p, m)) {
				if (layer->hasLoose) add(m.folder, layer->path + "/");
			}
			if (m.hasLoose) add(m.folder, "");
		}
	}
	size_t names = 0;
	const size_t layers = made.size();
	for (const auto &kv : made) names += kv.second->Size();
	{
		std::lock_guard<std::mutex> lock(g_indexLock);
		g_layerIndex.swap(made);
	}
	LogI("content", "loose layers indexed: %u layers, %u names (an open asks the index before the disk%s)", static_cast<unsigned>(layers),
		static_cast<unsigned>(names), GetConfig().layerIndex ? "" : "; switched off by [Mods] LayerIndex=0");
}

void PublishVolumeFiles(const ModProfile &p)
{
	auto *files = new std::map<std::string, std::string>();
	for (const std::string &folder : p.mods) {
		ModInfo m;
		if (!ModsFind(folder, m) || !m.forbidden.empty()) continue;
		const std::unordered_set<std::string> refused = RootRefusals(RootIgnoredOf(p, m));
		// The first pack of the profile wins, and a ruleset before its package, as the loose layers are put in front of the engine's list.
		auto add = [&](const std::vector<std::string> &loose, const std::string &sub, const std::unordered_set<std::string> &skip) {
			for (const std::string &path : loose) {
				if (RootRefuses(skip, path)) continue;
				// Keyed by the real path, so gameres/icons/x.bmp and ui/icons/x.bmp of two packs compete in the packs' order.
				if (IsServedByVolume(path)) files->emplace(VolumeRealPath(path), "mods/" + m.folder + "/" + sub + path);
				else if (VolumeCovers(path) && IsMenuShellFile(path)) LogI("content", "main menu: a content pack's mods/%s/%s%s is not used, the game's is", m.folder.c_str(), sub.c_str(), path.c_str());
			}
		};
		if (const ModLayer *layer = ModsActiveLayer(p, m)) add(layer->loosePaths, layer->path + "/", std::unordered_set<std::string>());
		add(m.loosePaths, "", refused);
	}
	LogI("content", "%u files of the packs answer to a name with a volume (gameres/, gameini/...)", static_cast<unsigned>(files->size()));
	g_volumeFiles.store(files);
}

void PublishFileSources(const ModProfile &p)
{
	std::vector<FileSource> sources;
	std::vector<std::vector<std::string>> files;
	for (const std::string &folder : p.mods) {
		ModInfo m;
		if (!ModsFind(folder, m) || !m.forbidden.empty()) continue;
		const std::vector<std::string> ignored = RootIgnoredOf(p, m);
		auto add = [&](const std::string &label, const std::string &sub, std::vector<std::string> loose) {
			// The root files that replace the game's and are ignored are not this pack's to serve: they are not shared with anyone.
			if (sub.empty() && !ignored.empty()) loose.erase(std::remove_if(loose.begin(), loose.end(), [&](const std::string &f) { return std::binary_search(ignored.begin(), ignored.end(), f); }), loose.end());
			if (loose.empty()) return;
			std::string dir = ModsDir() + "\\" + m.folder + (sub.empty() ? "" : "\\" + sub.substr(0, sub.size() - 1));
			std::replace(dir.begin(), dir.end(), '/', '\\');
			sources.push_back({label, "mods/" + m.folder + "/" + sub, dir});
			files.push_back(loose);
		};
		// Mounted in this order: a ruleset right above its package.
		if (const ModLayer *layer = ModsActiveLayer(p, m)) add(m.folder + "/" + layer->id, layer->path + "/", layer->loosePaths);
		add(m.folder, "", m.loosePaths);
	}
	VfsSharedFilesReset(sources, files);
}

void PublishLayerDiag(const ModProfile &p)
{
	ModInfo owner;
	const ModLayer *layer = !p.ruleset.Empty() && ModsFind(p.ruleset.pack, owner) ? ModsActiveLayer(p, owner) : nullptr;
	if (!layer) {
		VfsLayerDiagReset("", "", {});
		return;
	}
	std::string dir = ModsDir() + "\\" + owner.folder + "\\" + layer->path;
	std::replace(dir.begin(), dir.end(), '/', '\\');
	VfsLayerDiagReset(owner.folder + "/" + layer->id, dir, layer->loosePaths);
}

namespace {
void LogValueClashes(const ModProfile &p)
{
	for (const ValueClash &c : ClashesOf(p, ModsList()).values) {
		LogI("patch", "%s and %s set %u of the same values (such as %s in %s): the ones from %s are used", c.used.c_str(), c.lost.c_str(),
			static_cast<unsigned>(c.values.size()), c.values[0].label.c_str(), c.values[0].file.c_str(), c.used.c_str());
	}
}

// Shift kept down, not a capital letter being typed somewhere else while the game opens.
bool ShiftHeld()
{
	for (int i = 0; i < 12; i++) {
		if (!(GetAsyncKeyState(VK_SHIFT) & 0x8000)) return false;
		Sleep(50);
	}
	return true;
}

void MountProfileLayers(void *list)
{
	ModsApplyPendingSwaps();
	DlApplyPendingInstalls();
	DlCleanLeftovers();
	ModsApplyPendingUninstalls();
	ModsScan();
	CampaignDropReplaced();
	ModsPruneMissing();
	std::string name = ModsActiveProfileName();
	if (ShiftHeld()) {
		LogI("content", "Shift held at startup: asking for the content profile");
		name = ShowStartupPicker(name);
		ModsSetActiveProfileName(name);
	}
	ModProfile p = ModsLoadProfile(name), campaign;
	if (CampaignSessionProfile(p, campaign)) p = campaign;
	p.mods = ModsLoadOrder(p.mods);
	{
		const ModRuleset effective = ModsEffectiveRuleset(p);
		if (!p.ruleset.pack.empty() && effective.pack.empty()) {
			LogW("content", "the profile asks for ruleset \"%s\" of \"%s\" but it cannot be mounted (the pack is not enabled or installed, or it has no such ruleset)",
				p.ruleset.id.empty() ? "(none)" : p.ruleset.id.c_str(), p.ruleset.pack.c_str());
		}
		p.ruleset = effective;
	}
	std::map<std::string, std::string> signatures;
	for (const std::string &folder : p.mods) {
		ModInfo m;
		if (ModsFind(folder, m)) signatures[Lower(folder)] = ModSignature(m);
	}
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_mount.profile = p;
		g_mount.choice = p.ruleset;
		g_mount.known = true;
		g_mount.signatures = signatures;
		g_mount.layerList = list;
	}
	if (p.mods.empty()) {
		LogI("content", "profile \"%s\" (no mods)", p.name.c_str());
		PatchRebuild();
		ModsRebuildFeatures();
		return;
	}
	const std::string lang = LanguageLower();
	std::vector<std::string> looseLayers;
	// sub is "" for a package's root or "rulesets/<id>/" for one of its rulesets: both are mounted the same way.
	auto mountRoot = [&](const std::string &folder, const std::string &sub, bool hasLoose) {
		std::string diskSub = sub;
		std::replace(diskSub.begin(), diskSub.end(), '/', '\\');
		const std::string vfsBase = "mods/" + folder + "/" + sub;
		const std::string diskBase = ModsDir() + "\\" + folder + "\\" + diskSub;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			g_mount.dirs.push_back(diskSub.empty() ? ModsDir() + "\\" + folder : diskBase.substr(0, diskBase.size() - 1));
		}
		if (IsDir(diskBase + "Local")) {
			std::lock_guard<std::mutex> lock(g_lock);
			g_mount.localDirs.push_back(diskBase + "Local");
		}
		if (!sub.empty()) {
			// The paks of a ruleset are recorded as they are mounted, so a later switch can take them out of the list.
			LayerPakMount mount;
			MountPaksOf(vfsBase, diskBase, list, lang, mount.fileSystems);
			mount.linked = !mount.fileSystems.empty();
			if (mount.linked) {
				std::lock_guard<std::mutex> lock(g_lock);
				g_mount.layerPaks[LayerPakKey(folder, sub)] = mount;
			}
		}
		else {
			if (IsDir(diskBase + "Local")) g_origMountPakFilesInDir((vfsBase + "Local/").c_str(), list, lang.c_str());
			if (IsDir(diskBase + "Patches")) g_origMountPakFilesInDir((vfsBase + "Patches/").c_str(), list, nullptr);
			if (IsDir(diskBase + "Packs")) g_origMountPakFilesInDir((vfsBase + "Packs/").c_str(), list, nullptr);
		}
		if (hasLoose) {
			looseLayers.push_back(vfsBase);
		}
	};
	for (const std::string &folder : p.mods) {
		ModInfo m;
		if (!ModsFind(folder, m)) {
			LogW("content", "the profile uses \"%s\" but it is not in the mods folder", folder.c_str());
			continue;
		}
		if (!m.forbidden.empty()) {
			LogW("content", "%s is NOT loaded: it brings disallowed files (%s...)", folder.c_str(), m.forbidden[0].c_str());
			continue;
		}
		// The chosen ruleset goes right above its package: where both carry a file, the ruleset's is the one used.
		if (!p.ruleset.Empty() && _stricmp(folder.c_str(), p.ruleset.pack.c_str()) == 0) {
			if (const ModLayer *layer = ModsFindLayer(m, p.ruleset.id)) {
				mountRoot(folder, layer->path + "/", layer->hasLoose);
				LogI("content", "ruleset \"%s\" of %s mounted (%u files%s)", layer->id.c_str(), m.name.c_str(), layer->fileCount,
					layer->gameplay ? ", rules type" : "");
			}
		}
		mountRoot(folder, "", m.hasLoose);
		LogI("content", "loaded %s %s (%u files%s%s)", m.name.c_str(), m.version.c_str(), m.fileCount,
			m.hasLoose ? ", with loose files" : "", ModsIsRulesPack(m) ? ", rules type" : m.kind == kModContent ? ", content type" : ", cosmetic type");
	}
	for (auto it = looseLayers.rbegin(); it != looseLayers.rend(); ++it) {
		if (void *layer = CreateLooseLayer(*it)) {
			ListPushFront(list, layer);
			std::lock_guard<std::mutex> lock(g_lock);
			g_mount.looseLayers[Lower(*it)] = layer;
		}
	}
	LogI("content", "profile \"%s\" mounted (%u mods)", p.name.c_str(), static_cast<unsigned>(p.mods.size()));
	PrepareRleMmp(p, ModsList());
	ApplyHiddenFiles(p);
	{
		std::vector<std::string> dirs;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			dirs = g_mount.dirs;
		}
		MediaSetModDirs(dirs);
	}
	PublishRootRefusals(p);
	PublishChosenFiles(p);
	PublishVolumeFiles(p);
	PublishLayerDiag(p);
	PublishFileSources(p);
	PublishLayerIndex(p);
	PatchRebuild();
	LogValueClashes(p);
	ModsRebuildFeatures();
}
}
}

bool ModsRootFileIgnored(const std::string &folder, const std::string &rel)
{
	const RootRefusalMap *refusals = g_refusals.load();
	if (!refusals) return false;
	const auto it = refusals->byFolder.find(Lower(folder));
	return it != refusals->byFolder.end() && RootRefuses(it->second, rel);
}

bool ModsLayerLacks(const std::string &vfsPrefix, const std::string &rel)
{
	void *layer = nullptr;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const auto it = g_mount.looseLayers.find(Lower(vfsPrefix));
		if (it != g_mount.looseLayers.end()) layer = it->second;
	}
	const std::shared_ptr<const LayerFileIndex> index = layer ? IndexOfLayer(layer) : nullptr;
	return index && index->Has(rel) == LayerHas::kNo;
}

const std::string *ModsVolumeFile(const std::string &rel)
{
	const std::map<std::string, std::string> *files = g_volumeFiles.load();
	if (!files || files->empty() || !VolumeOf(rel)) return nullptr;
	const auto it = files->find(VolumeRealPath(rel));
	return it == files->end() ? nullptr : &it->second;
}

const std::string *ModsChosenFile(const std::string &rel)
{
	const std::map<std::string, std::string> *files = g_chosenFiles.load();
	if (!files) return nullptr;
	const auto it = files->find(rel);
	return it == files->end() ? nullptr : &it->second;
}

bool ModsApplyWithoutRestart()
{
	void *list = nullptr;
	ModProfile mounted;
	std::map<std::string, std::string> chosen;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.known || !g_mount.layerList) return false;
		list = g_mount.layerList;
		mounted = g_mount.profile;
		chosen = g_mount.chosen;
	}
	ModProfile active = ModsLoadProfile(ModsActiveProfileName());
	active.mods.erase(std::remove_if(active.mods.begin(), active.mods.end(), [](const std::string &f) {
		ModInfo m;
		return !ModsFind(f, m);
	}), active.mods.end());
	std::vector<std::string> added, removed;
	for (const std::string &f : active.mods) {
		if (!ContainsFolder(mounted.mods, f)) added.push_back(f);
	}
	for (const std::string &f : mounted.mods) {
		if (!ContainsFolder(active.mods, f)) removed.push_back(f);
	}
	if (added.empty() && removed.empty()) return false;
	if (!ModsSameMount(ModsEffectiveRuleset(active), mounted.ruleset)) return false;
	// Also when the new profile chooses nothing: the files chosen at start keep being served until a restart.
	if (ChosenFolders(active, ModsList()) != chosen) return false;
	std::vector<ModInfo> addedInfo;
	for (const std::string &f : added) {
		ModInfo m;
		if (!ModsLoadsWithoutRestart(f) || !ModsFind(f, m) || !m.hasLoose) return false;
		addedInfo.push_back(m);
	}
	for (const std::string &f : removed) {
		if (!ModsLoadsWithoutRestart(f)) return false;
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.looseLayers.count(Lower("mods/" + f + "/"))) return false;
	}
	for (const std::string &f : removed) {
		void *layer = nullptr;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			const auto it = g_mount.looseLayers.find(Lower("mods/" + f + "/"));
			layer = it->second;
			g_mount.looseLayers.erase(it);
			g_mount.signatures.erase(Lower(f));
			const std::string dir = ModsDir() + "\\" + f;
			auto &dirs = g_mount.dirs;
			dirs.erase(std::remove_if(dirs.begin(), dirs.end(), [&](const std::string &d) { return _stricmp(d.c_str(), dir.c_str()) == 0; }), dirs.end());
		}
		ListUnlink(list, layer);
		LogI("content", "%s unloaded without restarting", f.c_str());
	}
	std::vector<std::string> failed;
	for (const ModInfo &m : addedInfo) {
		void *layer = CreateLooseLayer("mods/" + m.folder + "/");
		if (!layer) {
			failed.push_back(m.folder);
			LogW("content", "%s could not be loaded without restarting", m.folder.c_str());
			continue;
		}
		ListPushFront(list, layer);
		{
			std::lock_guard<std::mutex> lock(g_lock);
			g_mount.looseLayers[Lower("mods/" + m.folder + "/")] = layer;
			g_mount.signatures[Lower(m.folder)] = ModSignature(m);
			// First, as its layer went to the front of the game's list: the media folders and the VFS rank the dirs in that order.
			g_mount.dirs.insert(g_mount.dirs.begin(), ModsDir() + "\\" + m.folder);
		}
		LogI("content", "loaded %s %s without restarting", m.name.c_str(), m.version.c_str());
	}
	for (const std::string &f : failed) active.mods.erase(std::remove(active.mods.begin(), active.mods.end(), f), active.mods.end());
	active.mods = ModsLoadOrder(active.mods);
	std::vector<std::string> dirs;
	active.ruleset = mounted.ruleset;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_mount.profile = active;
		dirs = g_mount.dirs;
	}
	MediaSetModDirs(dirs);
	PublishRootRefusals(active);
	PublishVolumeFiles(active);
	PublishFileSources(active);
	PublishLayerIndex(active);
	return failed.empty();
}

std::string ModsProfileWithGameplayKey(const std::string &key)
{
	if (key.empty()) return std::string();
	std::vector<std::string> names = ModsProfileNames();
	const std::string active = ModsActiveProfileName();
	names.insert(names.begin(), active.empty() ? std::string(kOriginal) : active);
	for (const std::string &name : names) {
		const ModProfile p = ModsLoadProfile(name);
		const std::string hash = ModsProfileGameplayHash(p);
		if (hash.size() >= key.size() && hash.compare(0, key.size(), key) == 0) return p.name;
	}
	return std::string();
}

bool ModsSwitchesWithoutRestart(const std::string &profile)
{
	ModProfile mounted;
	std::map<std::string, std::string> chosen;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.known || !g_mount.layerList) return false;
		mounted = g_mount.profile;
		chosen = g_mount.chosen;
	}
	ModProfile target = ModsLoadProfile(profile);
	target.mods.erase(std::remove_if(target.mods.begin(), target.mods.end(), [](const std::string &f) {
		ModInfo m;
		return !ModsFind(f, m);
	}), target.mods.end());
	if (ChosenFolders(target, ModsList()) != chosen) return false;
	for (const std::string &f : target.mods) {
		ModInfo m;
		if (!ContainsFolder(mounted.mods, f) && (!ModsLoadsWithoutRestart(f) || !ModsFind(f, m) || !m.hasLoose)) return false;
	}
	for (const std::string &f : mounted.mods) {
		if (ContainsFolder(target.mods, f)) continue;
		if (!ModsLoadsWithoutRestart(f)) return false;
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.looseLayers.count(Lower("mods/" + f + "/"))) return false;
	}
	return true;
}

namespace mods_impl {
void __cdecl HookMountPakFilesInDir(const char *dir, void *list, const char *lang)
{
	static bool done = false;
	if (!done && dir && _stricmp(dir, "Patches/") == 0 && list) {
		done = true;
		std::string gameLang = ReadGameLanguage();
		if (!gameLang.empty()) {
			SetLanguage(gameLang);
		}
		MountProfileLayers(list);
	}
	g_origMountPakFilesInDir(dir, list, lang);
	if (dir && list && lang && _stricmp(dir, "Local/") == 0) {
		const std::string base = LangFallbackFor(Lower(lang));
		if (!base.empty()) {
			g_origMountPakFilesInDir(dir, list, base.c_str());
			LogI("language", "%s does not come with the game; whatever it lacks is taken from %s", Lower(lang).c_str(), base.c_str());
		}
	}
}
}

namespace mods_impl {
namespace {
struct PickerState {
	HWND list = nullptr;
	bool done = false;
	int result = -1;
};
PickerState *g_picker = nullptr;

LRESULT CALLBACK PickerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
	case WM_COMMAND:
		if (LOWORD(wp) == 1 || (LOWORD(wp) == 10 && HIWORD(wp) == LBN_DBLCLK)) {
			g_picker->result = static_cast<int>(SendMessageA(g_picker->list, LB_GETCURSEL, 0, 0));
			g_picker->done = true;
		}
		else if (LOWORD(wp) == 2) {
			g_picker->done = true;
		}
		return 0;
	case WM_CLOSE:
		g_picker->done = true;
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

std::string ShowStartupPicker(const std::string &current)
{
	const std::vector<std::string> names = ModsProfileNames();
	const auto text = [](const char *key) { return winpath::WidenLenient(Tr(key), CP_UTF8); };
	WNDCLASSW wc = {};
	wc.lpfnWndProc = PickerProc;
	wc.hInstance = GetModuleHandleA(nullptr);
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
	wc.lpszClassName = L"ImperivmModPicker";
	RegisterClassW(&wc);
	const int w = 380, h = 330;
	HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, text("Imperivm - Content profile").c_str(),
		WS_CAPTION | WS_SYSMENU | WS_VISIBLE, (GetSystemMetrics(SM_CXSCREEN) - w) / 2,
		(GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h, nullptr, nullptr, wc.hInstance, nullptr);
	if (!hwnd) {
		return current;
	}
	NONCLIENTMETRICSW metrics = {sizeof(metrics)};
	SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
	HFONT font = CreateFontIndirectW(&metrics.lfMessageFont);
	PickerState st;
	g_picker = &st;
	HWND label = CreateWindowW(L"STATIC", text("Choose which content profile to start with:").c_str(), WS_CHILD | WS_VISIBLE, 12, 10, 340,
		20, hwnd, nullptr, nullptr, nullptr);
	st.list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY, 12, 34,
		340, 210, hwnd, reinterpret_cast<HMENU>(10), nullptr, nullptr);
	HWND ok = CreateWindowW(L"BUTTON", text("Play").c_str(), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 152, 252, 96, 28, hwnd,
		reinterpret_cast<HMENU>(1), nullptr, nullptr);
	HWND cancel = CreateWindowW(L"BUTTON", text("No changes").c_str(), WS_CHILD | WS_VISIBLE, 256, 252, 96, 28, hwnd,
		reinterpret_cast<HMENU>(2), nullptr, nullptr);
	for (HWND c : {label, st.list, ok, cancel}) {
		SendMessageA(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
	}
	int sel = 0;
	for (size_t i = 0; i < names.size(); i++) {
		const std::wstring name = winpath::WidenLenient(ModsProfileLabel(names[i]), CP_UTF8);
		SendMessageW(st.list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
		if (names[i] == current) {
			sel = static_cast<int>(i);
		}
	}
	SendMessageA(st.list, LB_SETCURSEL, sel, 0);
	SetForegroundWindow(hwnd);
	SetFocus(st.list);
	MSG m;
	while (!st.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
		if (!IsDialogMessageW(hwnd, &m)) {
			TranslateMessage(&m);
			DispatchMessageW(&m);
		}
	}
	DestroyWindow(hwnd);
	DeleteObject(font);
	g_picker = nullptr;
	if (st.result >= 0 && st.result < static_cast<int>(names.size())) {
		LogD("content", "profile chosen at startup: %s", names[st.result].c_str());
		return names[st.result];
	}
	return current;
}
}
}

namespace mods_impl {
bool MountLooseFolder(const std::string &vfsPrefix)
{
	void *list = nullptr;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.known || !g_mount.layerList || g_mount.looseLayers.count(Lower(vfsPrefix))) return false;
		list = g_mount.layerList;
	}
	void *layer = CreateLooseLayer(vfsPrefix);
	if (!layer) return false;
	ListPushFront(list, layer);
	std::lock_guard<std::mutex> lock(g_lock);
	g_mount.looseLayers[Lower(vfsPrefix)] = layer;
	return true;
}

// The layer object is left allocated (the game has no call to free it, and the engine may still hold a name it resolved with it).
bool UnmountLooseFolder(const std::string &vfsPrefix)
{
	void *list = nullptr, *layer = nullptr;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const auto it = g_mount.looseLayers.find(Lower(vfsPrefix));
		if (it == g_mount.looseLayers.end() || !g_mount.layerList) return false;
		list = g_mount.layerList;
		layer = it->second;
		g_mount.looseLayers.erase(it);
	}
	return ListUnlink(list, layer);
}
}

namespace mods_impl {
// The game files the packs of the profile hide (their hidden.txt, the ruleset's too), except the ones a pack provides itself.
void ApplyHiddenFiles(const ModProfile &p)
{
	std::vector<std::vector<std::string>> hides;
	std::set<std::string> provided;
	for (const std::string &folder : p.mods) {
		ModInfo m;
		if (!ModsFind(folder, m) || !m.forbidden.empty()) continue;
		if (const ModLayer *layer = ModsActiveLayer(p, m)) {
			if (!layer->hidden.empty()) hides.push_back(layer->hidden);
			provided.insert(layer->paths.begin(), layer->paths.end());
		}
		if (!m.hidden.empty()) hides.push_back(m.hidden);
		provided.insert(m.paths.begin(), m.paths.end());
	}
	const std::set<std::string> hidden = HiddenEffective(hides, provided);
	VfsSetHidden(hidden);
	if (!hidden.empty()) LogI("content", "%u game files hidden by the active content packs", static_cast<unsigned>(hidden.size()));
}
}
