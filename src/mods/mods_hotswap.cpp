// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "MinHook.h"
#include "core/log.h"
#include "addr/state.h"
#include "hooks/media.h"
#include "mods/rulesetauto.h"
#include "mods/hotswap.h"
#include "mods/mods_internal.h"
#include "mods/vfs.h"

using namespace mods_impl;

namespace {
// The ruleset whose data the game holds. The game reads it once per process, so it is the ruleset that was mounted when it started; it
// only changes when game/hotreload.cpp reads another one. Not known until the first swap.
ModRuleset g_engineRules;
bool g_engineKnown = false;
// game/hotreload.cpp has hooked the start of a match. Without that hook no ruleset change can skip the restart.
std::atomic<bool> g_ready{false};
// A switch chosen while a game was running, to be mounted at the start of the next game (see GameKindCanSwitchWhileRunning).
ModRuleset g_pending;
bool g_hasPending = false;
unsigned g_pendingTick = 0;
// What the DLL switched for a game and has to give back (mods/rulesetauto.h). g_autoSwapping: ModsSwapMountedRuleset is being called by it; any other call is the
// player's (or a room's) own choice, which ends what was waiting to be given back.
std::mutex g_autoLock;
AutoState g_auto;
std::atomic<bool> g_autoSwapping{false};

void AutoForget()
{
	std::lock_guard<std::mutex> lock(g_autoLock);
	if (g_auto.active) LogI("content", "auto ruleset: the rules were chosen again, so the ones the player had before the last game are not given back");
	g_auto = AutoState();
}

AutoEntry EntryOf(const ModRuleset &r)
{
	return AutoEntry{r.pack, r.id};
}

// The game object that exists, or null in the menus and the rooms.
void *RunningGame()
{
	return *reinterpret_cast<void *const *>(addr::kGame);
}

void RememberRuleset(const ModRuleset &wanted)
{
	const std::string name = ModsMountedProfile().name;
	ModProfile p = ModsLoadProfile(name);
	p.ruleset = wanted;
	if (!ModsSaveProfile(p)) LogW("content", "the rules could not be saved in the profile \"%s\"; they stay for this session", name.c_str());
	ModsMountedChoiceSet(wanted);
}

bool SameFolder(const std::string &a, const std::string &b)
{
	return _stricmp(a.c_str(), b.c_str()) == 0;
}

// The folder a profile mounts for a ruleset (the same string MountProfileLayers puts in g_mount.dirs); empty if it mounts none.
std::string LayerDir(const ModRuleset &r)
{
	ModInfo m;
	if (r.Empty() || !ModsFind(r.pack, m)) return std::string();
	const ModLayer *layer = ModsFindLayer(m, r.id);
	if (!layer) return std::string();
	std::string dir = ModsDir() + "\\" + m.folder + "\\" + layer->path;
	std::replace(dir.begin(), dir.end(), '/', '\\');
	return dir;
}

// The VFS name of the folder of a ruleset that has loose files ("mods/<pack>/rulesets/<id>/", as MountProfileLayers names it); empty if none.
std::string LooseLayerPrefix(const ModRuleset &r)
{
	ModInfo m;
	if (r.Empty() || !ModsFind(r.pack, m)) return std::string();
	const ModLayer *layer = ModsFindLayer(m, r.id);
	return layer && layer->hasLoose ? "mods/" + m.folder + "/" + layer->path + "/" : std::string();
}

ModsArtProbe g_artProbe = nullptr;
std::atomic<unsigned> g_artGeneration{0};

// The tail of a ruleset's layer, if it has one the DLL can serve (it is not damaged): where it is, and the rle.mmp it was made for.
bool LayerTail(const ModRuleset &r, std::string &folder, std::string &path, uint64_t &baseSize, std::string &baseSha256)
{
	ModInfo m;
	if (r.Empty() || !ModsFind(r.pack, m)) return false;
	const ModLayer *layer = ModsFindLayer(m, r.id);
	if (!layer || !layer->rleTail || !layer->rleTailError.empty()) return false;
	folder = m.folder;
	path = LayerDir(r) + "\\rle.mmp.tail";
	baseSize = layer->rleBaseSize;
	baseSha256 = layer->rleBaseSha256;
	return true;
}

// Whether a package of the mounted profile has a tail in its root (mounted with the profile, in the file the game maps): a ruleset's tail cannot be served beside it.
bool ProfileRootHasTail()
{
	ModProfile p;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		p = g_mount.profile;
	}
	for (const std::string &folder : p.mods) {
		ModInfo m;
		if (ModsFind(folder, m) && m.forbidden.empty() && m.rleTail && m.rleTailError.empty()) return true;
	}
	return false;
}

