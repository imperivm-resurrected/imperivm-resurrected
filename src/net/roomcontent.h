// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <utility>
#include <vector>

enum class RoomContent { kSame, kChecking, kOtherGameplay, kOtherMap };

struct RoomContentFacts {
	std::string roomKey;
	std::string ownKey;
	std::string mapModId;
	bool haveMapMod = false;
	bool mapSimple = false;
};

RoomContent CompareRoomContent(const RoomContentFacts &facts);

// The room "key" also covers the civilization table, which a joiner only knows once it has restarted into the host's profile.
// Before restarting it can only check the plain gameplay hash, which the host publishes next to it as "hkey".
std::string RoomHashKey(const std::string &gameplayHash);
bool RoomHashMatches(const std::string &gameplayHash, const std::string &hostHashKey);
bool RoomContentDiffers(RoomContent content);
// Whether a player may go into the room: only with both keys known and equal. A key not ready yet (empty) is never taken for the game
// without mods: the two computers could be playing different content.
bool RoomContentBlocksEntry(RoomContent content);

// What a guest in an open room does about the room's key (see mpui_room.cpp RoomFollowRules): nothing while the keys are equal or one is not
// known yet; try to switch its own rules to the room's when they differ; if that was not possible, wait (the host's mods line and key reach
// it as two updates) and leave the room if the difference lasts.
enum class RoomRulesStep { kInSync, kTryAdopt, kWait, kLeave };
const unsigned kRoomRulesGraceMs = 4000;
RoomRulesStep RoomRulesDecide(const std::string &roomKey, const std::string &ownKey, bool adoptFailed, unsigned differentForMs);

// Whether the host of an open room may change its ruleset in place. A room of the local network has no lobby data: its guests read the host's key
// from a beacon only while they choose a room, never again, so a change would leave them playing the old rules (RoomFollowRules cannot see it).
bool RoomMayChangeRulesInPlace(bool lanRoom);

// Whether a room's package is the room's ruleset although it has no ruleset of its own (the "@package" line of the mods list: a root with files that
// replace the game's). A joiner that restarts for the room must put that package in the profile it builds as the ruleset, or its hash lacks the mark
// the host's has (mods/profilehash.cpp) and the check before the restart refuses a room it could play.
bool RoomRulesetIsPackage(const std::string &rulesetPackage, const std::string &modId, const std::string &layer);

// What the Ruleset row shows a guest: "pack \xC2\xB7 ruleset" for each package of the room that has a ruleset (the pairs are the pack name and
// the ruleset name), joined with commas. Empty when the room has none, which the row shows as the game's own rules.
std::string RoomRulesetText(const std::vector<std::pair<std::string, std::string>> &packRulesets);
