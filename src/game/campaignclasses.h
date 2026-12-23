// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

// The engine names some classes itself ("Catapult", "TTent", "FakeTower"...). In a campaign of Imperivm I or II the classes in play
// are that game's copies of them, and each copy has to count, and be built, as the class it stands for.
void InstallCampaignClasses(bool knownExe);

// Whether a script class, or one it descends from, is a campaign's copy of `original` (a class, or its name).
bool CampaignKindOf(const void *cls, const void *original);
bool CampaignKindOfName(const void *cls, const char *original);
// The name the units of one of the game's classes have in the campaign being played ("I2RHastatus"); empty when there is none.
std::string CampaignUnitName(const char *original);

// Nobody attacks a fish.
bool CampaignNeverTarget(const void *target);

// The copy of the class `name` to use while the engine builds something for an object of a campaign; null outside of that.
void *CampaignScopedClass(const char *name);

// An order about to be given to the objects of a list. Imperivm I's soldiers leave their hero for one of their own: this does it for the
// orders that a script gives to the whole group.
void CampaignGroupOrder(const char *list, const void *command);

// The siege machine of the campaign being played in place of `machine`, the one of the race in Great Battles of Rome.
void *CampaignSiegeMachine(void *machine);
