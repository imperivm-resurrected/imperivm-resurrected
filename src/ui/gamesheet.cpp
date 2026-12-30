// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "ui/gamesheet.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <map>

#include "i18n/tr.h"
#include "net/leagueclient.h"
#include "net/steamnet.h"
#include "ui/leagueui.h"

namespace {

// One a player, in the order the page lists them: far apart, and the first two the ones of a duel.
const COLORREF kColors[] = {RGB(86, 156, 214), RGB(214, 82, 72), RGB(110, 190, 110), RGB(226, 184, 72), RGB(170, 120, 210), RGB(90, 200, 200), RGB(230, 140, 60),
	RGB(200, 200, 200)};
COLORREF ColorAt(size_t i) { return kColors[i % (sizeof(kColors) / sizeof(kColors[0]))]; }
uint32_t RgbOf(COLORREF c) { return ui::PixelOf(c); }

uint64_t IdOf(const std::string &steamId) { return _strtoui64(steamId.c_str(), nullptr, 10); }

}

std::string GameQueueText(const std::string &queue) { return Tr(queue == "2v2" ? "Ranked 2 vs 2" : "Ranked 1 vs 1"); }

std::string GameDateText(int64_t ms)
{
	const time_t t = static_cast<time_t>(ms / 1000);
	tm local = {};
	if (ms <= 0 || localtime_s(&local, &t) != 0) return std::string();
	char buf[48];
	sprintf_s(buf, "%02d/%02d/%04d %02d:%02d", local.tm_mday, local.tm_mon + 1, local.tm_year + 1900, local.tm_hour, local.tm_min);
	return buf;
}

std::string GameLengthText(uint32_t ms)
{
	const uint32_t minutes = ms / 60000;
	char buf[32];
	if (!minutes) return "<1 min";
	if (minutes < 60) sprintf_s(buf, "%u min", minutes);
	else sprintf_s(buf, "%u h %02u", minutes / 60, minutes % 60);
	return buf;
}

std::string GameDeltaText(int delta) { return delta > 0 ? "+" + std::to_string(delta) : delta < 0 ? "\xE2\x88\x92" + std::to_string(-delta) : "0"; }

GameSheet GameSheetOf(const LeagueMatchDetail &d, uint64_t viewer)
{
	GameSheet g;
	g.kind = d.kind == "clan" ? Tr("Clan battle") : d.kind == "cup" ? (d.cup.empty() ? Tr("Tournament") : d.cup) : GameQueueText(d.queue);
	g.mapType = d.mapName;
	if (!d.mapName.empty()) g.map = LeagueMapText(d.mapName) + (d.mapSize.empty() ? "" : "  \xC2\xB7  " + LeagueMapText(d.mapSize));
	g.durationMs = d.durationMs;
	g.at = d.playedAt ? d.playedAt - LeagueServerClockOffsetMs() : 0;
	g.doubtful = d.statsCheck == "mismatch";

	// The team on the left: the viewer's, the winners' or simply the first.
	const auto teamOf = [&](const auto &is) {
		const auto it = std::find_if(d.players.begin(), d.players.end(), is);
		return it == d.players.end() ? -1 : it->team;
	};
	const int won = teamOf([](const LeagueDetailPlayer &p) { return p.result == "win"; });
	int left = viewer ? teamOf([&](const LeagueDetailPlayer &p) { return IdOf(p.steamId) == viewer; }) : -1;
	if (left < 0) left = won;
	if (left < 0 && !d.players.empty()) left = d.players.front().team;
	if (won >= 0) g.winner = won == left ? 0 : 1;
	if (d.clans.size() == 2) {
		// The winner's clan comes first, and its players are team 1.
		g.clans[0] = d.clans[left == 2 ? 1 : 0];
		g.clans[1] = d.clans[left == 2 ? 0 : 1];
	}

	auto stats = std::make_shared<StatsSnapshot>();
	size_t color = 0;
	std::map<int, int> firstOfTeam;
	for (int side = 0; side < 2; side++) {
		for (const LeagueDetailPlayer &p : d.players) {
			if ((p.team == left) != (side == 0)) continue;
			GameSheet::Person person;
			person.id = IdOf(p.steamId);
			person.name = p.name.empty() ? Tr("Player") : p.name;
			person.civ = p.civ;
			person.color = ColorAt(color++);
			person.hasDelta = p.hasDelta;
			person.delta = p.gloryDelta;
			g.sides[side].push_back(person);
			const LeagueDetailStats *s = LeagueDetailStatsOf(d, p);
			if (!s || s->index < 0 || s->index >= kStatMaxPlayers) continue;
			StatsPlayerInfo info;
			info.index = s->index;
			info.name = person.name;
			info.rgb = RgbOf(person.color);
			info.human = true;
			info.local = viewer && person.id == viewer;
			info.ally = side == 0 && !info.local;
			info.team = firstOfTeam.emplace(p.team, s->index).first->second;
			stats->civs[info.index] = p.civ;
			if (person.id) g.ids[info.index] = person.id;
			stats->players.push_back(info);
			for (const LeagueStatsPoint &point : s->points) {
				StatSample sample;
				sample.ms = point.ms;
				std::copy(std::begin(point.values), std::end(point.values), std::begin(sample.values));
				stats->history.Add(s->index, sample);
			}
		}
	}
	const auto winners = firstOfTeam.find(won);
	if (won >= 0 && winners != firstOfTeam.end()) stats->winner = winners->second;
	if (!stats->history.Empty()) g.stats = stats;
	return g;
}

GameSheet GameSheetOf(const KeptGame &k, const std::string &kind)
{
	GameSheet g;
	g.kind = kind;
	g.at = k.endSec * 1000;
	g.durationMs = k.history.LastMs();
	auto stats = std::make_shared<StatsSnapshot>();
	stats->history = k.history;
	stats->players = StatsSeated(k.players);
	stats->civs = k.civs;
	int mine = -1;
	for (const StatsPlayerInfo &info : k.players) {
		if (info.local) mine = info.team;
	}
	for (const StatsPlayerInfo &info : stats->players) {
		GameSheet::Person person;
		if (info.local) person.id = SteamOwnId();
		if (person.id) g.ids[info.index] = person.id;
		person.name = info.name;
		const auto civ = k.civs.find(info.index);
		if (civ != k.civs.end()) person.civ = civ->second;
		person.color = RGB(info.rgb >> 16 & 255, info.rgb >> 8 & 255, info.rgb & 255);
		// The local player first of theirs.
		std::vector<GameSheet::Person> &side = g.sides[info.team == mine ? 0 : 1];
		side.insert(info.local ? side.begin() : side.end(), person);
	}
	g.winner = k.won ? 0 : 1;
	if (k.won) stats->winner = mine;
	if (!stats->history.Empty()) g.stats = stats;
	return g;
}
