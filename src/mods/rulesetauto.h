// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "mods/hotswap.h"

// [Mods] AutoRuleset: what a game is played with is decided by what is played, not by the last room. Adventures and conquests have no Rules picker, so they
// would run with whatever the last room left mounted.
//   - A skirmish and an online game: the room's ruleset (nothing is done).
//   - An adventure or a conquest of a pack: a ruleset of that pack (the entries its Rules combo offers). Several: the one the player has mounted if it is one of them,
//     else the first. None: the game's own rules (Original). Of the game or a loose file: Original.
//   - A saved game or a replay: the ruleset it was saved with (the note beside it, see ModsSavedRuleset); one without a usable note: nothing is done.
//   - The editor: nothing is done.
// What the player had mounted comes back when the game ends (game/autoruleset.cpp), and the profile on disk is never written. Pure, so it is tested without the game.

// A Rules entry: layer `id` of the package in folder `pack`, the package alone (id empty), or, with both empty, the game's own rules.
struct AutoEntry {
	std::string pack, id;
};
bool AutoSameEntry(const AutoEntry &a, const AutoEntry &b);
// "pack:id", "pack" or "Original".
std::string AutoEntryLabel(const AutoEntry &e);

struct AutoGame {
	bool enabled = true;
	GameKind kind = GameKind::kUnknown;
	// A saved game or a replay, and whether its note says the ruleset it was saved with (savedEntry; empty: the game's own).
	bool saved = false;
	bool savedKnown = false;
	AutoEntry savedEntry;
	// The folder of the pack that has the map of a new game; empty for a map of the game, a loose one or a random one. packEntries: the Rules entries that pack offers.
	std::string mapPack;
	std::vector<AutoEntry> packEntries;
	// What is mounted now.
	AutoEntry current;
};

struct AutoDecision {
	// false: the game plays with what the player has chosen. why says which case it is, for the log.
	bool apply = false;
	AutoEntry target;
	std::string why;
};
AutoDecision AutoDecide(const AutoGame &game);

// What the DLL changed for the player and has to give back: baseline is what was mounted before the first automatic switch.
struct AutoState {
	bool active = false;
	AutoEntry baseline;
};

struct AutoStep {
	// Mount `target` now (it is not what is mounted). next is the state once that is done; it is only kept if it was.
	bool change = false;
	AutoEntry target;
	AutoState next;
};
// What to do at the start of a game (with its decision) or at the end of one (a decision that does not apply: the baseline comes back).
AutoStep AutoPlanStep(const AutoState &state, const AutoEntry &mounted, const AutoDecision &decision);

// Done by mods/mods_hotswap.cpp and mods/mods_needs.cpp (the test of this file does not link them).
enum class AutoOutcome { kUnchanged, kSwitched, kCannot, kFailed };
// Decides for the game that starts (game.current is filled in: what the player has mounted, or what they had before an earlier switch of the DLL) and carries it out with
// the existing hot switch: no restart, never written to the profile. kCannot: the switch is not made (it would need a restart, now or on the way back, or its package is not
// enabled): the game plays with what is mounted, and detail says why. detail also says what was done, for the log.
AutoOutcome ModsAutoRulesetStart(AutoGame game, AutoDecision &decision, std::string &detail);
// Gives back what the player had mounted, if a switch of the DLL is waiting for it. kUnchanged when there is nothing to give back.
AutoOutcome ModsAutoRulesetGiveBack(std::string &detail);
// Whether a switch made by the DLL is waiting to be given back.
bool ModsAutoRulesetActive();
// The Rules entries with a ruleset of its own that a pack offers (a pack with none offers none: its games use the game's own rules), in the order of its combo.
std::vector<AutoEntry> ModsAutoPackEntries(const std::string &packFolder);
// The ruleset a saved game or a replay was saved with, from the note beside it (<save>.mods.json); false when it has none that can be read (written by an older
// version). A save made with the game's own rules gives the empty entry.
bool ModsSavedRuleset(const std::string &gamePath, AutoEntry &out);
