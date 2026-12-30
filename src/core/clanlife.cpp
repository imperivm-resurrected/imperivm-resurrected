// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/clanlife.h"

#include <algorithm>

#include "core/clanwar.h"
#include "core/leaguemaps.h"
#include "i18n/tr.h"

namespace {

struct ErrandKind {
	const char *id, *text, *art;
};
const ErrandKind kErrands[] = {
	{"play", "Play %s league or cup games", "play"},
	{"days", "Play on %s different days", "days"},
	{"win", "Win %s league or cup games", "win"},
	{"together", "Play %s games with someone of the clan", "together"},
	{"battle", "Fight %s battles against other clans", "battle"},
	{"battle_win", "Win %s battles against other clans", "victory"},
	{"duo_play", "Play %s league or cup games of 2 vs 2", "defence"},
	{"weekend", "Play %s league or cup games at the weekend", "arena"},
	{"civs", "Play with %s different civilizations", "officer"},
	{"civ", "Play %s league or cup games with %s", ""},
	{"win_civs", "Win with %s different civilizations", "medal"},
	{"duo_win", "Win %s games of 2 vs 2 with someone of the clan", "streak"},
	{"civ_win", "Win %s league or cup games with %s", ""},
	{"captures", "Take %s settlements in league or cup games", "townhall"},
	{"rivals", "Fight battles against %s different clans", "campaign"},
	{"big_win", "Win %s battles of 3 vs 3 or larger", "cup"},
	{"battle_captures", "Take %s settlements in battles against other clans", "assault"},
};

const char *const kFrames[kClanFrames] = {"none", "bronze", "silver", "gold", "iron", "purple", "conqueror", "eagle"};

const ClanPrize kPrizes[kClanPrizes] = {
	{ClanLook::Frame, "none", "Your emblem"},
	{ClanLook::Backdrop, "hispania", "Hispania landscape"},
	{ClanLook::Frame, "bronze", "Bronze frame"},
	{ClanLook::Ink, "bronze", "Name in bronze"},
	{ClanLook::Backdrop, "britannia", "Britannia landscape"},
	{ClanLook::Frame, "silver", "Silver frame"},
	{ClanLook::Ink, "silver", "Name in silver"},
	{ClanLook::Metal, "silver", "Silver symbols"},
	{ClanLook::Frame, "gold", "Gold frame"},
	{ClanLook::Backdrop, "egypt", "Egypt landscape"},
	{ClanLook::Ink, "gold", "Name in gold"},
	{ClanLook::Metal, "gold", "Gold symbols"},
	{ClanLook::Frame, "iron", "Iron frame"},
	{ClanLook::Backdrop, "germania", "Germania landscape"},
	{ClanLook::Ink, "ruby", "Name in ruby"},
	{ClanLook::Backdrop, "carthage", "Carthage landscape"},
	{ClanLook::Frame, "purple", "Purple frame"},
	{ClanLook::Ink, "purple", "Name in purple"},
	{ClanLook::Metal, "purple", "Purple symbols"},
	{ClanLook::Frame, "eagle", "Frame of the eagle"},
};

std::string Join(const std::string &a, const std::string &b) { return a.empty() ? b : b.empty() ? a : a + "  \xC2\xB7  " + b; }

std::string Score(const ClanEvent &e) { return std::to_string(e.wins) + "\xE2\x80\x93" + std::to_string(e.losses); }

std::string Size(int size) { return size >= 2 && size <= 4 ? Tr(size == 4 ? "4 vs 4" : size == 3 ? "3 vs 3" : "2 vs 2") : std::string(); }

// How a province changed hands, when it was not by fighting.
std::string How(const ClanEvent &e, bool theirs)
{
	if (e.how == "unanswered") return Tr(theirs ? "They did not answer" : "The clan did not answer");
	if (e.how == "ceded") return Tr("Without a fight");
	if (e.how == "absent") return Tr(theirs ? "They did not come" : "The clan did not come");
	return Score(e);
}

}