// The folder of a package and the "rulesets/<id>/" of the ruleset's layer, for its paks; false if the ruleset has no layer.
bool LayerSub(const ModRuleset &r, std::string &folder, std::string &sub)
{
	ModInfo m;
	if (r.Empty() || !ModsFind(r.pack, m)) return false;
	const ModLayer *layer = ModsFindLayer(m, r.id);
	if (!layer) return false;
	folder = m.folder;
	sub = layer->path + "/";
	return true;
}

std::vector<void (*)()> &SwapHooks()
{
	static std::vector<void (*)()> hooks;
	return hooks;
}

// What changes with a ruleset: the files of the folder it mounts and the global files of the root of its package (SwapFilesOf), compared with
// the ruleset `other`. False if the ruleset is not there. Nothing for the game's own rules. A package entry (a package with civilizations and no
// ruleset) mounts no folder, but its global root files come with it.
bool LayerFiles(const ModRuleset &r, const ModRuleset &other, std::vector<std::string> &out)
{
	out.clear();
	if (r.pack.empty()) return true;
	std::lock_guard<std::mutex> lock(g_lock);
	for (const ModInfo &m : g_mods) {
		if (!SameFolder(m.folder, r.pack)) continue;
		std::vector<std::string> layerFiles;
		if (!r.id.empty()) {
			const ModLayer *layer = ModsFindLayer(m, r.id);
			if (!layer) return false;
			// The paks of the folder are mounted in place: what counts is what is inside them.
			std::vector<HotSwapPak> paks;
			for (const LayerPak &p : layer->paks) paks.push_back({p.rel, p.language, p.unreadable, p.members});
			layerFiles = HotSwapExpandPaks(layer->files, paks, ModsLanguage());
		}
		std::vector<std::string> global = m.globalLoose;
		global.insert(global.end(), m.globalPatchFiles.begin(), m.globalPatchFiles.end());
		out = SwapFilesOf(layerFiles, global, SameFolder(m.folder, other.pack));
		return true;
	}
	return false;
}

// Whether the packs of two rulesets are the same pack, for the global files of a root: both none counts.
bool SamePack(const ModRuleset &a, const ModRuleset &b)
{
	return SameFolder(a.pack, b.pack);
}
}

bool ModsSameMount(const ModRuleset &a, const ModRuleset &b)
{
	if (!ModsSameRuleset(a, b)) return false;
	if (SamePack(a, b)) return true;
	// The same folders are mounted. What differs is which package's root files that replace the game's are in use: only those of the package whose
	// ruleset is chosen (mods/rootrules.h), so two choices of different packs are the same mount only if neither pack has any.
	std::lock_guard<std::mutex> lock(g_lock);
	for (const ModInfo &m : g_mods) {
		if ((SameFolder(m.folder, a.pack) || SameFolder(m.folder, b.pack)) && ModsHasGlobalRoot(m)) return false;
	}
	return true;
}

void ModsHotReloadSetReady(bool ready)
{
	g_ready = ready;
}

bool ModsHotSwitchAvailable()
{
	return g_ready;
}

