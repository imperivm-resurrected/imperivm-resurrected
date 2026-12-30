// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <algorithm>
#include <string>
#include <vector>

#include "game/civroom.h"

namespace {

const int kRepublicanRome = 1;
const int kGaul = 0;

std::vector<int> Range(int n)
{
	std::vector<int> v;
	for (int i = 0; i < n; i++) v.push_back(i);
	return v;
}

void WithoutModCivs()
{
	CHECK(CivRoomOrder({}, 9) == Range(9));
	CHECK(CivRoomOrder({{kGaul, false}}, 9) == Range(9));
	CHECK_EQ(CivRoomReplacement({}, 0, 9), -1);
}

void ModCivsGoLast()
{
	const std::vector<RoomCiv> civs = {{kGaul, false}, {kRepublicanRome, false}};
	const std::vector<int> expected = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11};
	CHECK(CivRoomOrder(civs, 12) == expected);
	CHECK_EQ(CivRoomReplacement(civs, 0, 12), -1);
}

void ReplacedBaseGivesItsPlace()
{
	const std::vector<RoomCiv> civs = {{kGaul, false}, {kRepublicanRome, true}, {kRepublicanRome, true}, {kRepublicanRome, true}};
	const std::vector<int> expected = {11, 12, 13, 1, 2, 3, 4, 5, 6, 7, 8, 10};
	CHECK(CivRoomOrder(civs, 14) == expected);
	CHECK_EQ(CivRoomReplacement(civs, 0, 14), 11);
	CHECK_EQ(CivRoomReplacement(civs, 1, 14), -1);
	CHECK_EQ(CivRoomReplacement(civs, 8, 14), -1);
	CHECK_EQ(CivRoomReplacement(civs, 11, 14), -1);
	CHECK_EQ(CivRoomReplacement(civs, -1, 14), -1);
}

void GaulReplacedInTheMiddle()
{
	const std::vector<RoomCiv> civs = {{kGaul, true}};
	const std::vector<int> expected = {0, 1, 10, 3, 4, 5, 6, 7, 8};
	CHECK(CivRoomOrder(civs, 11) == expected);
	CHECK_EQ(CivRoomReplacement(civs, 2, 11), 10);
}

void ComboWithoutTheModItems()
{
	const std::vector<RoomCiv> civs = {{kRepublicanRome, true}};
	CHECK(CivRoomOrder(civs, 9) == Range(9));
	CHECK_EQ(CivRoomReplacement(civs, 0, 9), -1);
}

void RoomSetsHideCivs()
{
	const std::vector<RoomCiv> civs = {{kGaul, false, false}, {kRepublicanRome, true, true}, {kRepublicanRome, true, false}};
	const std::vector<int> expected = {11, 1, 2, 3, 4, 5, 6, 7, 8};
	CHECK(CivRoomOrder(civs, 13) == expected);
	CHECK_EQ(CivRoomReplacement(civs, 0, 13), 11);
}

void WithoutTheGame()
{
	const std::vector<RoomCiv> civs = {{kGaul, false}, {kRepublicanRome, true}};
	const std::vector<int> expected = {11, 8, 10};
	CHECK(CivRoomOrder(civs, 12, false) == expected);
	CHECK(CivRoomOrder({{kGaul, false}}, 11, false) == std::vector<int>({8, 10}));
	const std::vector<RoomCiv> none = {{kGaul, false, false}};
	CHECK(CivRoomOrder(none, 11, false) == Range(9));
}

RandomCiv Random(int index, int base, bool replaces, bool allowed = true)
{
	RandomCiv c;
	c.index = index;
	c.base = base;
	c.replacesBase = replaces;
	c.allowed = allowed;
	return c;
}

void RandomGroups()
{
	const std::vector<RandomCiv> civs = {Random(10, kGaul, false), Random(11, kRepublicanRome, true), Random(12, kRepublicanRome, true, false)};
	const std::vector<std::vector<int>> all = CivRandomGroups(civs, false, true);
	CHECK_EQ(all.size(), static_cast<size_t>(9));
	CHECK(all[1] == std::vector<int>({11}));
	CHECK(all[0] == std::vector<int>({0}));
	CHECK(all[8] == std::vector<int>({10}));
	const std::vector<std::vector<int>> onlyMods = CivRandomGroups(civs, false, false);
	CHECK_EQ(onlyMods.size(), static_cast<size_t>(2));
	CHECK(CivRandomGroups({Random(10, kGaul, false, false)}, false, false).empty());
	CHECK(CivRandomGroups(civs, true, false).empty());
}

