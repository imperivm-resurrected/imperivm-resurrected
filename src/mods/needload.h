// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

// [Mods] LoadNeeded: what the packs of the profile give to the load of one match (see mods/needplan.h for the rule, game/loadneeded.cpp for the caller).
struct NeedReport {
	std::vector<std::string> loaded, left; // pack names, each with its reason in brackets
	unsigned hiddenClasses = 0;
};

// The classes that only the packs the match does not play provide, which the game must not see while it reads its classes (empty when no pack is left out).
// civsOfPack: the indices of the civilizations each mounted pack declares, by lowercase folder. played: the civilization of every seat; mapPack: the folder of the
// pack that has the map of the match, if one does. Changes nothing.
std::set<std::string> ModsNeedPlan(const std::map<std::string, std::vector<int>> &civsOfPack, const std::vector<int> &played, const std::string &mapPack, NeedReport &out);
// Makes the game not see them until ModsNeedEnd.
void ModsNeedHide(const std::set<std::string> &hidden);
// Takes them back. Returns how many of them the game asked for while they were hidden (the ones it listed or opened).
unsigned ModsNeedEnd();