namespace {
// The images two sets of files replace, once each (game paths).
std::vector<std::string> ArtOf(const std::vector<std::string> &from, const std::vector<std::string> &to)
{
	std::vector<std::string> art = HotSwapArtFiles(from);
	for (const std::string &f : HotSwapArtFiles(to)) {
		if (std::find(art.begin(), art.end(), f) == art.end()) art.push_back(f);
	}
	return art;
}

std::string JoinFirst(const std::vector<std::string> &names, size_t count)
{
	std::string out;
	for (size_t i = 0; i < names.size() && i < count; i++) out += (i ? ", " : "") + names[i];
	if (names.size() > count) out += ", ...";
	return out;
}

// The caches the game keeps the images in are asked once per distinct set of images and state of the caches: the rooms ask on every frame.
// held is empty and the result true when nothing is held; false when the caches could not be read.
bool ArtHeld(const std::vector<std::string> &art, bool gameRunning, std::vector<std::string> &held)
{
	held.clear();
	if (art.empty()) return true;
	static std::mutex lock;
	static std::string key;
	static unsigned generation = ~0u;
	static bool known = false, result = true;
	static std::vector<std::string> cached;
	std::string now = gameRunning ? "1" : "0";
	for (const std::string &f : art) now += "|" + f;
	std::lock_guard<std::mutex> guard(lock);
	if (!known || key != now || generation != g_artGeneration.load()) {
		const ModsArtProbe probe = g_artProbe;
		cached.clear();
		result = probe && probe(art, gameRunning, cached);
		known = true;
		key = now;
		generation = g_artGeneration.load();
		if (!result) LogW("content", "the image caches of the game could not be read: a change of ruleset with images (%s) keeps the restart", JoinFirst(art, 3).c_str());
		else if (!cached.empty()) {
			LogW("content", "a change of ruleset replaces images that something the game keeps loaded still uses (%s): it keeps the restart, so that no old picture is shown",
				JoinFirst(cached, 5).c_str());
		}
	}
	held = cached;
	return result;
}

// Whether the files to come and go with a change of ruleset can be read again, and if not why. engineRunning: a game is alive.
bool Decide(bool sameMount, const std::vector<std::string> &fromFiles, const std::vector<std::string> &toFiles, bool gameRunning, ModsRestartInfo *why)
{
	if (SwapDecide(sameMount, fromFiles, toFiles) == HotSwap::kRestart) {
		if (why) {
			const RestartReason reason = HotSwapRestartReason(fromFiles, toFiles);
			why->kind = reason.why == RestartWhy::kReadOnce ? ModsRestartKind::kReadOnce : ModsRestartKind::kOtherFiles;
			why->files = reason.files;
			// One line per distinct reason: the rooms ask on every frame.
			static std::string last;
			const std::string line = JoinFirst(reason.files, kRestartReasonFiles);
			if (last != line) {
				last = line;
				LogI("content", "a change of ruleset keeps the restart: %s (%s)", reason.why == RestartWhy::kReadOnce ? "the game reads these files once, when it starts" : "files of a kind the reload does not cover",
					line.c_str());
			}
		}
		return false;
	}
	// A ruleset's graphics tail is served by the DLL beside the game's rle.mmp: not when a package's root has one in the file the game maps (only one tail at a time),
	// and not without the hook of the sprite data.
	if (((HotSwapKinds(fromFiles) | HotSwapKinds(toFiles)) & kHotTail) && (!RleTailsInPlace() || ProfileRootHasTail())) {
		if (why) {
			why->kind = ModsRestartKind::kGraphicsTail;
			why->files = {"rle.mmp.tail"};
			static bool logged = false;
			if (!logged) {
				logged = true;
				LogI("content", "a change of ruleset keeps the restart: its graphics tail cannot be served beside the one of a package's root (only one tail at a time) or without the hook of the sprite data");
			}
		}
		return false;
	}
	std::vector<std::string> held;
	if (!ArtHeld(ArtOf(fromFiles, toFiles), gameRunning, held) || !held.empty()) {
		if (why) {
			why->kind = ModsRestartKind::kHeldImages;
			why->files = held;
		}
		return false;
	}
	return true;
}

// Everything ModsCanSwitchWithoutRestart and ModsRestartReason need; false if the ruleset cannot be switched in place, and why says it when it is about files.
bool Verdict(const ModRuleset &wanted, ModsRestartInfo *why)
{
	if (why) *why = ModsRestartInfo();
	if (!g_ready) return false;
	// A game that is running has the rules it started with and keeps them until it is gone. A switch chosen then waits for the next game (see
	// ModsSwitchRulesetWithoutRestart); it is only possible for the kinds of game whose load ends in LoadGameData on a new game object.
	void *game = RunningGame();
	if (game) {
		if (!GameKindCanSwitchWhileRunning(GameKindOfVtable(*static_cast<const uintptr_t *>(game)))) return false;
	}
	ModProfile p;
	ModRuleset engine;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.known) return false;
		p = g_mount.profile;
		engine = g_engineKnown ? g_engineRules : p.ruleset;
	}
	const ModRuleset from = p.ruleset;
	p.ruleset = wanted;
	const ModRuleset to = ModsEffectiveRuleset(p);
	// The profile may not be able to mount what was asked (its package is not enabled): then it is not this switch.
	if (!ModsSameChoice(to, wanted) || ModsSameMount(from, to)) return false;
	// What the game has to be made to read is the difference between the rules it holds and the ones asked for.
	std::vector<std::string> fromFiles, toFiles;
	if (!LayerFiles(engine, to, fromFiles) || !LayerFiles(to, engine, toFiles)) return false;
	return Decide(ModsSameMount(engine, to), fromFiles, toFiles, game != nullptr, why);
}
}

