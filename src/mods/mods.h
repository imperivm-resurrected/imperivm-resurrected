// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "mods/patchxml.h"
#include "mods/rootrules.h"

inline constexpr int kScriptApiVersion = 7;

struct ModDependency {
	std::string id;
	std::string version;
};

struct ModLanguage {
	std::string code;
	std::string name;
	std::string base;
};

struct ModOrderLabel {
	std::string file;
	std::vector<std::pair<std::string, std::string>> names;
};

enum ModKind { kModCosmetic = 0, kModContent = 1, kModRules = 2 };
const char *ModsKindId(int kind);
int ModsKindFromId(const std::string &id);
int ModsRulesSchema();

// A ruleset: a folder of the package (rulesets/<id>) shaped like a package root, mounted only when the profile chooses it.
// It is scanned as a root of its own, so its paths have the folder's prefix cut off.
// A .pak of a ruleset's folder (packs\*.pak, or local\<the game's language>*.pak) and the names of its members (lowercase, "/"), read when the package is
// scanned: what the ruleset brings when its paks are mounted (see ModsSwapMountedRuleset). unreadable: the index could not be read.
struct LayerPak {
	std::string rel;
	bool language = false;
	bool unreadable = false;
	std::vector<std::string> members;
};

struct ModLayer {
	std::string id;
	std::string name;
	std::string description;
	std::string path;
	std::vector<std::string> paths;
	std::vector<std::string> loosePaths;
	// Every file of the folder (patches, hidden.txt, rle.mmp.tail... included, documents not), relative to it.
	std::vector<std::string> files;
	std::vector<LayerPak> paks;
	std::vector<PatchedValue> patchValues;
	std::vector<std::string> hidden;
	bool rleTail = false;
	uint64_t rleBaseSize = 0;
	std::string rleBaseSha256;
	std::string rleTailError;
	bool hasLoose = false;
	bool gameplay = false;
	bool content = false;
	bool folderMissing = false;
	unsigned fileCount = 0;
	uint64_t totalBytes = 0;
	std::string gameplayHash;
	// The content hash of each loose file (ClashHashOf of its SHA-256), by the path the clash uses (the keys of loosePaths). Filled when the files are hashed, a
	// moment after the scan; a file with no entry is unknown to the clash.
	std::unordered_map<std::string, uint64_t> fileHash;
};

// A theme the package declares in mod.json "themes" (mods/themes.h): a folder with colours, typefaces and pictures for the DLL's own screens. The
// player picks one in Options (ui/theme.h); it never reaches the game's files, the lobby or the gameplay hash.
struct ModTheme {
	std::string id;
	std::string name;
	std::string description;
	// Inside the package, with '/', no trailing one: themes/<id> unless mod.json says another folder under themes/.
	std::string path;
};

struct ModInfo {
	std::string folder;
	std::string id;
	std::string name;
	std::string version;
	std::string description;
	std::string license;
	std::vector<std::string> authors;
	bool redistributable = false;
	bool hasManifest = false;
	std::string manifestError;
	std::vector<ModDependency> requires;
	std::vector<std::string> incompatible;
	std::string sourceUrl;
	uint64_t gbId = 0;
	uint64_t gbFile = 0;
	std::vector<std::string> loadAfter;
	std::vector<std::string> loadBefore;
	std::vector<std::string> tags;
	std::string category;
	std::vector<ModLanguage> languages;
	std::vector<ModOrderLabel> orderLabels;

