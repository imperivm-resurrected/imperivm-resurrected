// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

// The "mod" of a civilization in the room's pickers: group 0 is the game's own civilizations, the others one content pack each.
constexpr int kCivGroupGame = 0;
// A slot that plays "Random within a mod" is, for the room's rules, the race kRandomInGroupRace + group: far from the game's 0-8 and
// from the civilization indices (10-127), so a check that asks whether a civilization is allowed cannot mistake one for the other.
constexpr int kRandomInGroupRace = 1000;

struct RoomCiv {
	int base = 0;
	bool replacesBase = false;
	bool allowed = true;
	int group = kCivGroupGame;
};

// The items of the room's civilization lists, in order. Civilizations the room does not allow are left out; so are the game's
// own when gameAllowed is false, and the ones another allowed civilization replaces.
std::vector<int> CivRoomOrder(const std::vector<RoomCiv> &civs, int items, bool gameAllowed = true);
int CivRoomReplacement(const std::vector<RoomCiv> &civs, int item, int items);
int CivRoomBaseOfItem(int item);
int CivRoomItemOfBase(int race);

// The dropdown's items after the civilizations are one "Random within the mod" per group: item 10 + civs + group.
int CivRoomRandomItem(int civs, int group);
// The group of such an item, -1 when `item` is not one of them.
int CivRoomGroupOfRandomItem(int item, int civs, int groups);
// The mod an item belongs to: 0 for a game civilization (items 0-7), the group of a civilization (10 and up) or of a random item; -1
// for Random (8), the separator (9) and anything else.
int CivRoomItemGroup(const std::vector<RoomCiv> &civs, int item, int groups);
// The groups the room's Mod dropdown offers, the game's first: those with a civilization the room lists.
std::vector<int> CivRoomGroups(const std::vector<RoomCiv> &civs, bool gameAllowed);
// The civilization items of one group the room lists. The game's are the ones no allowed civilization replaces.
std::vector<int> CivRoomGroupItems(const std::vector<RoomCiv> &civs, bool gameAllowed, int group);
// The names of a mod's civilizations without the " (Mod)" they share at the end, which the Mod dropdown already says. Unchanged when
// not all of them have it, or removing it would leave two equal or an empty one.
std::vector<std::string> CivShortNames(const std::vector<std::string> &names);

struct RandomCiv {
	int index = 0;
	int base = 0;
	bool replacesBase = false;
	bool random = true;
	bool ai = false;
	bool allowed = true;
	int group = kCivGroupGame;
};

// What the random draw picks among: first one of the groups (a game civilization or the ones that replace it, or an independent
// one), then one civilization of the group. Empty when the room allows nothing that can be drawn.
std::vector<std::vector<int>> CivRandomGroups(const std::vector<RandomCiv> &civs, bool ai, bool gameAllowed);

// What "Random within a mod" picks among: the civilizations of `group` the room allows that can be drawn (the AI draws only its own).
// The game's group is its civilizations that no allowed one replaces. Empty when the group has none: the draw is then the plain one.
std::vector<int> CivRandomPoolIn(const std::vector<RandomCiv> &civs, bool ai, bool gameAllowed, int group);

// Whether the room lets a player have `race`: a game civilization (0-7) unless the game's set is off and no allowed civilization
// replaces it, Random (8) always, a civilization of a pack (10 and up) when its set is on, kRandomInGroupRace + group when the group has something to list. civs[].allowed says whether its set is on.
bool CivRaceAllowed(const std::vector<RandomCiv> &civs, bool gameAllowed, int race);

// The slots (their positions in `races`) whose civilization the room does not allow any more, and that go back to Random.
// races[i] is the civilization of slot i, or -1 when nobody plays there.
std::vector<int> CivSlotsToReset(const std::vector<int> &races, const std::vector<RandomCiv> &civs, bool gameAllowed);

// Whether sending slots back to Random is told to the player. A new room is normalized once, silently, the first time it has seated
// nations to look at: its default sets (from the Rules entry) can leave out the nation a slot starts on, and that is not news.
// After that, and once the host has edited the sets, every reset is told.
struct CivResetGate {
	bool configured = false;
	// One look at the room's slots; seated is how many hold a nation. Returns whether the resets found now are told.
	bool Look(size_t seated)
	{
		if (configured) return true;
		if (seated > 0) configured = true;
		return false;
	}
	void Edited() { configured = true; }
};