bool ModsCanSwitchWithoutRestart(const ModRuleset &wanted)
{
	return Verdict(wanted, nullptr);
}

ModsRestartInfo ModsRestartReason(const ModRuleset &wanted)
{
	ModsRestartInfo info;
	Verdict(wanted, &info);
	return info;
}

void ModsSetArtProbe(ModsArtProbe probe)
{
	g_artProbe = probe;
}

void ModsArtCacheChanged()
{
	g_artGeneration++;
}

namespace {
// Mounts wanted now, or, if a game is running, keeps it for the start of the next one. deferred says which.
bool SwitchOrWait(const ModRuleset &wanted, bool &deferred)
{
	deferred = false;
	if (!ModsCanSwitchWithoutRestart(wanted)) return false;
	if (!RunningGame()) return ModsSwapMountedRuleset(wanted);
	{
		std::lock_guard<std::mutex> lock(g_lock);
		g_pending = wanted;
		g_hasPending = true;
		g_pendingTick = GetTickCount();
	}
	deferred = true;
	LogI("content", "ruleset %s%s%s chosen while a game is running: it is mounted when the next game starts, after this one is gone", wanted.pack.c_str(),
		wanted.id.empty() ? "" : ":", wanted.id.c_str());
	return true;
}
}

bool ModsSwitchRulesetWithoutRestart(const ModRuleset &wanted)
{
	bool deferred;
	return SwitchOrWait(wanted, deferred);
}

ModsPending ModsApplyPendingSwitch()
{
	ModRuleset wanted;
	unsigned tick;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_hasPending) return ModsPending::kNone;
		g_hasPending = false;
		wanted = g_pending;
		tick = g_pendingTick;
	}
	if (!PendingSwitchStillValid(tick, GetTickCount())) {
		LogW("content", "the ruleset %s:%s that was chosen %u ms ago for the next game is dropped (too old: the load did not start a game)", wanted.pack.c_str(),
			wanted.id.c_str(), GetTickCount() - tick);
		return ModsPending::kNone;
	}
	// The profile keeps it first: if mounting fails the game restarts, and the new process has to mount this one.
	RememberRuleset(wanted);
	if (!ModsSwapMountedRuleset(wanted)) return ModsPending::kFailed;
	LogI("content", "ruleset %s%s%s mounted at the start of the game, after the running one was gone", wanted.pack.c_str(), wanted.id.empty() ? "" : ":", wanted.id.c_str());
	return ModsPending::kApplied;
}