	std::vector<std::string> paths;
	std::vector<std::string> loosePaths;
	// The scan skipped a folder link in the package: its files are on disk but not in the lists above.
	bool linkedFolders = false;
	std::unordered_map<std::string, uint64_t> fileHash;
	// The loose files of the root that replace a file of the game, in a package with civilizations (see mods/rootrules.h). They apply only
	// under a ruleset of this package; anywhere else they are ignored. Lowercase, "/", sorted.
	std::vector<std::string> globalLoose;
	// The same for every language the package has files for, not only the game's current one (globalLoose has just that one's), so what the card says does not
	// move with the language. globalSame: the rel of those that are byte for byte the game's own (compared once, in the background, after the scan): they change
	// nothing. globalChecked says the comparison was made.
	std::vector<mods_impl::RootGlobalFile> globalAll;
	std::vector<std::string> globalSame;
	bool globalChecked = false;
	// The patches of the root that change what the game has (mods/rootrules.h, PatchPolicy): the files ("patches/<target>", lowercase) with at least one
	// operation that would be skipped, how many operations that is, and the first few as "<target>: <operation>". Same rule as globalLoose.
	std::vector<std::string> globalPatchFiles;
	std::vector<std::string> globalPatchSample;
	unsigned globalPatchOps = 0;
	std::vector<PatchedValue> patchValues;
	std::vector<std::string> forbidden;
	bool rleTail = false;
	uint64_t rleBaseSize = 0;
	std::string rleBaseSha256;
	std::string rleTailError;
	std::vector<std::string> hidden;
	bool hasLoose = false;
	bool gameplay = false;
	bool content = false;
	int kind = kModCosmetic;
	int declaredKind = -1;
	uint64_t totalBytes = 0;
	uint64_t installedTime = 0;
	bool newSinceStart = false;
	unsigned fileCount = 0;
	bool noGameFiles = false;
	// The campaign (Imperivm 1 or 2) it is the content of: it is in no profile (mods/mods_campaign.h).
	int campaign = 0;
	bool hasAdventure = false;
	std::string hash;
	// Of the package root only; each ruleset has its own in layers.
	std::string gameplayHash;
	std::vector<ModLayer> layers;
	std::vector<std::string> rulesetProblems;
	std::vector<ModTheme> themes;
	std::vector<std::string> themeProblems;
};

// Whether the root of the package has something that is mounted only under the package's own ruleset: files that replace the game's, or patches that change
// what the game has (see mods/rootrules.h).
inline bool ModsHasGlobalRoot(const ModInfo &m)
{
	return !m.globalLoose.empty() || m.globalPatchOps != 0;
}

inline const ModLayer *ModsFindLayer(const ModInfo &m, const std::string &id)
{
	for (const ModLayer &l : m.layers) {
		if (!id.empty() && _stricmp(l.id.c_str(), id.c_str()) == 0) return &l;
	}
	return nullptr;
}

// Whether the package changes the rules: its root has gameplay files, or it is of the rules kind (rules only in its rulesets).
inline bool ModsIsRulesPack(const ModInfo &m)
{
	return m.gameplay || m.kind == kModRules;
}

inline bool ModsIsMod(const ModInfo &m, const std::string &id, uint64_t gbId)
{
	if (m.gbId && gbId) return m.gbId == gbId;
	return !id.empty() && _stricmp(m.id.c_str(), id.c_str()) == 0;
}

inline bool ModsSameMod(const ModInfo &a, const ModInfo &b)
{
	return ModsIsMod(a, b.id, b.gbId);
}

// A room gives the start of each gameplay mod's fingerprint: two copies with the same version can still have other files.
inline std::string ModsRoomCopyKey(const std::string &gameplayHash)
{
	return gameplayHash.substr(0, 16);
}

enum class RoomCopy { kSame, kOther, kNotHashed };

inline RoomCopy ModsCompareRoomCopy(const ModInfo &have, const std::string &roomKey)
{
	if (roomKey.empty()) return RoomCopy::kSame;
	if (have.gameplay && have.gameplayHash.empty()) return RoomCopy::kNotHashed;
	return have.gameplayHash.size() >= roomKey.size() && have.gameplayHash.compare(0, roomKey.size(), roomKey) == 0 ? RoomCopy::kSame : RoomCopy::kOther;
}

