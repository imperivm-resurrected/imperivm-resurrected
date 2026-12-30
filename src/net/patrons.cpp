// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>

#include "net/patrons.h"
#include "core/config.h"
#include "core/guard.h"
#include "core/json.h"
#include "core/league.h"
#include "core/log.h"
#include "hooks/dmshim.h"
#include "i18n/tr.h"
#include "mods/downloads.h"
#include "net/leagueclient.h"
#include "net/steamnet.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <thread>

namespace {

const char kLookupUrl[] = "https://api.imperivmresurrected.com/v1/patrons/lookup?ids=";
const char kRollUrl[] = "https://api.imperivmresurrected.com/v1/patrons";
const DWORD kRollKeepMs = 5 * 60 * 1000;
const size_t kMaxPerLookup = 16;
const DWORD kKeepMs = 15 * 60 * 1000;
// After a failed lookup, so a server that is down is not asked every second.
const DWORD kRetryMs = 2 * 60 * 1000, kRetryCapMs = 10 * 60 * 1000;
// A lookup that is sent anyway also takes those this old, so that the players on show are not asked one by one.
const DWORD kAlongMs = kKeepMs / 2;
// After the lookup of a league server other than the official one fails, the honour roll's is asked alone for a while.
const DWORD kPlayersRouteRestMs = 15 * 60 * 1000;

struct Entry {
	PatronInfo info;
	LeagueBadge badge;
	LeagueFrame frame;
	ClanMark clan;
	LeagueQueuesGlory glory;
	bool linked = false;
	DWORD at = 0;
	bool known = false;
};

struct Pending {
	uint64_t room, id;
	std::string name;
};

std::mutex g_mx;
std::map<uint64_t, Entry> g_cache;
std::map<uint64_t, Pending> g_announce;
bool g_busy = false;
DWORD g_failedAt = 0;
int g_fails = 0;
DWORD g_playersRouteFailedAt = 0;
// The player whose marks changed after the last lookup of theirs began, and the one who hides their clan; 0 for none.
uint64_t g_forgotten = 0, g_clanHidden = 0, g_clanTagged = 0;

std::vector<PatronRollEntry> g_roll;
int g_rollState = 0;
bool g_rollBusy = false;
DWORD g_rollAt = 0;

// The account of a profile link by its SteamID, the only kind the league server keeps; 0 for anything else.
uint64_t AccountOfProfile(const std::string &url)
{
	const std::string start = "https://steamcommunity.com/profiles/";
	if (url.compare(0, start.size(), start) != 0) return 0;
	const size_t end = url.find_last_not_of('/') + 1;
	const std::string id = url.substr(start.size(), end > start.size() ? end - start.size() : 0);
	if (id.size() != 17 || id.find_first_not_of("0123456789") != std::string::npos) return 0;
	return _strtoui64(id.c_str(), nullptr, 10);
}

PatronTier TierOfPlace(int place)
{
	if (place == 1) return PatronTier::Gold;
	if (place == 2) return PatronTier::Silver;
	if (place == 3) return PatronTier::Bronze;
	return place <= 10 ? PatronTier::Top10 : PatronTier::Patron;
}

void ReadRoll()
{
	Json j;
	const std::string err = DlHttpGetJson(kRollUrl, j);
	const Json *list = err.empty() ? j.Get("patrons") : nullptr;
	std::vector<PatronRollEntry> roll;
	if (list) {
		for (const Json &p : list->arr) {
			PatronRollEntry e;
			e.place = static_cast<int>(p.GetNumber("place"));
			e.name = p.GetString("name");
			e.hideAmount = p.GetBool("hideAmount");
			e.amount = p.GetNumber("amount");
			e.tier = TierOfPlace(e.place);
			e.steamId = AccountOfProfile(p.GetString("steam"));
			if (e.place > 0 && !e.name.empty()) roll.push_back(e);
		}
	}
	else {
		LogW("patrons", "could not read the honour roll (%s)", err.empty() ? "unexpected answer" : err.c_str());
	}
	std::lock_guard<std::mutex> lock(g_mx);
	g_rollBusy = false;
	g_rollAt = GetTickCount();
	if (list) {
		g_roll = roll;
		g_rollState = 1;
	}
	else if (g_rollState == 0) {
		g_rollState = -1;
	}
}

// The league server's lookup: patrons and badges. False when it can't be used.
bool LookupPlayers(const std::string &list, std::map<uint64_t, LeagueLookupEntry> &out)
{
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (g_playersRouteFailedAt && GetTickCount() - g_playersRouteFailedAt < kPlayersRouteRestMs) return false;
	}
	Json j;
	std::string err = LeagueGetJson("/v1/players/lookup?ids=" + list, j);
	if (err.empty() && !LeagueParsePlayersLookup(j, out)) err = "unexpected answer";
	if (err.empty()) return true;
	LogI("patrons", "the league's players lookup failed (%s)", err.c_str());
	if (LeagueUrlIsDefault(LeagueBaseUrl(GetConfig().leagueUrl))) return false;
	std::lock_guard<std::mutex> lock(g_mx);
	g_playersRouteFailedAt = GetTickCount();
	return false;
}

