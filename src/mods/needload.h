// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

#include "mods/needplan.h"

// [Mods] LoadNeeded: what the packs of the profile give to the load of one match (see mods/needplan.h for the rule, game/loadneeded.cpp for the caller).
struct NeedReport {
	std::vector<std::string> loaded, left; // pack names, each with its reason in brackets
	std::vector<std::string> leftFolders;
	unsigned hiddenClasses = 0;
};

// What is known of the match besides the seats. Both null: the match is on a map of the game or a random one.
struct NeedAbout {
	// The folder of the pack that has the map of the match, if one does: it stays.
	std::string mapPack;
	// The map is a file (a loose one, one received online, an adventure): what it names.
	const NeedFacts *map = nullptr;
	// A saved game or a replay: the folders of the packs that were left out when it was saved. Every other pack was read.
	const std::vector<std::string> *savedLeft = nullptr;
};

// The classes that only the packs the match does not play provide, which the game must not see while it reads its classes (empty when no pack is left out).
// civsOfPack: the indices of the civilizations each mounted pack declares, by lowercase folder. played: the civilization of every seat. Changes nothing.
std::set<std::string> ModsNeedPlan(const std::map<std::string, std::vector<int>> &civsOfPack, const std::vector<int> &played, const NeedAbout &about, NeedReport &out);

// Where the file of a map is on disk: false for a map that is not a file of the game folder or of a pack's folder (it is inside a .pak). `name` is what the game
// settings call the map; packFolder, the folder of the pack that has it, if one does.
bool ModsNeedMapFile(const std::string &name, std::string &path, std::string &packFolder);

// What the registry of classes holds, for the note beside a saved game or a replay: the folders of the packs whose classes were left out of the last read, or
// unknown (the read failed, or none was made). Set by game/loadneeded.cpp, read when a save is written.
void ModsNeedSetHeld(bool known, const std::vector<std::string> &leftFolders);
bool ModsNeedHeld(std::vector<std::string> &leftFolders);
// The note beside the saved game or replay at `gamePath` (as the game names it): the folders of the packs left out when it was written. False when it has none
// (written by an older build, or by a game that read everything without saying so).
bool ModsNeedSavedLeft(const std::string &gamePath, std::vector<std::string> &leftFolders);
// Makes the game not see them until ModsNeedEnd.
void ModsNeedHide(const std::set<std::string> &hidden);
// Takes them back. Returns how many of them the game asked for while they were hidden (the ones it listed or opened).
unsigned ModsNeedEnd();