void ModsDropPendingSwitch(const char *why)
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (!g_hasPending) return;
	g_hasPending = false;
	LogW("content", "the ruleset %s:%s chosen for the next game is dropped (%s)", g_pending.pack.c_str(), g_pending.id.c_str(), why);
}

bool ModsSwapMountedRuleset(const ModRuleset &wanted)
{
	if (!g_autoSwapping) AutoForget();
	ModProfile p;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.known) return false;
		p = g_mount.profile;
	}
	const ModRuleset before = p.ruleset;
	p.ruleset = wanted;
	const ModRuleset next = ModsEffectiveRuleset(p);
	const std::string oldDir = LayerDir(before), newDir = LayerDir(next);
	const bool sameFiles = ModsSameRuleset(before, next);
	const std::string oldLoose = sameFiles ? std::string() : LooseLayerPrefix(before), newLoose = sameFiles ? std::string() : LooseLayerPrefix(next);
	// The loose files of the new ruleset are mounted before anything else changes, so a failure leaves everything as it was.
	if (!newLoose.empty() && !MountLooseFolder(newLoose)) {
		LogE("content", "the loose files of the ruleset %s could not be mounted; nothing was changed", newLoose.c_str());
		return false;
	}
	// Its paks too (the engine's file systems for them are put in its list, below the loose layers).
	std::string newFolder, newSub, oldFolder, oldSub;
	const bool newHasPaks = LayerSub(next, newFolder, newSub), oldHasPaks = !sameFiles && LayerSub(before, oldFolder, oldSub);
	if (!sameFiles && newHasPaks && !MountLayerPaks(newFolder, newSub)) {
		LogE("content", "the paks of the ruleset %s could not be mounted; nothing was changed", newSub.c_str());
		if (!newLoose.empty()) UnmountLooseFolder(newLoose);
		return false;
	}
	// Its graphics tail, if it has one: the DLL maps the file and answers the game's sprite data for it; the entities of the folders that change are loaded again
	// by the reload (their .rle.mmp descriptors are among the files that come and go). The tail of the ruleset that goes stays mapped (see mods_rle.cpp).
	std::string tailFolder, tailPath, tailSha;
	uint64_t tailBase = 0;
	std::string oldTailFolder, oldTailPath, oldTailSha;
	uint64_t oldTailBase = 0;
	const bool newHasTail = LayerTail(next, tailFolder, tailPath, tailBase, tailSha);
	const bool oldHadTail = !sameFiles && LayerTail(before, oldTailFolder, oldTailPath, oldTailBase, oldTailSha);
	if (!sameFiles && newHasTail && !RleActivateTail(tailFolder, tailPath, tailBase, tailSha)) {
		LogE("content", "the graphics tail of the ruleset %s could not be mounted; nothing was changed", tailFolder.c_str());
		if (newHasPaks) UnmountLayerPaks(newFolder, newSub);
		if (!newLoose.empty()) UnmountLooseFolder(newLoose);
		return false;
	}
	if (!sameFiles && !newHasTail && oldHadTail) RleDeactivateTail();
	std::vector<std::string> dirs;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_engineKnown) {
			g_engineRules = before;
			g_engineKnown = true;
		}
		std::vector<std::string> &mounted = g_mount.dirs;
		if (!oldDir.empty()) {
			mounted.erase(std::remove_if(mounted.begin(), mounted.end(), [&](const std::string &d) { return SameFolder(d, oldDir); }), mounted.end());
		}
		if (!newDir.empty()) {
			// A ruleset goes right above its package, as MountProfileLayers mounts it.
			const std::string root = ModsDir() + "\\" + next.pack;
			const auto at = std::find_if(mounted.begin(), mounted.end(), [&](const std::string &d) { return SameFolder(d, root); });
			mounted.insert(at, newDir);
		}
		g_mount.profile.ruleset = next;
		dirs = mounted;
	}
	if (!oldLoose.empty()) UnmountLooseFolder(oldLoose);
	if (oldHasPaks) UnmountLayerPaks(oldFolder, oldSub);
	VfsResetPatchedAll();
	MediaSetModDirs(dirs);
	{
		// The files the packs hide are the ones of the new ruleset's hidden.txt; the game asks the hidden set on every open and search.
		ModProfile now;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			now = g_mount.profile;
		}
		ApplyHiddenFiles(now);
		// The global files of the root of the package whose ruleset is now in use are mounted and the other packs' are ignored.
		PublishRootRefusals(now);
		PublishVolumeFiles(now);
		PublishLayerDiag(now);
		PublishFileSources(now);
		PublishLayerIndex(now);
	}
	for (void (*hook)() : SwapHooks()) hook();
	std::vector<std::string> files;
	LayerFiles(next, before, files);
	LogI("content", "ruleset changed without a restart: %s%s%s -> %s%s%s (files of the new one: %s; loose layer: %s%s)", before.pack.c_str(),
		before.id.empty() ? "" : ":", before.id.c_str(), next.pack.c_str(), next.id.empty() ? "" : ":", next.id.c_str(),
		HotSwapKindsText(HotSwapKinds(files)).c_str(), newLoose.empty() ? "none" : "mounted", oldLoose.empty() ? "" : ", the old one taken out");
	return true;
}