// How a room checks a ruleset: the layer id from the room, and the start of its gameplay hash.
inline RoomCopy ModsCompareRoomLayer(const ModInfo &have, const std::string &layerId, const std::string &layerKey)
{
	if (layerId.empty()) return RoomCopy::kSame;
	const ModLayer *l = ModsFindLayer(have, layerId);
	if (!l) return RoomCopy::kOther;
	if (layerKey.empty()) return RoomCopy::kSame;
	if (l->gameplay && l->gameplayHash.empty()) return RoomCopy::kNotHashed;
	return l->gameplayHash.size() >= layerKey.size() && l->gameplayHash.compare(0, layerKey.size(), layerKey) == 0 ? RoomCopy::kSame : RoomCopy::kOther;
}

struct ModChoice {
	std::string use;
	std::string over;
};

struct ModFileChoice {
	std::string path;
	std::string use;
};

// The Rules entry a profile keeps: layer `id` of the package in folder `pack`, or, with an empty `id`, that package without a layer
// (its civilizations are the default ones of a room). Empty() says that no layer is mounted, so {pack, ""} mounts the same files as
// the game's own rules: use ModsSameRuleset for "same files" and ModsSameChoice for "same entry".
struct ModRuleset {
	std::string pack;
	std::string id;
	bool Empty() const { return pack.empty() || id.empty(); }
};

inline bool ModsSameRuleset(const ModRuleset &a, const ModRuleset &b)
{
	if (a.Empty() || b.Empty()) return a.Empty() && b.Empty();
	return _stricmp(a.pack.c_str(), b.pack.c_str()) == 0 && _stricmp(a.id.c_str(), b.id.c_str()) == 0;
}

inline bool ModsSameChoice(const ModRuleset &a, const ModRuleset &b)
{
	if (a.pack.empty() || b.pack.empty()) return a.pack.empty() && b.pack.empty();
	return _stricmp(a.pack.c_str(), b.pack.c_str()) == 0 && _stricmp(a.id.c_str(), b.id.c_str()) == 0;
}

// The id of the set of civilizations a package makes in a room: its id, or its folder when it has none.
// Whether two entries mount the same files: no ruleset folder differs (ModsSameRuleset) and neither pack has root files that replace the game's
// and that the other entry would leave out (those are mounted only under a ruleset of their own package, see mods/rootrules.h).
bool ModsSameMount(const ModRuleset &a, const ModRuleset &b);

inline std::string ModsCivSetId(const ModInfo &m)
{
	return m.id.empty() ? m.folder : m.id;
}

struct ModProfile {
	std::string name;
	std::vector<std::string> mods;
	std::vector<ModChoice> choices;
	std::vector<ModFileChoice> files;
	ModRuleset ruleset;
};

struct ModsSharedMod {
	std::string id, name, version;
	uint64_t gbId = 0;
	std::string folder;
	bool installed = false;
};

struct ModsSharedProfile {
	std::string name;
	std::vector<ModsSharedMod> mods;
	std::vector<ModChoice> choices;
	std::vector<ModFileChoice> files;
};

// The id of the ruleset a profile mounts from a package; empty when it mounts none of its rulesets (the package's root alone).
inline std::string ModsRulesetOf(const ModRuleset &r, const std::string &packFolder)
{
	return !r.Empty() && _stricmp(r.pack.c_str(), packFolder.c_str()) == 0 ? r.id : std::string();
}

// The ruleset of profile p that belongs to package m, if the profile mounts one of it.
inline const ModLayer *ModsActiveLayer(const ModProfile &p, const ModInfo &m)
{
	return !p.ruleset.Empty() && _stricmp(p.ruleset.pack.c_str(), m.folder.c_str()) == 0 ? ModsFindLayer(m, p.ruleset.id) : nullptr;
}