// The honour roll's own lookup, without badges.
bool LookupPatrons(const std::string &list, std::map<uint64_t, LeagueLookupEntry> &out)
{
	Json j;
	const std::string err = DlHttpGetJson(kLookupUrl + list, j);
	const Json *found = err.empty() ? j.Get("patrons") : nullptr;
	if (!found || found->type != Json::Object) {
		LogW("patrons", "could not look up players (%s)", err.empty() ? "unexpected answer" : err.c_str());
		return false;
	}
	for (const auto &kv : found->obj) {
		const uint64_t id = _strtoui64(kv.first.c_str(), nullptr, 10);
		if (!id) continue;
		LeagueLookupEntry &e = out[id];
		e.patronTier = kv.second.GetString("tier");
		e.patronPlace = static_cast<int>(kv.second.GetNumber("place"));
	}
	return true;
}

void Lookup(std::vector<uint64_t> ids, bool fresh)
{
	std::string list;
	for (size_t i = 0; i < ids.size(); i++) list += (i ? "," : "") + std::to_string(ids[i]);
	// The server keeps each answer a minute by its address.
	if (fresh) list += "&at=" + std::to_string(GetTickCount());
	std::map<uint64_t, LeagueLookupEntry> found;
	const bool badges = LookupPlayers(list, found);
	// The official league server is also the honour roll's: when it fails, asking it the other way only adds to its load.
	const bool official = LeagueUrlIsDefault(LeagueBaseUrl(GetConfig().leagueUrl));
	const bool ok = badges || (!official && LookupPatrons(list, found));
	// A league server other than the official one (the test server) has no honour roll: the laurels come from the official one.
	if (badges && !official) {
		std::map<uint64_t, LeagueLookupEntry> roll;
		if (LookupPatrons(list, roll)) {
			for (const auto &kv : roll) {
				found[kv.first].patronTier = kv.second.patronTier;
				found[kv.first].patronPlace = kv.second.patronPlace;
			}
		}
	}

	std::vector<Pending> notices;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		g_busy = false;
		if (!ok) {
			g_failedAt = GetTickCount();
			g_fails++;
			for (uint64_t id : ids) g_announce.erase(id);
			return;
		}
		g_fails = 0;
		const DWORD now = GetTickCount();
		for (uint64_t id : ids) {
			Entry &e = g_cache[id];
			const LeagueBadge badge = e.badge;
			const LeagueFrame frame = e.frame;
			const ClanMark clan = e.clan;
			const LeagueQueuesGlory glory = e.glory;
			const bool linked = e.linked;
			e = Entry();
			e.at = now;
			e.known = id != g_forgotten;
			e.badge = badges ? LeagueBadge() : badge;
			e.frame = badges ? LeagueFrame() : frame;
			e.clan = badges ? ClanMark() : clan;
			e.glory = badges ? LeagueQueuesGlory() : glory;
			e.linked = !badges && linked;
			auto p = found.find(id);
			if (p != found.end()) {
				e.info.place = p->second.patronPlace;
				e.info.tier = PatronTierFrom(p->second.patronTier);
				if (badges) {
					e.badge = p->second.badge;
					e.frame = p->second.frame;
					e.clan = p->second.clan;
					e.glory = p->second.glory;
					e.linked = p->second.linked;
				}
			}
			auto a = g_announce.find(id);
			if (a == g_announce.end()) continue;
			if (e.info.tier != PatronTier::None) notices.push_back(a->second);
			g_announce.erase(a);
		}
	}
	// Outside g_mx: the room lock is taken after it in UpdateRoom, never before.
	for (const Pending &n : notices) SteamAddPatronJoined(n.room, n.id, n.name);
	if (!notices.empty()) UiSoundPlay(3);
}

}

