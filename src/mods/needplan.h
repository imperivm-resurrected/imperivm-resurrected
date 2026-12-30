// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

// Which content packs a match loads ([Mods] LoadNeeded). A pack with civilizations that nobody plays in the match is left out of the load of its
// classes and scripts; everything else stays. Pure, so it is tested without the game.
struct NeedPack {
	std::string folder;
	// The indices of the civilizations the pack declares (10 and up). Empty: the pack has none.
	std::vector<int> civs;
	// The folders of the packs it requires (already looked up by id).
	std::vector<std::string> requires;
	// Not empty: the pack stays whatever the match plays, and this is why (it has the ruleset in use...).
	std::string keepWhy;
};

struct NeedVerdict {
	bool load = true;
	std::string why;
};

// One verdict per pack, in order. played: the civilization index of every seat of the match (game civilizations, below 10, are ignored).
// A pack is kept when it has no civilizations, when keepWhy says so, when a seat plays one of its civilizations, or when a kept pack requires it.
std::vector<NeedVerdict> NeedPlan(const std::vector<NeedPack> &packs, const std::vector<int> &played);

// The classes (data/classes/**/*.sc.xml) that the packs left out provide and nobody else does: not a pack that is kept (left holds the
// files of each pack left out, kept those of the packs kept) and not the game (gameHas). Those are the ones the match can do without; a name
// that a kept pack or the game also has is served exactly as it is with every pack loaded. Lowercase, "/".
std::set<std::string> NeedHidden(const std::vector<const std::vector<std::string> *> &left, const std::vector<const std::vector<std::string> *> &kept,
	const std::function<bool(const std::string &)> &gameHas);

// What the game's class registry holds, and so whether the next match can use it. The game reads its classes once per process (LoadGameData fills a registry
// that only ShutdownGameDataSystems/InitGameDataSystems, the hot reload, empties), so a match that needs other classes than the ones held has to make the game
// read its data again, or it plays with the classes of the match before.
// kNothing: no match has read them yet (a process start or a reload just made); kSet: they were read with these class files hidden (empty: every pack);
// kUnknown: a read that did not end well.
struct NeedHeld {
	enum State { kNothing, kSet, kUnknown } state = kNothing;
	std::set<std::string> hidden;
};

struct NeedChange {
	bool reload = false;
	// Class files the registry lacks and the match needs (hidden before, wanted now); and those it holds and the match does not need (to be freed).
	unsigned missing = 0, extra = 0;
};

// Whether a match that wants these class files hidden needs the game to read its data again. Either direction: a class it needs is not held (missing) or a
// class it does not need is (extra, memory). An unknown state reloads.
NeedChange NeedReloadFor(const NeedHeld &held, const std::set<std::string> &wanted);

// The state after LoadGameData read the classes with these hidden. ok: it returned without an error.
NeedHeld NeedHeldAfter(const std::set<std::string> &hidden, bool ok);

// The game's own generator of random numbers (CRandomLcg32::GetRandomRange, 0063ff00) on a seed of ours: the same on every computer that has
// the same seed, which is how the civilization of a Random seat is drawn before the data is read (see CivsDrawAhead).
struct NeedRandom {
	explicit NeedRandom(uint32_t seed) : state(seed) {}
	// A number from lo to hi, both included.
	int Range(int lo, int hi);
	uint32_t state;
};
