// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "mods/mods.h"

// The content of the Imperivm I and II campaigns (game 1 and 2) is in no profile: the game restarts with it, beside the player's
// cosmetic packs, to play one of them, and the next start has the player's own profile again.

// The campaign whose content is mounted, or 0.
int ModsCampaignSession();

// The profile to play online with: the mounted one, or the player's own (after a restart) while a campaign is.
std::string ModsOwnProfileName();

// What the main menu goes on with after the restart: the save it loads, the tab of the adventures screen or the button it presses.
struct CampaignResume {
	std::string save;
	int tab = -1, menu = 0;
	bool Empty() const { return save.empty() && tab < 0 && !menu; }
};

// Restarts the game for a campaign, or for the player's own content with game 0. False, with the game still running, when the
// campaign is not whole in the mods folder.
bool ModsRestartForCampaign(int game, const CampaignResume &resume);
CampaignResume ModsTakeResume();

// The campaign of a save or of any list of content packs, by their ids; 0 for none.
int CampaignGameOfMods(const std::vector<std::string> &ids);

// Before anything is mounted: uninstalls the packs of a campaign that a newer one, with the whole campaign, replaces.
void CampaignDropReplaced();

// When the content is mounted: whether this start is for a campaign, and its profile.
bool CampaignSessionProfile(const ModProfile &own, ModProfile &out);
