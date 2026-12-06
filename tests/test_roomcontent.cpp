// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "net/roomcontent.h"

namespace {

RoomContentFacts Facts(const std::string &room, const std::string &own, const std::string &mapMod = "", bool haveMap = false, bool simple = false)
{
	RoomContentFacts f;
	f.roomKey = room;
	f.ownKey = own;
	f.mapModId = mapMod;
	f.haveMapMod = haveMap;
	f.mapSimple = simple;
	return f;
}

void SameKeysAndNoMapModAreTheSame()
{
	CHECK(CompareRoomContent(Facts("685eb718eafca4a3", "685eb718eafca4a3")) == RoomContent::kSame);
}

void DifferentKeysAreOtherGameplay()
{
	CHECK(CompareRoomContent(Facts("685eb718eafca4a3", "1f00aa0000000000")) == RoomContent::kOtherGameplay);
	CHECK(CompareRoomContent(Facts("685eb718eafca4a3", "1f00aa0000000000", "numida", false)) == RoomContent::kOtherGameplay);
}

void AMissingKeyIsNeverTheSame()
{
	CHECK(CompareRoomContent(Facts("", "685eb718eafca4a3")) == RoomContent::kChecking);
	CHECK(CompareRoomContent(Facts("685eb718eafca4a3", "")) == RoomContent::kChecking);
	CHECK(CompareRoomContent(Facts("", "")) == RoomContent::kChecking);
}

void TheMapModMustBeLoaded()
{
	CHECK(CompareRoomContent(Facts("685eb718eafca4a3", "685eb718eafca4a3", "numida", false)) == RoomContent::kOtherMap);
	CHECK(CompareRoomContent(Facts("685eb718eafca4a3", "685eb718eafca4a3", "numida", true)) == RoomContent::kSame);
}

void AMapOnlyPackIsNotNeededToJoin()
{
	CHECK(CompareRoomContent(Facts("685eb718eafca4a3", "685eb718eafca4a3", "numida", false, true)) == RoomContent::kSame);
	CHECK(CompareRoomContent(Facts("685eb718eafca4a3", "1f00aa0000000000", "numida", false, true)) == RoomContent::kOtherGameplay);
	CHECK(CompareRoomContent(Facts("", "685eb718eafca4a3", "numida", false, true)) == RoomContent::kChecking);
}

void AMissingMapModIsKnownBeforeTheKeys()
{
	CHECK(CompareRoomContent(Facts("", "", "numida", false)) == RoomContent::kOtherMap);
	CHECK(CompareRoomContent(Facts("", "685eb718eafca4a3", "numida", true)) == RoomContent::kChecking);
}

void OnlyTheTwoDifferencesDiffer()
{
	CHECK(RoomContentDiffers(RoomContent::kOtherGameplay));
	CHECK(RoomContentDiffers(RoomContent::kOtherMap));
	CHECK(!RoomContentDiffers(RoomContent::kSame));
	CHECK(!RoomContentDiffers(RoomContent::kChecking));
}

void AKeyNotReadyNeverLetsAPlayerIn()
{
	CHECK(RoomContentBlocksEntry(CompareRoomContent(Facts("685eb718eafca4a3", ""))));
	CHECK(RoomContentBlocksEntry(CompareRoomContent(Facts("", "685eb718eafca4a3"))));
	CHECK(RoomContentBlocksEntry(CompareRoomContent(Facts("", ""))));
	CHECK(RoomContentBlocksEntry(RoomContent::kOtherGameplay));
	CHECK(RoomContentBlocksEntry(RoomContent::kOtherMap));
	CHECK(!RoomContentBlocksEntry(CompareRoomContent(Facts("685eb718eafca4a3", "685eb718eafca4a3"))));
}

void TheHashKeyIsTheStartOfTheHash()
{
	const std::string hash = "685eb718eafca4a3f00dbeef0123456789abcdef0123456789abcdef01234567";
	CHECK_EQ(RoomHashKey(hash), "685eb718eafca4a3");
	CHECK_EQ(RoomHashKey(""), "");
	CHECK_EQ(RoomHashKey("abc"), "abc");
}

// The room "key" of a host with civilizations is not the start of its hash, so a joiner that checks the content it
// received before restarting has to compare against the plain hash key.
void TheSyncCheckIgnoresTheCivilizationTable()
{
	const std::string hash = "685eb718eafca4a3f00dbeef0123456789abcdef0123456789abcdef01234567";
	const std::string hostKeyWithCivs = "1f00aa0000000001";
	CHECK(RoomHashKey(hash) != hostKeyWithCivs);
	CHECK(RoomHashMatches(hash, RoomHashKey(hash)));
	CHECK(!RoomHashMatches(hash, "1f00aa0000000000"));
	CHECK(!RoomHashMatches("", "685eb718eafca4a3"));
}

void AnOlderHostPublishesNoHashKey()
{
	CHECK(RoomHashMatches("685eb718eafca4a3f00d", ""));
}

void AGuestFollowsTheRoomsRules()
{
	// Equal keys, or a key not known yet, change nothing.
	CHECK(RoomRulesDecide("aa", "aa", false, 0) == RoomRulesStep::kInSync);
	CHECK(RoomRulesDecide("", "bb", false, 0) == RoomRulesStep::kInSync);
	CHECK(RoomRulesDecide("aa", "", true, 99999) == RoomRulesStep::kInSync);
	// Different keys: try to switch first, whatever the time.
	CHECK(RoomRulesDecide("aa", "bb", false, 0) == RoomRulesStep::kTryAdopt);
	CHECK(RoomRulesDecide("aa", "bb", false, 99999) == RoomRulesStep::kTryAdopt);
	// It was not possible: wait for the host's second update, then leave.
	CHECK(RoomRulesDecide("aa", "bb", true, 0) == RoomRulesStep::kWait);
	CHECK(RoomRulesDecide("aa", "bb", true, kRoomRulesGraceMs - 1) == RoomRulesStep::kWait);
	CHECK(RoomRulesDecide("aa", "bb", true, kRoomRulesGraceMs) == RoomRulesStep::kLeave);
}

// A room of the local network has no lobby data a guest could follow: the host keeps its rules once the room is open.
void ALanRoomKeepsItsRulesetInPlace()
{
	CHECK(!RoomMayChangeRulesInPlace(true));
	CHECK(RoomMayChangeRulesInPlace(false));
}

// The joiner that restarts for a room whose ruleset is a package without layers must put that package in its profile.
void APackageRoomRulesetIsFoundByIdWithoutALayer()
{
	CHECK(RoomRulesetIsPackage("cgwar", "cgwar", ""));
	CHECK(RoomRulesetIsPackage("CGWar", "cgwar", ""));
	CHECK(!RoomRulesetIsPackage("", "cgwar", ""));
	CHECK(!RoomRulesetIsPackage("cgwar", "other", ""));
	CHECK(!RoomRulesetIsPackage("cgwar", "cgwar2", ""));
	// The package that has a ruleset of its own is mounted through its layer.
	CHECK(!RoomRulesetIsPackage("cgwar", "cgwar", "blue"));
}

void TheRulesetRowTextNamesThePackAndTheRuleset()
{
	CHECK(RoomRulesetText({}).empty());
	CHECK(RoomRulesetText({{"Base pack", ""}}).empty());
	CHECK(RoomRulesetText({{"Example", "Arena"}}) == "Example \xC2\xB7 Arena");
	CHECK(RoomRulesetText({{"A", "x"}, {"B", ""}, {"C", "z"}}) == "A \xC2\xB7 x, C \xC2\xB7 z");
}

}

int main()
{
	SameKeysAndNoMapModAreTheSame();
	DifferentKeysAreOtherGameplay();
	AMissingKeyIsNeverTheSame();
	TheMapModMustBeLoaded();
	AMapOnlyPackIsNotNeededToJoin();
	AMissingMapModIsKnownBeforeTheKeys();
	OnlyTheTwoDifferencesDiffer();
	AKeyNotReadyNeverLetsAPlayerIn();
	TheHashKeyIsTheStartOfTheHash();
	TheSyncCheckIgnoresTheCivilizationTable();
	AnOlderHostPublishesNoHashKey();
	AGuestFollowsTheRoomsRules();
	ALanRoomKeepsItsRulesetInPlace();
	APackageRoomRulesetIsFoundByIdWithoutALayer();
	TheRulesetRowTextNamesThePackAndTheRuleset();
	return test::Summary("roomcontent");
}