void RaceAllowed()
{
	// The game and a pack that replaces Republican Rome (11) and one that adds a civilization (10); the pack of 12 is off.
	const std::vector<RandomCiv> civs = {Random(10, kGaul, false), Random(11, kRepublicanRome, true), Random(12, kRepublicanRome, true, false)};
	CHECK(CivRaceAllowed(civs, true, kRepublicanRome));
	CHECK(CivRaceAllowed(civs, true, 8));
	CHECK(CivRaceAllowed(civs, true, 11));
	CHECK(!CivRaceAllowed(civs, true, 12));
	// Without the game: a base race stays only if an allowed civilization replaces it; Random is always there.
	CHECK(CivRaceAllowed(civs, false, kRepublicanRome));
	CHECK(!CivRaceAllowed(civs, false, kGaul));
	CHECK(CivRaceAllowed(civs, false, 8));
	CHECK(CivRaceAllowed(civs, false, 10));
	// A civilization the room does not know is not held back.
	CHECK(CivRaceAllowed(civs, false, 40));
}

// Mods: group 1 adds Gaul (10) and replaces Republican Rome (11, 12); group 2 adds one (13) and has the AI-less ones; 3 is off.
std::vector<RoomCiv> Mods()
{
	return {{kGaul, false, true, 1}, {kRepublicanRome, true, true, 1}, {kRepublicanRome, true, true, 1}, {kGaul, false, true, 2}, {kGaul, false, false, 3}};
}

void ItemsOfTheMods()
{
	const int n = 5, groups = 4;
	CHECK_EQ(CivRoomRandomItem(n, 0), 15);
	CHECK_EQ(CivRoomRandomItem(n, 3), 18);
	// The random items are past every civilization item, and not the game's Random (8) or the separator (9).
	CHECK_EQ(CivRoomGroupOfRandomItem(15, n, groups), 0);
	CHECK_EQ(CivRoomGroupOfRandomItem(18, n, groups), 3);
	CHECK_EQ(CivRoomGroupOfRandomItem(19, n, groups), -1);
	CHECK_EQ(CivRoomGroupOfRandomItem(14, n, groups), -1);
	CHECK_EQ(CivRoomGroupOfRandomItem(8, n, groups), -1);
	CHECK_EQ(CivRoomGroupOfRandomItem(9, n, groups), -1);
	const std::vector<RoomCiv> civs = Mods();
	CHECK_EQ(CivRoomItemGroup(civs, 3, groups), kCivGroupGame);
	CHECK_EQ(CivRoomItemGroup(civs, 8, groups), -1);
	CHECK_EQ(CivRoomItemGroup(civs, 9, groups), -1);
	CHECK_EQ(CivRoomItemGroup(civs, 10, groups), 1);
	CHECK_EQ(CivRoomItemGroup(civs, 13, groups), 2);
	CHECK_EQ(CivRoomItemGroup(civs, 16, groups), 1);
	CHECK_EQ(CivRoomItemGroup(civs, 40, groups), -1);
	// With the items of the mods in the dropdown the room's list still shows none of them.
	const std::vector<int> shown = CivRoomOrder(civs, 10 + n + groups);
	CHECK(std::find_if(shown.begin(), shown.end(), [](int i) { return i >= 15; }) == shown.end());
}

void GroupsOfTheRoom()
{
	std::vector<RoomCiv> civs = Mods();
	CHECK(CivRoomGroups(civs, true) == std::vector<int>({0, 1, 2}));
	// Republican Rome is replaced by group 1: the game still has the others.
	CHECK(CivRoomGroupItems(civs, true, kCivGroupGame) == std::vector<int>({1, 2, 3, 4, 5, 6, 7}));
	CHECK(CivRoomGroupItems(civs, true, 1) == std::vector<int>({11, 12, 10}));
	CHECK(CivRoomGroupItems(civs, true, 2) == std::vector<int>({13}));
	CHECK(CivRoomGroupItems(civs, true, 3).empty());
	// Without the game's set only the packs are left, and the one that is off still has nothing.
	CHECK(CivRoomGroups(civs, false) == std::vector<int>({1, 2}));
	civs[3].allowed = false;
	CHECK(CivRoomGroups(civs, false) == std::vector<int>({1}));
	// The game's set on, nothing else on: the game is the only one, and there is nothing to choose (the caller hides the column).
	civs[0].allowed = civs[1].allowed = civs[2].allowed = false;
	CHECK(CivRoomGroups(civs, true) == std::vector<int>({0}));
}

void ShortNames()
{
	CHECK(CivShortNames({"Egypt (Asvr)", "Gaul (Asvr)"}) == std::vector<std::string>({"Egypt", "Gaul"}));
	// A name without the suffix, a different suffix or a clash keeps the whole list as it is.
	CHECK(CivShortNames({"Egypt (Asvr)", "Gaul"}) == std::vector<std::string>({"Egypt (Asvr)", "Gaul"}));
	CHECK(CivShortNames({"Rome (Republic)", "Rome (Empire)"}) == std::vector<std::string>({"Rome (Republic)", "Rome (Empire)"}));
	CHECK(CivShortNames({"Rome (Asvr)", "Rome (Asvr)"}) == std::vector<std::string>({"Rome (Asvr)", "Rome (Asvr)"}));
	CHECK(CivShortNames({"(Asvr)"}) == std::vector<std::string>({"(Asvr)"}));
	CHECK(CivShortNames({}).empty());
}