PatronTier PatronTierFrom(const std::string &name)
{
	if (name == "gold") return PatronTier::Gold;
	if (name == "silver") return PatronTier::Silver;
	if (name == "bronze") return PatronTier::Bronze;
	if (name == "top10") return PatronTier::Top10;
	if (name == "patron") return PatronTier::Patron;
	if (name == "dev") return PatronTier::Dev;
	return PatronTier::None;
}

PatronInfo PatronOf(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	auto it = g_cache.find(id);
	return it == g_cache.end() ? PatronInfo() : it->second.info;
}

LeagueBadge PlayerBadgeOf(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	auto it = g_cache.find(id);
	return it == g_cache.end() ? LeagueBadge() : it->second.badge;
}

LeagueFrame PlayerFrameOf(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	auto it = g_cache.find(id);
	return it == g_cache.end() ? LeagueFrame() : it->second.frame;
}

ClanMark PlayerClanOf(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	const auto it = g_cache.find(id);
	return it == g_cache.end() ? ClanMark() : it->second.clan;
}

LeagueQueuesGlory PlayerGloryOf(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	const auto it = g_cache.find(id);
	return it == g_cache.end() ? LeagueQueuesGlory() : it->second.glory;
}

void PlayerClanSet(uint64_t id, const ClanMark &clan)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (!id) return;
	ClanMark &own = g_cache[id].clan;
	own = id == g_clanHidden ? ClanMark() : clan;
	own.showTag = id == g_clanTagged;
}

void PlayerClanLook(uint64_t id, bool hide, bool tag)
{
	std::lock_guard<std::mutex> lock(g_mx);
	g_clanHidden = hide ? id : 0;
	g_clanTagged = tag ? id : 0;
	const auto it = g_cache.find(id);
	if (it == g_cache.end()) return;
	if (hide) it->second.clan = ClanMark();
	it->second.clan.showTag = tag;
}

bool PlayerLinkedOf(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	const auto it = g_cache.find(id);
	return it != g_cache.end() && it->second.linked;
}

void PatronsWatch(const std::vector<uint64_t> &ids)
{
	std::vector<uint64_t> wanted;
	bool fresh = false;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		const DWORD now = GetTickCount();
		// Two minutes after a failure, then four, then eight: a server that is down is asked less and less.
		const DWORD rest = std::min<DWORD>(kRetryCapMs, kRetryMs << std::min<int>(3, std::max<int>(1, g_fails) - 1));
		if (g_busy || (g_failedAt && now - g_failedAt < rest)) return;
		const auto take = [&](uint64_t id) {
			if (wanted.size() < kMaxPerLookup && std::find(wanted.begin(), wanted.end(), id) == wanted.end()) wanted.push_back(id);
		};
		for (uint64_t id : ids) {
			auto it = g_cache.find(id);
			if (id && (it == g_cache.end() || !it->second.known || now - it->second.at > kKeepMs)) take(id);
		}
		if (wanted.empty()) return;
		for (uint64_t id : ids) {
			const auto it = g_cache.find(id);
			if (id && it != g_cache.end() && now - it->second.at > kAlongMs) take(id);
		}
		// In order, so that those who see the same players ask the same address, which the server keeps a minute.
		std::sort(wanted.begin(), wanted.end());
		g_busy = true;
		g_failedAt = 0;
		fresh = g_forgotten && std::find(wanted.begin(), wanted.end(), g_forgotten) != wanted.end();
		if (fresh) g_forgotten = 0;
	}
	SafeThread(Lookup, wanted, fresh).detach();
}

void PatronsForget(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	const auto it = g_cache.find(id);
	if (it != g_cache.end()) it->second.known = false;
	g_forgotten = id;
}

void PatronsRollRefresh()
{
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (g_rollBusy || (g_rollAt && GetTickCount() - g_rollAt < kRollKeepMs)) return;
		g_rollBusy = true;
	}
	SafeThread(ReadRoll).detach();
}

std::vector<PatronRollEntry> PatronsRoll(int &state)
{
	std::lock_guard<std::mutex> lock(g_mx);
	state = g_rollState;
	return g_roll;
}

void PatronsAnnounceLater(uint64_t room, uint64_t id, const std::string &name)
{
	std::lock_guard<std::mutex> lock(g_mx);
	g_announce[id] = {room, id, name};
}

std::string PatronJoinedNotice(const std::string &name, PatronTier tier)
{
	if (tier == PatronTier::Dev) return TrFmt("%s, developer of Imperivm Resurrected, has joined.", {name});
	return TrFmt("%s supports Imperivm Resurrected. Thank you!", {name});
}