enum MapOriginKind { kMapBase, kMapLoose, kMapReceived, kMapMod };
struct MapOrigin {
	int kind = kMapBase;
	std::string modName;
	std::string modFolder;
};
MapOrigin ModsMapOrigin(const std::string &scenarioPath);
bool ModsDeleteMap(const std::string &scenarioPath, std::string &message);
void ModsScan();
uint64_t ModsListSerial();
void ModsWatchStart();
void ModsWatchStop();
bool ModsHashProgress(uint64_t &done, uint64_t &total);
std::vector<ModInfo> ModsList();
std::vector<ModInfo> ModsSummaries();
bool ModsFind(const std::string &folder, ModInfo &out);

// The themes of the packages the mounted profile loads (ModTheme), in the profile's order. `dir` is the theme's folder, absolute; `key` is what the player's
// choice stores (mods/themes.h ThemeKey). A package that is installed but not in the mounted profile offers none.
struct ModsThemeEntry {
	std::string key, modId, modName, folder, dir;
	ModTheme theme;
};
std::vector<ModsThemeEntry> ModsThemes();

std::vector<std::string> ModsProfileNames();
ModProfile ModsLoadProfile(const std::string &name);
bool ModsSaveProfile(const ModProfile &p);
bool ModsDeleteProfile(const std::string &name);
std::string ModsActiveProfileName();
void ModsSetActiveProfileName(const std::string &name);
ModProfile ModsMountedProfile();
bool ModsScenarioProvider(const std::string &scenarioPath, std::string &id, std::string &version, std::string &name);

struct ModsMapPack {
	std::string id, version, name, file;
	uint64_t gbId = 0;
	bool simple = false;
	bool shareable = false;
};
bool ModsScenarioPack(const std::string &scenarioPath, ModsMapPack &out);
std::string ModsInstalledPackMap(const std::string &id, const std::string &version, const std::string &scenarioPath);
bool ModsMountedHasExact(const std::string &id, const std::string &version);
bool ModsRestartNeeded();
bool ModsLoadsWithoutRestart(const std::string &folder);
bool ModsApplyWithoutRestart();
// The content profile whose gameplay content has this key (the start of its gameplay hash, as rooms and the league compare it): the
// active one first, then the Original, My content and the rest by name. Empty when none has it.
std::string ModsProfileWithGameplayKey(const std::string &key);
// Whether making that profile the active one is applied at once by ModsApplyWithoutRestart, without restarting the game.
bool ModsSwitchesWithoutRestart(const std::string &profile);
bool ModsRenameProfile(const std::string &from, const std::string &to);
std::string ModsProfileLabel(const std::string &name);
bool ModsIsReservedProfileName(const std::string &name);
std::vector<std::string> ModsProfilesUsing(const std::string &folder);
std::string ModsProfileCode(const ModProfile &p);
bool ModsParseProfileCode(const std::string &code, ModsSharedProfile &out, std::string &error);
std::string ModsImportProfile(const ModsSharedProfile &sp);
bool ModsAddToProfile(const std::string &profile, const std::string &folder);
std::string ModsUninstall(const std::string &folder);
void ModsNoteReceivedMap(const std::string &fullPath);
bool ModsUninstallPending(const std::string &folder);
void ModsCancelUninstall(const std::string &folder);
void ModsApplyPendingUninstalls();
void ModsPruneMissing();
std::vector<std::string> ModsTakePruned();
int ModsCompareVersions(const std::string &a, const std::string &b);
void ModsQueueSwap(const std::string &newFolder, const std::string &oldFolder);
void ModsApplyPendingSwaps();

std::string ModsProfileGameplayHash(const ModProfile &p);
std::string ModsRulesLevel();

void ModsRestartGame(int largeAddress = -1, const std::string &args = "");
void ModsPatchExeAtExit(int largeAddress);
bool ModsExeIsLargeAddressAware();
void ModsOpenFolder(const std::string &folder);

bool ModsOnSaveWritten(const std::string &gamePath, bool online = false);
std::string ModsCheckSaveOnLoad(const std::string &gamePath);
std::string ModsCheckCivIndices(const std::string &gamePath);