ModsReload ModsReloadPlan()
{
	ModRuleset engine, mounted;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_engineKnown || !g_mount.known) return ModsReload::kNone;
		engine = g_engineRules;
		mounted = g_mount.profile.ruleset;
	}
	if (ModsSameMount(engine, mounted)) return ModsReload::kNone;
	std::vector<std::string> fromFiles, toFiles;
	if (!LayerFiles(engine, mounted, fromFiles) || !LayerFiles(mounted, engine, toFiles)) return ModsReload::kRestart;
	// The old game is gone: nothing running holds an image of the rules it had.
	return g_ready && Decide(false, fromFiles, toFiles, false, nullptr) ? ModsReload::kReload : ModsReload::kRestart;
}

ModsReloadChange ModsReloadChanged()
{
	ModsReloadChange change;
	ModRuleset engine, mounted;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_engineKnown || !g_mount.known) return change;
		engine = g_engineRules;
		mounted = g_mount.profile.ruleset;
	}
	// A reload for other classes with the same rules (game/loadneeded.h): no file changes, so no text, picture or entity is touched.
	if (ModsSameMount(engine, mounted)) return change;
	std::vector<std::string> fromFiles, toFiles;
	if (!LayerFiles(engine, mounted, fromFiles) || !LayerFiles(mounted, engine, toFiles)) return change;
	change.kinds = HotSwapKinds(fromFiles) | HotSwapKinds(toFiles);
	change.art = ArtOf(fromFiles, toFiles);
	std::vector<std::string> both = fromFiles;
	both.insert(both.end(), toFiles.begin(), toFiles.end());
	change.entityFolders = HotSwapEntityFolders(both);
	return change;
}

void ModsOnRulesetSwapped(void (*hook)())
{
	SwapHooks().push_back(hook);
}

void ModsHotReloadDone()
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_engineRules = g_mount.profile.ruleset;
}

