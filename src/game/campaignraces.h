// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// What the AI's scripts get from UType, UTech and UTrainCmd for a race and a kind of unit (0 to 5) in Imperivm I (Imperivm.exe 007428e8)
// and Imperivm II (Imperivm II.exe 00779fd8): the same in both. Great Battles of Rome renamed the Romans' and one of the Gauls'; Carthage
// and Iberia, only in Imperivm II, are as it has them.
inline constexpr int kCampaignUnitKinds = 6;
inline constexpr int kCampaignOwnRaces = 2;	// 0 the Gauls, 1 Rome: gbr.exe's first two too.

inline constexpr const char *kCampaignUnitClasses[kCampaignOwnRaces][kCampaignUnitKinds] = {
	{"GSwordsman", "GArcher", "GAxeman", "GSpearman", "GHorseman", "GWFighter"},
	{"RHastatus", "RArcher", "RGladiator", "RPrinciple", "RScout", "RPraetorian"},
};
inline constexpr const char *kCampaignUnitTechs[kCampaignOwnRaces][kCampaignUnitKinds] = {
	{"", "", "Gaul Axeman", "Gaul Spearman", "Gaul Horseman", "Gaul Woman Warrior"},
	{"", "Roman Archers", "Roman Gladiator", "Roman Principle", "Roman Horseman", "Roman Pretorian"},
};
inline constexpr const char *kCampaignTrainCommands[kCampaignOwnRaces][kCampaignUnitKinds] = {
	{"trainGSwordsman", "trainGArcher", "trainGAxeman", "trainGSpearman", "trainGHorseman", "trainGWFighter"},
	{"trainRSwordsman", "trainRArcher", "trainRGladiator", "trainRSpearman", "trainRHorseman", "trainRPretorian"},
};
// The Gauls' arena unit; Rome's Liberati are in gbr.exe's tables under its Imperial Rome.
inline constexpr const char *kCampaignGaulArenaClass = "GVikingLord", *kCampaignGaulArenaCommand = "Hire Viking Lord";
