// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/mods_campaign.h"

#include <windows.h>

#include <atomic>
#include <cstdlib>
#include <mutex>

#include "core/log.h"
#include "mods/campaignmods.h"
#include "mods/campaignpacks.h"
#include "mods/mods_internal.h"

using namespace mods_impl;

namespace {

// Written before the restart and taken, once, by the start that follows.
const char kSection[] = "Mods", kKeyGame[] = "CampaignSession", kKeySave[] = "ResumeSave", kKeyTab[] = "ResumeTab", kKeyMenu[] = "ResumeMenu";

std::atomic<int> g_session{0};
std::mutex g_resumeLock;
CampaignResume g_resume;

std::string Take(const char *key)
{
	char text[MAX_PATH * 2] = {};
	GetPrivateProfileStringA(kSection, key, "", text, sizeof(text), IniPath().c_str());
	if (text[0]) WritePrivateProfileStringA(kSection, key, nullptr, IniPath().c_str());
	return text;
}

void Put(const char *key, const std::string &value)
{
	WritePrivateProfileStringA(kSection, key, value.empty() ? nullptr : value.c_str(), IniPath().c_str());
}

std::vector<CampaignModEntry> Installed()
{
	std::vector<CampaignModEntry> out;
	for (const ModInfo &m : ModsList()) {
		CampaignModEntry e;
		e.folder = m.folder;
		e.id = m.id;
		e.version = m.version;
		e.gameplay = m.gameplay;
		e.cosmetic = !m.gameplay && m.forbidden.empty();
		e.whole = m.campaign && m.gameplay && m.hasAdventure;
		out.push_back(std::move(e));
	}
	return out;
}

}

int ModsCampaignSession() { return g_session; }

std::string ModsOwnProfileName() { return g_session ? ModsActiveProfileName() : ModsMountedProfile().name; }

int CampaignGameOfMods(const std::vector<std::string> &ids)
{
	for (const std::string &id : ids) {
		if (const int game = CampaignGameOfPack(id)) return game;
	}
	return 0;
}

bool ModsRestartForCampaign(int game, const CampaignResume &resume)
{
	if (game) {
		const CampaignPack *pack = CampaignPackFor(game);
		std::vector<std::string> folders;
		if (!pack || !CampaignProfileFolders(pack->ids, {}, Installed(), folders)) {
			LogI("content", "campaign %d: its content is not whole in the mods folder", game);
			return false;
		}
	}
	Put(kKeyGame, game ? std::to_string(game) : std::string());
	Put(kKeySave, resume.save);
	Put(kKeyTab, resume.tab >= 0 ? std::to_string(resume.tab) : std::string());
	Put(kKeyMenu, resume.menu ? std::to_string(resume.menu) : std::string());
	LogI("content", "restarting with %s", game ? ("the content of campaign " + std::to_string(game) + " only").c_str() : "the player's own content");
	ModsRestartGame();
	return true;
}

CampaignResume ModsTakeResume()
{
	std::lock_guard<std::mutex> lock(g_resumeLock);
	CampaignResume r;
	std::swap(r, g_resume);
	return r;
}

void CampaignDropReplaced()
{
	const std::vector<ModInfo> mods = ModsList();
	for (const ModInfo &whole : mods) {
		if (!whole.campaign || !whole.gameplay || !whole.hasAdventure || !whole.forbidden.empty()) continue;
		for (const ModInfo &old : mods) {
			if (old.campaign != whole.campaign || old.folder == whole.folder || ModsCompareVersions(whole.version, old.version) <= 0) continue;
			LogI("content", "%s %s is replaced by %s %s", old.folder.c_str(), old.version.c_str(), whole.folder.c_str(), whole.version.c_str());
			ModsUninstall(old.folder);
		}
	}
}

bool CampaignSessionProfile(const ModProfile &own, ModProfile &out)
{
	const int game = atoi(Take(kKeyGame).c_str());
	{
		std::lock_guard<std::mutex> lock(g_resumeLock);
		g_resume.save = Take(kKeySave);
		const std::string tab = Take(kKeyTab);
		g_resume.tab = tab.empty() ? -1 : atoi(tab.c_str());
		g_resume.menu = atoi(Take(kKeyMenu).c_str());
	}
	const CampaignPack *pack = CampaignPackFor(game);
	if (!pack) return false;
	std::vector<std::string> folders;
	if (!CampaignProfileFolders(pack->ids, own.mods, Installed(), folders)) {
		LogW("content", "campaign %s: its content is no longer whole, the game starts with the player's own", pack->name.c_str());
		return false;
	}
	out = own;
	out.name = pack->name;
	out.mods = folders;
	g_session = game;
	return true;
}