void ReadClanErrands(const Json *j, ClanErrands &out)
{
	out = ClanErrands();
	if (!j || j->type != Json::Object) return;
	out.endsAt = j->GetInt64("endsAt");
	out.xp = std::max(0, j->GetInt("xp"));
	const Json *list = j->Get("list");
	if (!list || list->type != Json::Array) return;
	for (const Json &v : list->arr) {
		if (v.type != Json::Object) continue;
		ClanErrand e;
		e.kind = v.GetString("kind");
		e.civ = v.GetString("civ");
		e.target = v.GetInt("target");
		e.progress = std::max(0, std::min(e.target, v.GetInt("progress")));
		e.done = v.GetBool("done");
		// One this version does not know cannot be told.
		if (e.target <= 0 || !ClanErrandText(e.kind) || (e.civ.empty() && !*ClanErrandArt(e.kind))) continue;
		if (const Json *shares = v.Get("shares")) {
			for (const Json &s : shares->arr) {
				ClanErrand::Share o;
				o.steamId = s.GetIdText("steamId");
				o.n = s.GetInt("n");
				if (!o.steamId.empty() && o.n > 0) e.shares.push_back(o);
			}
			std::stable_sort(e.shares.begin(), e.shares.end(), [](const ClanErrand::Share &a, const ClanErrand::Share &b) { return a.n > b.n; });
		}
		out.list.push_back(e);
	}
}

const char *ClanErrandText(const std::string &kind, int target)
{
	if (target == 1 && kind == "battle") return "Fight a battle against another clan";
	if (target == 1 && kind == "battle_win") return "Win a battle against another clan";
	if (target == 1 && kind == "big_win") return "Win a battle of 3 vs 3 or larger";
	for (const ErrandKind &k : kErrands) {
		if (kind == k.id) return k.text;
	}
	return nullptr;
}

const char *ClanErrandArt(const std::string &kind)
{
	for (const ErrandKind &k : kErrands) {
		if (kind == k.id) return k.art;
	}
	return "";
}

ClanFrame ClanFrameFrom(const std::string &id)
{
	for (int i = 0; i < kClanFrames; i++) {
		if (id == kFrames[i]) return static_cast<ClanFrame>(i);
	}
	return ClanFrame::None;
}

const char *ClanFrameId(ClanFrame frame) { return kFrames[static_cast<int>(frame)]; }

const ClanPrize &ClanPrizeOf(int level) { return kPrizes[std::max(1, std::min(kClanPrizes, level)) - 1]; }

int ClanPrizeLevel(ClanLook look, const std::string &id)
{
	for (int i = 0; i < kClanPrizes; i++) {
		if (kPrizes[i].look == look && id == kPrizes[i].id) return i + 1;
	}
	return 0;
}

const char *ClanLookId(ClanLook look)
{
	static const char *const kIds[kClanLooks] = {"frame", "backdrop", "ink", "metal"};
	return kIds[static_cast<int>(look)];
}

uint32_t ClanNameInk(int level)
{
	const struct {
		const char *id;
		uint32_t ink;
	} inks[] = {{"bronze", 0xdc9a63}, {"silver", 0xdfe6ec}, {"gold", 0xf0c050}, {"ruby", 0xf0454b}, {"purple", 0xbb84ee}};
	for (const auto &i : inks) {
		if (level > 0 && ClanPrizeLevel(ClanLook::Ink, i.id) == level) return i.ink;
	}
	return 0xf1eee8;
}

ClanMetal ClanMetalOf(int level)
{
	const char *const metals[] = {"silver", "gold", "purple"};
	for (int i = 0; i < 3; i++) {
		if (level > 0 && ClanPrizeLevel(ClanLook::Metal, metals[i]) == level) return static_cast<ClanMetal>(i + 1);
	}
	return ClanMetal::None;
}

bool ParseClanHistory(const Json &j, ClanHistory &out)
{
	out = ClanHistory();
	const Json *events = j.Get("events"), *stats = j.Get("stats");
	if (!events || events->type != Json::Array) return false;
	if (stats && stats->type == Json::Object) {
		out.cups = stats->GetInt("cups");
		out.wins = stats->GetInt("wins");
		out.bestStreak = stats->GetInt("bestStreak");
		out.bestPlace = stats->GetInt("bestPlace");
		out.conquests = stats->GetInt("conquests");
	}
	for (const Json &v : events->arr) {
		if (v.type != Json::Object) continue;
		ClanEvent e;
		e.kind = v.GetString("kind");
		e.at = v.GetInt64("at");
		e.name = v.GetString("name");
		e.from = v.GetString("from");
		e.to = v.GetString("to");
		e.map = v.GetString("map");
		e.how = v.GetString("how");
		e.level = v.GetInt("level");
		e.wins = v.GetInt("wins");
		e.losses = v.GetInt("losses");
		e.size = v.GetInt("size");
		e.season = v.GetInt("season");
		e.place = v.GetInt("place");
		e.points = v.GetInt("points");
		e.province = v.GetInt("province", -1);
		e.rival = ClanMarkFromJson(v.Get("rival"));
		if (e.kind == "cup") {
			e.name = v.GetString("cup");
			e.cup = v.GetInt64("id");
			if (const Json *players = v.Get("players")) {
				for (const Json &p : players->arr) {
					if (p.type == Json::String && !p.str.empty()) e.players.push_back(p.str);
				}
			}
		}
		if (e.kind == "campaign") {
			e.campaign = v.GetInt64("campaign");
			// The line's own time is when it was written; the month it tells of comes under the same name.
			e.campaignAt = v.GetInt64("startsAt");
		}
		if (e.province >= kProvinces) e.province = -1;
		if (!ClanEventTold(e).text.empty()) out.events.push_back(e);
	}
	return true;
}

