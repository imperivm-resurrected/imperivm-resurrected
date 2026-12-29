// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <windows.h>
#include <mutex>
#include <string>
#include <vector>
#include <map>
#include <atomic>
#include <cstdint>
#include "MinHook.h"
#include "core/sha256.h"
#include "core/versioncmp.h"
#include "mods/modclash.h"
#include "mods/modpaths.h"
#include "mods/modrules.h"
#include "mods/rulesets.h"
#include "mods/rootrules.h"
#include "mods/mods.h"
#include "mods/savelib.h"
#include "addr/state.h"

namespace mods_impl {

const char kOriginal[] = "Original";

const char kNoProfile[] = "No profile";

const uintptr_t kLanguageName = addr::kLanguageSettings + 0x20;

typedef void(__cdecl *MountPakFilesInDir_t)(const char *, void *, const char *);

typedef void *(__cdecl *OperatorNew_t)(size_t);

typedef void *(__fastcall *Ctor0_t)(void *self);

typedef void *(__fastcall *CTransFSCtor_t)(void *self, void *edx, const char *prefix, void *target);

extern MountPakFilesInDir_t g_origMountPakFilesInDir;
extern std::mutex g_lock;
extern std::vector<ModInfo> g_mods;
void ModsNoteScan(std::vector<ModInfo> &mods);
void ModsBumpSerial();
// The game's language in lower case, safe from any thread.
void SetLanguage(const std::string &lowered);
const std::string &LanguageRef();
// The file systems the engine made for the paks of a ruleset's folder (CPackFS objects), in the order they were mounted, and whether they are in its list now.
// They are never freed: the engine may still hold a file it opened from one, and the next time the ruleset is chosen the same objects are put back.
struct LayerPakMount {
	std::vector<void *> fileSystems;
	bool linked = false;
};

struct MountedState {
	ModProfile profile;
	ModRuleset choice;
	bool known = false;
	std::vector<std::string> localDirs;
	std::vector<std::string> dirs;
	std::map<std::string, std::string> chosen;
	std::map<std::string, std::string> signatures;
	void *layerList = nullptr;
	std::map<std::string, void *> looseLayers;
	std::map<std::string, LayerPakMount> layerPaks;
};
extern MountedState g_mount;
// The game files the packs of the profile hide, set in the VFS (the same as MountProfileLayers does at start-up).
void ApplyHiddenFiles(const ModProfile &p);
// Mount (or take out) the loose files of a folder of mods\, as the VFS name "mods/<pack>/rulesets/<id>/", in place. For an in-place switch.
// What the mounted profile gives to the lookups by volume name (ModsVolumeFile) and to the account of which layer files the engine opens
// (VfsLayerDiagReset): both follow the profile and its ruleset, so they are made again when either changes.
void PublishVolumeFiles(const ModProfile &p);
// The root files of the packs that replace the game's and are ignored under the profile's ruleset (mods/rootrules.h): the loose layers of those
// packs answer "not here" to them, and every other way the DLL serves a mod's file skips them.
void PublishRootRefusals(const ModProfile &p);
void PublishLayerDiag(const ModProfile &p);
void PublishFileSources(const ModProfile &p);
// The paks of a ruleset's folder (<folder>\<sub>Local, Patches, Packs): mounted in the engine's list of file systems for the ruleset in use, taken out of it
// and put back below the loose layers (above the paks of the game and of the packages: the ruleset wins) when the ruleset changes. sub is "rulesets/<id>/".
// MountLayerPaks returns false if the engine faulted while mounting them (what it had added is taken out again).
bool MountLayerPaks(const std::string &folder, const std::string &sub);
void UnmountLayerPaks(const std::string &folder, const std::string &sub);
bool MountLooseFolder(const std::string &vfsPrefix);
bool UnmountLooseFolder(const std::string &vfsPrefix);
// The root files of a package that are global (they replace the game's) and are not mounted under this profile's ruleset: all of them unless the
// ruleset is one of the package's own.
inline std::vector<std::string> RootIgnoredOf(const ModProfile &p, const ModInfo &m)
{
	return RootGlobalApplies(m.folder, p.ruleset.pack) ? std::vector<std::string>() : m.globalLoose;
}
inline std::string ModSignature(const ModInfo &m)
{
	return m.version + "|" + std::to_string(m.fileCount) + "|" + std::to_string(m.totalBytes);
}
extern std::atomic<bool> g_hashing;
using modpaths::GameDir;
std::string ModsDir();
std::string ProfilesDir();
std::string IniPath();
using modpaths::IsDir;
struct ScanFile {
	std::string rel;
	uint64_t size = 0;
	uint64_t mtime = 0;
	bool gameplay = false;
	bool content = false;
	std::string text;
	// The ruleset this file belongs to ("" for the package root) and how many characters of rel are the folder of that ruleset.
	std::string layer;
	size_t layerStrip = 0;
	// Inside themes/ of the package root: a file for the DLL's painters, not for the game (mods/themes.h).
	bool theme = false;
	// credits/<language>.txt of the package root: text for the Credits screen, not for the game (IsCreditsPath).
	bool credits = false;
};

extern std::map<std::string, std::vector<ScanFile>> g_scanFiles;
// linked (optional) is set when a folder link was skipped.
void Walk(const std::string &base, const std::string &rel, std::vector<ScanFile> &out, int depth = 0, bool *linked = nullptr);
// The files the last scan found in a package's folder under sub ("" or "rulesets/<id>/"), relative to it, appended to out. False if the folder was not scanned.
bool ModsFolderFiles(const std::string &folder, const std::string &sub, std::vector<std::string> &out);
// Index of the files of every loose layer that is mounted (mods/layerindex.h), made again from the last scan: what MountProfileLayers and the in-place switches
// publish after they change the layers.
void PublishLayerIndex(const ModProfile &p);
std::string LanguageLower();
std::string LocalizedText(const Json &j, const char *key, const std::string &def);
ModInfo ScanMod(const std::string &folder, std::vector<ScanFile> &files);
// Fills ModInfo::globalPatchFiles/Ops/Sample: which patches of the root of a rules package change what the game has (mods/rootrules.h).
void ScanRootPatches(ModInfo &m, const std::vector<ScanFile> &files);
bool PatchTextOf(const std::string &folder, const std::string &target, std::string &out, const std::string &layer = "");
void StartHashing();
ModProfile ReadProfileFile(const std::string &path);
ClashReport ClashesOf(const ModProfile &p, const std::vector<ModInfo> &all);
void PrepareRleMmp(const ModProfile &p, const std::vector<ModInfo> &all);
std::string RleProblemOf(const std::string &folder);
// A ruleset's rle.mmp.tail: the DLL maps the tail file and answers the game's sprite data for the offsets past the end of rle.mmp (a switch does not restart the game).
// False if the tail was not made for the game's rle.mmp, cannot be read, or a package's root tail is mounted (the file the game maps already has it: only one tail).
bool RleActivateTail(const std::string &folder, const std::string &tailPath, uint64_t baseSize, const std::string &baseSha256);
void RleDeactivateTail();
// Whether the file the game maps is the combined one of a package's root tail (mounted with the profile; it stays).
bool RleRootTailActive();
// Whether a ruleset's tail can be served in place (the hook of the sprite data is installed).
bool RleTailsInPlace();
uint64_t GameRleSize();
void InstallRleHook();
// [Mods] MultiTail=1 (docs/plans/multi-rle-tail.md): the tail of each package of the profile has a window of its own and several can be on at once. On only with the setting and
// the hook of the sprite data; then a ruleset's tail is not switched in place (a switch to or from one restarts), as with a tail in a package's root.
bool RleMultiTailOn();
// Whether the tail of this package folder has a window (it was mounted that way). The Content screen shows no "only one tail" problem between two that do.
bool RleMultiServes(const std::string &folder);
// Whether the Content screen should report "only one tail" between these two packs (with the layer of each that is in use, or null): not when MultiTail serves both.
bool RleTailsMayShare(const ModInfo &a, const ModLayer *la, const ModInfo &b, const ModLayer *lb);
std::string ClashProblemText(const std::string &other);
std::map<std::string, std::string> ChosenFolders(const ModProfile &p, const std::vector<ModInfo> &all);
const char kReadOnlyError[] = "MODREADONLY";

struct ReadOnlyLayerState {
	void *vtable[40];
	bool vtableReady = false;
	void *origTransOpen = nullptr;
};
extern ReadOnlyLayerState g_readOnly;
void __cdecl HookMountPakFilesInDir(const char *dir, void *list, const char *lang);

}