bool ModsSwitchRulesetAndRemember(const ModRuleset &wanted)
{
	bool deferred;
	if (!SwitchOrWait(wanted, deferred)) return false;
	// A switch that waits for the next game is remembered when it is mounted (ModsApplyPendingSwitch).
	if (!deferred) RememberRuleset(wanted);
	return true;
}

bool ModsFindRoomRuleset(const std::vector<RoomPackFact> &packs, const std::string &rulesetPackage, ModRuleset &out)
{
	out = ModRuleset();
	const RoomPackFact *with = nullptr;
	for (const RoomPackFact &f : packs) {
		if (f.layer.empty()) continue;
		if (with) return false;
		with = &f;
	}
	if (with && !rulesetPackage.empty()) return false;
	if (!with && !rulesetPackage.empty()) {
		// The room's ruleset is a package with no ruleset of its own: this computer needs that exact copy, mounted.
		const RoomPackFact *fact = nullptr;
		for (const RoomPackFact &f : packs) {
			if (_stricmp(f.id.c_str(), rulesetPackage.c_str()) == 0) fact = &f;
		}
		if (!fact) return false;
		std::vector<std::string> mounted;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			mounted = g_mount.profile.mods;
		}
		std::lock_guard<std::mutex> lock(g_lock);
		for (const ModInfo &m : g_mods) {
			if (_stricmp(m.id.c_str(), fact->id.c_str()) != 0 || m.version != fact->version || ModsCompareRoomCopy(m, fact->copyKey) != RoomCopy::kSame) continue;
			if (!m.layers.empty() || std::none_of(mounted.begin(), mounted.end(), [&](const std::string &f) { return SameFolder(f, m.folder); })) continue;
			out.pack = m.folder;
			return true;
		}
		return false;
	}
	if (!with) return true;
	std::vector<std::string> mounted;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		mounted = g_mount.profile.mods;
	}
	std::lock_guard<std::mutex> lock(g_lock);
	for (const ModInfo &m : g_mods) {
		if (_stricmp(m.id.c_str(), with->id.c_str()) != 0 || m.version != with->version) continue;
		if (ModsCompareRoomCopy(m, with->copyKey) != RoomCopy::kSame || ModsCompareRoomLayer(m, with->layer, with->layerKey) != RoomCopy::kSame) continue;
		if (std::none_of(mounted.begin(), mounted.end(), [&](const std::string &f) { return SameFolder(f, m.folder); })) continue;
		const ModLayer *layer = ModsFindLayer(m, with->layer);
		if (!layer) continue;
		out.pack = m.folder;
		out.id = layer->id;
		return true;
	}
	return false;
}

namespace {
// Whether the game, holding the rules `from`, can be made to read `to` when a game starts: the test ModsReloadPlan makes, with no game alive.
bool ReloadFeasible(const ModRuleset &from, const ModRuleset &to, std::string &why)
{
	if (!g_ready) {
		why = "the hot reload is not installed";
		return false;
	}
	if (ModsSameMount(from, to)) return true;
	std::vector<std::string> fromFiles, toFiles;
	if (!LayerFiles(from, to, fromFiles) || !LayerFiles(to, from, toFiles)) {
		why = "the files of the ruleset cannot be read";
		return false;
	}
	ModsRestartInfo info;
	if (Decide(false, fromFiles, toFiles, false, &info)) return true;
	why = info.kind == ModsRestartKind::kReadOnce ? "it has files the game reads once, when it starts"
		: info.kind == ModsRestartKind::kGraphicsTail ? "its graphics tail cannot be served"
		: info.kind == ModsRestartKind::kHeldImages ? "images of the rules held are still in use by the game"
		: "it has files of a kind the reload does not cover";
	if (!info.files.empty()) why += " (" + JoinFirst(info.files, kRestartReasonFiles) + ")";
	return false;
}
}