ClanEventLook ClanEventTold(const ClanEvent &e)
{
	ClanEventLook o;
	const std::string rival = e.rival.name.empty() ? Tr("Clan") : e.rival.name;
	const std::string province = e.province >= 0 ? Tr(WarProvinces()[e.province].name) : std::string();
	const auto told = [&](const char *art, ClanEventLook::Tone tone, const std::string &text, const std::string &under = std::string()) {
		o.art = art;
		o.tone = tone;
		o.text = text;
		o.under = under;
	};
	if (e.kind == "founded") told("townhall", ClanEventLook::Great, Tr("The clan is founded"), e.name);
	else if (e.kind == "renamed") told("scroll", ClanEventLook::Plain, Tr("A new name"), e.from + "  \xE2\x86\x92  " + e.to);
	else if (e.kind == "officer") told("officer", ClanEventLook::Plain, TrFmt("%s, new officer", {e.name}));
	else if (e.kind == "leader") told("caesar", ClanEventLook::Plain, TrFmt("%s leads the clan", {e.name}));
	else if (e.kind == "level") told("eagle", ClanEventLook::Good, TrFmt("Level %s", {std::to_string(e.level)}));
	else if (e.kind == "first_win") {
		const char *map = LeagueMapName(e.map);
		told("victory", ClanEventLook::Great, Tr("The first battle won"), Join(TrFmt("Against %s", {rival}), map ? Tr(map) : e.map));
	}
	else if (e.kind == "duel_won") told("victory", ClanEventLook::Good, TrFmt("Challenge won against %s", {rival}), Join(Score(e), Size(e.size)));
	else if (e.kind == "duel_lost") told("skull", ClanEventLook::Bad, TrFmt("Challenge lost against %s", {rival}), Join(Score(e), Size(e.size)));
	else if (e.kind == "cup") {
		std::string players;
		for (const std::string &p : e.players) players += (players.empty() ? "" : ", ") + p;
		told("cup", ClanEventLook::Great, e.name.empty() ? Tr("A cup won") : TrFmt("Winners of %s", {e.name}), players);
	}
	else if (e.kind == "season" && e.place > 0) told("throne", e.place <= 3 ? ClanEventLook::Great : ClanEventLook::Plain, TrFmt("Place %s in season %s", {std::to_string(e.place), std::to_string(e.season)}), TrFmt("%s of Glory", {std::to_string(e.points)}));
	else if (e.kind == "claimed" && e.province >= 0) told("claim", ClanEventLook::Good, TrFmt("%s, new province", {province}));
	else if (e.kind == "taken" && e.province >= 0) told("assault", ClanEventLook::Great, TrFmt("%s, taken from %s", {province, rival}), How(e, true));
	else if (e.kind == "held" && e.province >= 0) told("defence", ClanEventLook::Good, TrFmt("%s, defended against %s", {province, rival}), How(e, true));
	else if (e.kind == "lost" && e.province >= 0) told("ruins", ClanEventLook::Bad, TrFmt("%s, lost to %s", {province, rival}), How(e, false));
	else if (e.kind == "campaign" && e.place > 0) {
		const std::string month = e.campaignAt ? WarMonth(e.campaignAt, e.campaignAt) : std::string();
		told(e.place == 1 ? "augustus" : "medal", e.place == 1 ? ClanEventLook::Great : ClanEventLook::Good, e.place == 1 ? Tr("Winners of the war for the provinces") : TrFmt("Place %s in the war for the provinces", {std::to_string(e.place)}),
			Join(month, TrFmt("%s of dominion", {std::to_string(e.points)})));
	}
	return o;
}