RandomCiv InGroup(int index, int base, bool replaces, int group, bool ai = true, bool random = true, bool allowed = true)
{
	RandomCiv c = Random(index, base, replaces, allowed);
	c.group = group;
	c.ai = ai;
	c.random = random;
	return c;
}

void RandomWithinAMod()
{
	const std::vector<RandomCiv> civs = {InGroup(10, kGaul, false, 1), InGroup(11, kRepublicanRome, true, 1, false), InGroup(12, 2, false, 2),
		InGroup(13, 3, false, 2, true, false), InGroup(14, 4, false, 3, true, true, false)};
	CHECK(CivRandomPoolIn(civs, false, true, 1) == std::vector<int>({10, 11}));
	// The AI draws only the civilizations that can be played by it; one that opts out of Random is never drawn.
	CHECK(CivRandomPoolIn(civs, true, true, 1) == std::vector<int>({10}));
	CHECK(CivRandomPoolIn(civs, false, true, 2) == std::vector<int>({12}));
	// A mod the room has off has nothing to draw; the caller draws from all.
	CHECK(CivRandomPoolIn(civs, false, true, 3).empty());
	// The game's: its eight, minus Republican Rome, which a civilization of the room replaces. Off with its set.
	CHECK(CivRandomPoolIn(civs, false, true, kCivGroupGame) == std::vector<int>({0, 2, 3, 4, 5, 6, 7}));
	CHECK(CivRandomPoolIn(civs, false, false, kCivGroupGame).empty());
	// A pack that adds a civilization to the pool of Any does not change that pool.
	CHECK_EQ(CivRandomGroups(civs, false, true).size(), static_cast<size_t>(8 + 2));
}

void RandomWithinAModIsAllowedWhileItHasCivs()
{
	const std::vector<RandomCiv> civs = {InGroup(10, kGaul, false, 1), InGroup(12, 2, false, 2, true, true, false)};
	CHECK(CivRaceAllowed(civs, true, kRandomInGroupRace + 1));
	CHECK(!CivRaceAllowed(civs, true, kRandomInGroupRace + 2));
	CHECK(CivRaceAllowed(civs, true, kRandomInGroupRace + kCivGroupGame));
	CHECK(!CivRaceAllowed(civs, false, kRandomInGroupRace + kCivGroupGame));
	// A slot on "Random within a mod" that the room stops listing goes back to Random; the others stay.
	const std::vector<int> races = {kRandomInGroupRace + 1, kRandomInGroupRace + 2, 8, kGaul, -1};
	CHECK(CivSlotsToReset(races, civs, true) == std::vector<int>({1}));
	CHECK(CivSlotsToReset(races, civs, false) == std::vector<int>({1, 3}));
}

void FirstResetOfANewRoomIsSilent()
{
	CivResetGate gate;
	// Nobody seated yet: nothing to look at, the room is still new.
	CHECK(!gate.Look(0));
	// The first look with nations (the host's own slot): silent.
	CHECK(!gate.Look(1));
	// Every later look is told (an AI added, a guest who joins, Start).
	CHECK(gate.Look(1));
	CHECK(gate.Look(3));
	// A room whose sets the host edits before anything was seated tells the next reset.
	CivResetGate edited;
	edited.Edited();
	CHECK(edited.Look(0));
	CHECK(edited.Look(2));
	// A new room starts over.
	gate = CivResetGate();
	CHECK(!gate.Look(2));
}

void SlotsGoBackToRandom()
{
	const std::vector<RandomCiv> civs = {Random(10, kGaul, false), Random(11, kRepublicanRome, true), Random(12, kRepublicanRome, true, false)};
	// Slots: Gaul, nobody, Random, the pack civilization that is off, the one that is on, Republican Rome (replaced by 11).
	const std::vector<int> races = {kGaul, -1, 8, 12, 10, kRepublicanRome};
	CHECK(CivSlotsToReset(races, civs, true) == std::vector<int>({3}));
	// The game's set goes off: Gaul is no longer offered, Republican Rome still is (11 replaces it), and the empty slot is left alone.
	CHECK(CivSlotsToReset(races, civs, false) == std::vector<int>({0, 3}));
	// Every set on: nobody changes. Nobody seated: nothing to do.
	const std::vector<RandomCiv> all = {Random(10, kGaul, false), Random(12, kRepublicanRome, true)};
	CHECK(CivSlotsToReset(races, all, true).empty());
	CHECK(CivSlotsToReset({}, civs, false).empty());
	CHECK(CivSlotsToReset({-1, -1}, civs, false).empty());
}

}

int main()
{
	WithoutModCivs();
	ModCivsGoLast();
	ReplacedBaseGivesItsPlace();
	GaulReplacedInTheMiddle();
	ComboWithoutTheModItems();
	RoomSetsHideCivs();
	WithoutTheGame();
	RandomGroups();
	RaceAllowed();
	ItemsOfTheMods();
	GroupsOfTheRoom();
	ShortNames();
	RandomWithinAMod();
	RandomWithinAModIsAllowedWhileItHasCivs();
	SlotsGoBackToRandom();
	FirstResetOfANewRoomIsSilent();
	return test::Summary("civroom");
}
