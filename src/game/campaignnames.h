// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstring>
#include <string>

// The classes of the Imperivm I and II campaigns are copies of the older games' ones: "I1Catapult" is Imperivm I's Catapult.
inline constexpr int kCampaignGames = 3;
inline constexpr size_t kCampaignPrefix = 2;

// The game a class comes from, 1 or 2; 0 for Great Battles of Rome's own.
inline int CampaignGameOfName(const char *id)
{
	if (!id || id[0] != 'I' || id[1] < '1' || id[1] >= '0' + kCampaignGames || id[2] < 'A' || id[2] > 'Z') return 0;
	return id[1] - '0';
}

// "I1Catapult" stands for "Catapult" wherever the engine names that class.
inline bool CampaignStandsFor(const char *id, const char *original)
{
	return original && CampaignGameOfName(id) && strcmp(id + kCampaignPrefix, original) == 0;
}

inline std::string CampaignCopyName(int game, const std::string &original) { return "I" + std::to_string(game) + original; }

// The copy whose units the engine's AI means by `original`; the older games' Teutons have other ids. Empty for a campaign's own class.
inline std::string CampaignUnitCopy(int game, const char *original)
{
	if (!original || CampaignGameOfName(original)) return std::string();
	if (strcmp(original, "TTeutonArcher") == 0) original = "TeutonArcher";
	if (strcmp(original, "TTeutonRider") == 0) original = "TeutonWolf";
	return CampaignCopyName(game, original);
}

// The name of a campaign's own version of one of the game's AI helpers; empty when the name is already a campaign's.
inline std::string CampaignHelperName(int game, const std::string &name)
{
	if (game <= 0 || name.empty()) return std::string();
	if (name.size() > 3 && name[0] == 'i' && name[1] >= '1' && name[1] < '0' + kCampaignGames && name[2] == ' ') return std::string();
	return "i" + std::to_string(game) + " " + name;
}
