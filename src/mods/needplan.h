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
// classes and scripts; everything else stays. A map that is not the game's or a pack's (a loose file, one received online, an adventure) can place or name
// the classes of any pack, so what the map names counts too (NeedFacts). Pure, so it is tested without the game.

// What a map file names: every quoted string of its xml and scripts (a class is placed by `class="GSpearman"` and created by a script with "GSpearman"), and the
// text a script joins to build a name ("KHero" + n). Lowercase. Pure numbers are left out.
struct NeedFacts {
	std::set<std::string> names;
	std::set<std::string> prefixes;
};

// Adds the strings of one text file of a map to `out`: an xml (script false; a string may span lines) or a script (a string ends with its line). A string of up to
// 120 characters; one that is followed by a + (a name a script is building) and has three characters or more is also a prefix.
void NeedCollectNames(const std::string &text, bool script, NeedFacts &out);

struct NeedPack {
	std::string folder;
	// The indices of the civilizations the pack declares (10 and up). Empty: the pack has none.
	std::vector<int> civs;
	// The folders of the packs it requires (already looked up by id).
	std::vector<std::string> requires;
	// Not empty: the pack stays whatever the match plays, and this is why (it has the ruleset in use...).
	std::string keepWhy;
	// For a match that has NeedFacts: the names (lowercase) of the classes only this pack can give (the file names of data/classes/**/*.sc.xml without the
	// extension, not the game's own).
	// shortcut: a class is known by the name of its file, which is not always its id (1 in 100 in the 13 packs: a winter copy, a hero that repeats another's id). A pack
	// kept by a name that is only a file name is found out by reading that file (mods_need.cpp); a map that names only an id that is not a file name would not bring its
	// pack. None of the 424 maps of the test (tools/need-corpus.cpp) does. Upgrade when it is seen in a log.
	std::set<std::string> classes;
};

struct NeedVerdict {
	bool load = true;
	std::string why;
	// Kept because the map names this class of the pack (lowercase file name); empty for any other reason.
	std::string namedClass;
};

// The id of the class a .sc.xml declares (the id of its first <class> tag), lowercase; empty when it has none. The id is not always the file's name, and a file can be
// named as another pack's class that is not its own.
std::string NeedClassId(const std::string &xml);

// One verdict per pack, in order. played: the civilization index of every seat of the match (game civilizations, below 10, are ignored).
// A pack is kept when it has no civilizations, when keepWhy says so, when a seat plays one of its civilizations, when the map (facts, if not null) names one of its
// classes or builds a name that one of its classes starts with, or when a kept pack requires it.
std::vector<NeedVerdict> NeedPlan(const std::vector<NeedPack> &packs, const std::vector<int> &played, const NeedFacts *facts = nullptr);

// NeedPlan, then each pack that is kept only because the map names one of its classes is let go if no file of that name declares that id: a class is known by the
// name of its file, and "winter/GShipyard1.sc.xml" has the id GShipyard1Winter, not the game's GShipyard1 that the map names. fileIds(pack, name) gives the ids declared by
// the files of the pack that have that name (NeedClassId of each); an empty id is a file that cannot be read (in a .pak), and keeps the pack as named.
typedef std::function<std::vector<std::string>(size_t pack, const std::string &name)> NeedFileIds;
std::vector<NeedVerdict> NeedPlanChecked(std::vector<NeedPack> packs, const std::vector<int> &played, const NeedFacts &facts, const NeedFileIds &fileIds);

// The same for a saved game or a replay: its game had left these packs out (their folders), and read all the others, so this one does too, whatever its seats play.
// A pack with the ruleset in use (keepWhy) is read, and one the save does not name (installed since) too.
std::vector<NeedVerdict> NeedPlanSaved(const std::vector<NeedPack> &packs, const std::vector<std::string> &left);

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
