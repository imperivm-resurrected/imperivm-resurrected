// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct Civ {
	std::string id;
	std::string constant;
	int index = 0;
	bool automaticIndex = false;
	int base = 0;
	std::string internalName;
	std::string letterUp, letterLow;
	bool ownLetter = false;
	int biome = -1;
	std::string templatePrefix;
	bool random = true;
	bool ai = false;
	bool ownAi = false;
	bool variant = false;
	bool replacesBase = false;
	std::map<std::string, std::string> aliasClasses, aliasOrders;
	bool AiAlias() const { return ai && !ownAi; }
	std::string folder;
	std::vector<std::pair<std::string, std::string>> names;
	std::string modFolder;
	// The id of the content pack (its set in a room). The folder can differ between computers; the id does not.
	std::string modId;
};

inline constexpr char kGameCivPrefixes[] = "grcimbet";
bool CivSetPrefix(Civ &c, const std::string &prefix);
// Returns the owner's civilization index, or -1 when the prefix is available.
int CivPrefixClash(const Civ &c, const std::vector<const Civ *> &accepted);

void CivsRebuild();
const Civ *CivByIndex(int index);
const Civ *CivByName(const std::string &name);
std::vector<Civ> CivsList();
std::string CivDisplayName(const Civ &c);

const char *GameCivName(int index);
int GameCivByName(const std::string &name);
int CivsPlayerCiv(int player);

// The Random players of a new game's settings get their civilization now instead of when the game starts (CVXBasicGame::StartGame), so that the
// data of the packs they play is known before it is read. The pools and the chances are those of the draw StartGame makes (DrawRace); the numbers come from
// `seed`, which every computer of an online game has the same (the game's own sync seed, settings+0xdbc). Players with a mask of game civilizations and
// players nobody sits at are drawn as the game does. Fills `races` (if given) with the race of every seated player. Returns how many were drawn.
int CivsDrawAhead(char *settings, uint32_t seed, std::vector<int> *races);
// The same list of races for a game whose settings are not ours to change (an adventure, a conquest): nothing is drawn. Returns how many seated players still ask the
// game to draw their civilization (Random, or Mutable unless askMutable is false) and so could play any.
int CivsSeatsRead(const char *settings, bool askMutable, std::vector<int> *races);

void *CivsLocalPlayer();
struct CivRaceAsBase {
	explicit CivRaceAsBase(void *player);
	~CivRaceAsBase();
	CivRaceAsBase(const CivRaceAsBase &) = delete;
	CivRaceAsBase &operator=(const CivRaceAsBase &) = delete;
	int *slot = nullptr;
	int real = 0;
};

std::vector<std::string> CivsErrorsFor(const std::string &folder);
void CivsRegisterConstants(void *engine);

void CivsOnRoomShown(void *dlg);
const char *CivsRoomSeparator();
std::vector<int> CivsRoomOrder(int items);
// Whether the room's sets (CivRoomSets) allow the civilization. "Random" is always allowed.
bool CivsRoomAllows(int race);
// Of the civilizations of the slots (-1: nobody), the positions the room's sets do not allow: those go back to Random.
std::vector<int> CivsSlotsToReset(const std::vector<int> &races);
struct CivSet {
	std::string id, name;
};
// The sets the host can pick for a room: the game's, and one per content pack that has civilizations.
std::vector<CivSet> CivsSets();
// The room's Mod dropdown: the mods whose civilizations the room lists (the game's first), and the mod of each dropdown item (-1 for
// Random and the rest), for a dropdown of `items` items. Both empty when there is nothing to choose between, or the dropdown has no
// "Random within a mod" items.
struct CivMod {
	int group;
	std::string name;
};
struct CivPicks {
	std::vector<CivMod> mods;
	std::vector<int> itemMod;
};
CivPicks CivsRoomPicks(int items);
// The item of "Random within the mod": what a slot holds when it has a mod and no civilization yet.
int CivsModRandomItem(int group);
// The Civilization dropdown under a mod: its Random first, then its civilizations without their " (Mod)". Empty as CivsRoomPicks.
struct CivModItem {
	int item;
	std::string name;
};
std::vector<CivModItem> CivsModItems(int group, const std::vector<std::string> &raceNames);
int CivsRoomReplacement(int item, int items);
int CivsRaceOfRoomItem(int item);
int CivsRoomItemOfRace(int race);
void CivsBuildBegin();
void CivsBuildEnd(void *settings);

const char *CivsCityClassName(void *registry, const char *name, std::string &buf);

void InstallCivs(bool knownExe);
void InstallCivUi(bool knownExe);

void InstallCivAi(bool knownExe);
void CivAiRebuild();