namespace {
AutoOutcome ApplyDecision(const AutoDecision &decision, std::string &detail)
{
	ModProfile p;
	ModRuleset held;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_mount.known) {
			detail = "the mounted content is not known yet";
			return AutoOutcome::kCannot;
		}
		p = g_mount.profile;
		held = g_engineKnown ? g_engineRules : p.ruleset;
	}
	AutoStep step;
	{
		std::lock_guard<std::mutex> lock(g_autoLock);
		step = AutoPlanStep(g_auto, EntryOf(p.ruleset), decision);
		if (!step.change) {
			g_auto = step.next;
			detail = "mounted: " + AutoEntryLabel(EntryOf(p.ruleset));
			return AutoOutcome::kUnchanged;
		}
	}
	const bool giveBack = !decision.apply;
	ModRuleset target;
	target.pack = step.target.pack;
	target.id = step.target.id;
	ModProfile asked = p;
	asked.ruleset = target;
	if (!ModsSameChoice(ModsEffectiveRuleset(asked), target)) {
		detail = "its package is not enabled in the mounted content, or it has no such ruleset";
		if (giveBack) {
			std::lock_guard<std::mutex> lock(g_autoLock);
			g_auto = AutoState();
		}
		return AutoOutcome::kCannot;
	}
	std::string restartNote;
	if (giveBack) {
		// Given back even so: the player's own rules are not left unmounted. The way back was checked when the switch was made, so this is rare; if it happens, the next
		// game reads the data as for any ruleset that needs a restart.
		std::string why;
		if (!ReloadFeasible(held, target, why)) restartNote = "; the game cannot read them again without a restart (" + why + ")";
	}
	else {
		// The game reads the rules once per process: if it cannot read these now, or the way back later, it would restart in the middle of starting a game. It does not switch.
		std::string why;
		ModRuleset back;
		back.pack = step.next.baseline.pack;
		back.id = step.next.baseline.id;
		if (!ReloadFeasible(held, target, why)) {
			detail = "it cannot be switched without a restart: " + why;
			return AutoOutcome::kCannot;
		}
		if (!ReloadFeasible(target, back, why)) {
			detail = "the way back to " + AutoEntryLabel(step.next.baseline) + " would need a restart: " + why;
			return AutoOutcome::kCannot;
		}
	}
	g_autoSwapping = true;
	const bool ok = ModsSwapMountedRuleset(target);
	g_autoSwapping = false;
	if (!ok) {
		detail = "the ruleset could not be mounted, nothing was changed";
		return AutoOutcome::kFailed;
	}
	{
		std::lock_guard<std::mutex> lock(g_autoLock);
		g_auto = step.next;
	}
	detail = AutoEntryLabel(EntryOf(p.ruleset)) + " -> " + AutoEntryLabel(step.target) + restartNote;
	return AutoOutcome::kSwitched;
}

}

AutoOutcome ModsAutoRulesetStart(AutoGame game, AutoDecision &decision, std::string &detail)
{
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_mount.known) game.current = EntryOf(g_mount.profile.ruleset);
	}
	{
		// What the player has mounted is what an earlier switch of the DLL will give back, not what it left.
		std::lock_guard<std::mutex> lock(g_autoLock);
		if (g_auto.active) game.current = g_auto.baseline;
	}
	decision = AutoDecide(game);
	return ApplyDecision(decision, detail);
}

AutoOutcome ModsAutoRulesetGiveBack(std::string &detail)
{
	return ApplyDecision(AutoDecision(), detail);
}

bool ModsAutoRulesetActive()
{
	std::lock_guard<std::mutex> lock(g_autoLock);
	return g_auto.active;
}

std::vector<AutoEntry> ModsAutoPackEntries(const std::string &packFolder)
{
	std::vector<AutoEntry> out;
	ModInfo m;
	if (packFolder.empty() || !ModsFind(packFolder, m)) return out;
	for (const ModLayer &layer : m.layers) out.push_back(AutoEntry{m.folder, layer.id});
	return out;
}