struct ModNeed {
	std::string folder, id, name, version;
	// The id of the ruleset the game was saved with from this package; empty if it used the package's root alone.
	std::string ruleset;
	// The game was saved with the package itself as the ruleset (its root files that replace the game's mounted): no layer id, but not the game's own rules.
	bool packageEntry = false;
	bool installed = false;
	std::string installedFolder;
	bool inProfile = false;
};
struct ModNeeds {
	std::vector<ModNeed> mods;
	std::string profile;
	std::vector<std::string> folders;
	ModRuleset ruleset;
	bool Satisfied() const;
	bool AllInstalled() const;
	std::vector<std::string> Names(bool onlyMissing) const;
};
// The packages a saved game needs are all installed and enabled and only the ruleset differs from the mounted one, and that switch can be
// made without a restart: nothing is changed. ModsSwitchForNeeds makes it (and remembers it in the profile).
bool ModsCanSwitchForNeeds(const ModNeeds &needs);
bool ModsSwitchForNeeds(const ModNeeds &needs);
ModNeeds ModsNeededFor(const std::string &gamePath, const std::string &profile = "");
std::string ModsActivateProfileFor(const ModNeeds &needs, const std::string &label);
// The profile "My content" with these packages (and the cosmetic ones already active), mounting the ruleset if there is one.
ModProfile ModsLooseProfileWith(const std::vector<std::string> &folders, const ModRuleset &ruleset = ModRuleset());

std::vector<std::string> ModsMountedLocalDirs();
std::vector<std::string> ModsMountedDirs();
// A mounted folder is a package's or one of its rulesets'. These give the package's folder and the folder's path below mods/.
std::string ModsPackFolder(const std::string &mountedDir);
std::string ModsDirVfsName(const std::string &mountedDir);
// The ruleset of the profile if it can be mounted (its package is in the profile, installed, and has that layer); empty otherwise.
ModRuleset ModsEffectiveRuleset(const ModProfile &p);
// What the Rules combo offers for these packages (in this order): each ruleset of a package, and, for a package that has
// civilizations but no ruleset, the package alone (layerName empty).
struct ModRulesetEntry {
	ModRuleset ruleset;
	std::string packName, layerName;
};
std::vector<ModRulesetEntry> ModsRulesetEntries(const std::vector<std::string> &folders);
// The civilization set a Rules entry stands for: the one of its package if the package has civilizations, otherwise "" (the game's).
std::string ModsRulesetCivSet(const ModRuleset &choice);
// The entry of the mounted profile. It differs from ModsMountedProfile().ruleset only after ModsMountedChoiceSet.
ModRuleset ModsMountedChoice();
// Remembers another entry that mounts the same files (see ModsSameRuleset), so nothing is reloaded. Ignored if the files differ.
void ModsMountedChoiceSet(const ModRuleset &choice);
// Switching rulesets without restarting the game. ModsSwapMountedRuleset mounts another ruleset in place of the mounted one (its folder in
// the mount list, the profile's ruleset, the patches, its loose files and hidden.txt; no check, see ModsSwitchRulesetWithoutRestart). The game
// keeps the data of the ruleset it started with until game/hotreload.cpp reads the mounted one, when the next match starts.
bool ModsSwapMountedRuleset(const ModRuleset &wanted);
// Something that depends on the mounted folders and is safe to build again (the lobby's list of modes) asks to run after every switch.
void ModsOnRulesetSwapped(void (*hook)());
// game/hotreload.cpp says whether it is installed; without it no ruleset change can skip the restart.
void ModsHotReloadSetReady(bool ready);
// Whether the hook is in place: the rooms and the saves screen only offer an in-place switch then.
bool ModsHotSwitchAvailable();
// Whether the mounted ruleset can be replaced by `wanted` without restarting: the game holds the rules of its start and both rulesets hold only
// the kinds of file the game can read again (see hotswap.h). While a game is running it is only true for the kinds that can wait for the next one.
bool ModsCanSwitchWithoutRestart(const ModRuleset &wanted);
// Why a change to `wanted` keeps the restart, to say it before it is asked: kReadOnce (a file the game reads once, when it starts), kOtherFiles (a kind of
// file the reload does not cover yet: sounds, voices, texts, packs, sprites...) or kHeldImages (an image of the rules the game holds is still in use by
// something that outlives the reload, so a stale picture could be shown). files names the first ones. kNone: it is not about files (or no restart).
enum class ModsRestartKind { kNone, kReadOnce, kGraphicsTail, kOtherFiles, kHeldImages };
struct ModsRestartInfo {
	ModsRestartKind kind = ModsRestartKind::kNone;
	std::vector<std::string> files;
};
ModsRestartInfo ModsRestartReason(const ModRuleset &wanted);
// game/artcache.cpp says which of the images a switch replaces are still held by the game's caches (its names, as the game's own paths ui/...): false if
// the caches could not be read, which is not knowing, which keeps the restart. gameRunning: a game is alive, so what it holds is not what stays.
typedef bool (*ModsArtProbe)(const std::vector<std::string> &files, bool gameRunning, std::vector<std::string> &held);
void ModsSetArtProbe(ModsArtProbe probe);
// What the caches hold changed (they were emptied): the answers the probe gave are asked again.
void ModsArtCacheChanged();
// What the next reload replaces, to make the game read again only what changed: the HotSwapKind bits of the files of the rules the game holds and of the
// mounted ones, and the images among them (game paths, lowercase), to check after the caches are emptied.
struct ModsReloadChange {
	unsigned kinds = 0;
	std::vector<std::string> art;
	std::vector<std::string> entityFolders;
};
ModsReloadChange ModsReloadChanged();
// Replaces the mounted ruleset if ModsCanSwitchWithoutRestart. The caller saves the profile and sets the choice, as for any other
// entry that mounts the same files (ModsMountedChoiceSet).
bool ModsSwitchRulesetWithoutRestart(const ModRuleset &wanted);
// The same, and the mounted profile keeps the ruleset (as the Ruleset row of the skirmish room does), so a restart or the next session has it too.
bool ModsSwitchRulesetAndRemember(const ModRuleset &wanted);
// A switch chosen while a game is running waits for the next game: the start of its LoadGameData mounts it (game/hotreload.cpp), when the old
// game has been torn down. kFailed means it could not be mounted: the profile keeps it and the game restarts.
enum class ModsPending { kNone, kApplied, kFailed };
ModsPending ModsApplyPendingSwitch();
// The load that was going to start that game ended without starting it.
void ModsDropPendingSwitch(const char *why);
// What a room says about one of its packages (the "mods" line of the lobby).
struct RoomPackFact {
	std::string id, version, copyKey, layer, layerKey;
};
// The ruleset a room mounts, when this computer has that exact copy of the package of its ruleset, enabled in the mounted profile (empty
// ruleset if the room has none). False if it does not, or if the room names more than one ruleset. rulesetPackage is the id of the package that
// is the room's ruleset when it has none of its own (the entry that is called by the package's name), or empty.
bool ModsFindRoomRuleset(const std::vector<RoomPackFact> &packs, const std::string &rulesetPackage, ModRuleset &out);
// What the game has to do before the next match so that it plays with the mounted ruleset: nothing, read all its data again, or nothing
// it can do (kRestart: the pair is not one that can be switched in place).
enum class ModsReload { kNone, kReload, kRestart };
ModsReload ModsReloadPlan();
// The game now holds the mounted ruleset.
void ModsHotReloadDone();
const std::string &ModsLanguage();
struct Json;
std::string ModsLocalizedText(const Json &j, const char *key, const std::string &def);

void InstallModsHooks(bool knownExe);

bool ModsAllowedFile(const std::string &relPath);
std::string ModsFolderPath();
// The rle.mmp the game reads its sprites' pixels from: the one extended by a content pack, or the game's own.
std::string ModsRleMmpPath();

std::vector<std::string> ModsLoadOrder(const std::vector<std::string> &folders);
struct ModOrderEntry {
	std::string folder;
	int position = 0;
	int kind = 0;
	int reason = 0;
	std::vector<std::string> related;
};
std::vector<ModOrderEntry> ModsLoadOrderExplained(const ModProfile &p);
bool ModsSameSet(std::vector<std::string> a, std::vector<std::string> b);
struct ModOverlap {
	std::string folder;
	std::string name;
	int files = 0;
	int gameplay = 0;
	int mine = 0;
	int theirs = 0;
	bool problem = false;
	bool declared = false;
	bool choosable = false;
	bool canUseMine = false;
	bool canUseTheirs = false;
	int chosen = 0;
};
struct ModOverlapFile {
	std::string path;
	int kind = kModCosmetic;
	std::string used;
	std::string usedName;
	bool chosen = false;
	std::vector<std::string> folders;
	std::vector<bool> loose;
	bool choosable = false;
	bool fileChosen = false;
};
struct ModOverlapValue {
	std::string file;
	std::string label;
	int kind = kModCosmetic;
	std::string usedName;
};
struct ModIssues {
	std::vector<std::string> problems;
	std::vector<std::string> notices;
	// What the root of the package does to the game's files and patches (see mods/rootrules.h); apart from notices, whose first entry is the note on shared values.
	std::vector<std::string> rootNotes;
	// Information, never a problem: the package's rulesets, and which rulesets of other packages are alternatives to them.
	std::vector<std::string> rulesets;
	int overwrites = 0;
	std::vector<ModOverlap> overlaps;
	std::vector<ModOverlapFile> files;
	std::vector<ModOverlapValue> values;
};
std::map<std::string, ModIssues> ModsIssuesForAll(const ModProfile &p);
std::vector<std::string> ModsProblemsFrom(const ModProfile &p, const std::map<std::string, ModIssues> &issues);
void ModsReadPatchedFiles();
void ModsChooseFiles(ModProfile &p, const std::string &useFolder, const std::string &overFolder);
void ModsChooseFile(ModProfile &p, const std::string &path, const std::string &useFolder);
void ModsClearChoices(ModProfile &p, const std::string &folder);
const std::string *ModsChosenFile(const std::string &rel);
// The file of a mounted pack (or of its ruleset) that answers a name with a translated volume in front ("gameres/icons/x.bmp"; see
// mods/volumes.h), as the VFS name that opens it ("mods/<pack>/.../gameres/icons/x.bmp"), or nullptr. rel is lowercase.
const std::string *ModsVolumeFile(const std::string &rel);
// [Mods] MultiTail=1 (mods/rletail.h, docs/plans/multi-rle-tail.md): several packs' graphics tails share rle.mmp, each in a window of its own, so the sprite descriptors (.mmp files)
// of a pack whose tail is not in the first window get their offsets moved when the game opens them. rel is the game path the engine asked for. Whether the name is one of those files:
bool ModsRleMovesFile(const std::string &rel);
// ...and, given the bytes of the file the engine got (one of the packs'), the VFS path of a copy with the offsets moved, or "" if it is to be used as it is.
std::string ModsRleMoved(const std::string &rel, const std::string &served);
// Whether a file of the root of the pack in this folder replaces a file of the game and is ignored under the ruleset that is mounted (see
// mods/rootrules.h): then whoever serves mod files by name has to leave it and let the game's own be opened. rel is a game path.
bool ModsRootFileIgnored(const std::string &folder, const std::string &rel);
// Whether the loose layer of a pack folder (vfsPrefix "mods/<pack>/" or "mods/<pack>/rulesets/<id>/") is known to have no file called rel, from the scan made when the
// layer was mounted: then the disk need not be asked. False when it has it, when it was not indexed, or when the name is one the index does not decide (mods/layerindex.h).
bool ModsLayerLacks(const std::string &vfsPrefix, const std::string &rel);
