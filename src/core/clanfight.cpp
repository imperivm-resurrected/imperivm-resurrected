// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/clanfight.h"

#include <algorithm>

#include "core/clanwar.h"

int ClanNow::Count(bool mine) const
{
	return static_cast<int>(std::count_if(ready.begin(), ready.end(), [&](const Ready &r) { return r.mine == mine; }));
}

bool ParseClanNow(const Json *j, const std::string &own, ClanNow &out)
{
	out = ClanNow();
	if (!j) return false;
	if (j->type != Json::Object) return true;
	const Json *c = j->Get("challenge"), *f = j->Get("fight");
	if (!c || c->type != Json::Object) return true;
	out.challenge = c->GetInt64("id");
	out.size = std::max(2, std::min(4, c->GetInt("size", 2)));
	out.bestOf = c->GetInt("bestOf");
	out.wins = c->GetInt("wins");
	out.losses = c->GetInt("losses");
	out.own = ClanMarkFromJson(c->Get("own"));
	out.rival = ClanMarkFromJson(c->Get("rival"));
	out.province = c->GetInt("province", -1);
	if (out.province >= kProvinces) out.province = -1;
	out.playAt = c->GetInt64("playAt");
	out.dueAt = c->GetInt64("dueAt");
	out.attacking = c->GetBool("attacking");
	if (const Json *list = c->Get("ready"); list && list->type == Json::Array) {
		for (const Json &r : list->arr) {
			if (r.type != Json::Object) continue;
			ClanNow::Ready one{r.GetIdText("steamId"), r.GetString("name"), r.GetBool("mine")};
			if (one.steamId.empty()) continue;
			out.meReady = out.meReady || one.steamId == own;
			out.ready.push_back(one);
		}
	}
	if (!f || f->type != Json::Object || f->GetInt64("id") <= 0) return true;
	out.fight = f->GetInt64("id");
	out.no = f->GetInt("no");
	LeagueMatchTicket &t = out.ticket;
	t.id = -out.fight;
	const std::string status = f->GetString("status");
	t.status = status == "accepting" ? LeagueMatchStatus::Accepting : status == "ready" ? LeagueMatchStatus::Ready : status == "playing" ? LeagueMatchStatus::Playing : LeagueMatchStatus::Unknown;
	t.host = f->GetIdText("host");
	t.lobby = f->GetIdText("lobby");
	if (const Json *map = f->Get("map"); map && map->type == Json::Object) {
		t.map.name = map->GetString("name");
		t.map.size = map->GetString("size");
	}
	else if (out.province >= 0) {
		t.map.name = WarProvinces()[static_cast<size_t>(out.province)].terrain;
		t.map.size = out.size > 2 ? "large" : "medium";
	}
	t.map.type = "random";
	t.settings = LeagueParseRoomSettings(f->Get("settings"));
	t.acceptBy = f->GetInt64("acceptBy");
	t.roomDueAt = f->GetInt64("roomBy");
	t.startBy = f->GetInt64("startBy");
	t.startedAt = f->GetInt64("startedAt");
	t.serverNow = j->GetInt64("serverNow");
	if (const Json *list = f->Get("players"); list && list->type == Json::Array) {
		for (const Json &v : list->arr) {
			if (v.type != Json::Object) continue;
			LeaguePlayerCard p;
			p.steamId = v.GetIdText("steamId");
			p.name = v.GetString("name");
			p.team = v.GetInt("team");
			p.accepted = v.GetBool("accepted");
			p.inRoom = v.GetBool("inRoom");
			p.ready = v.GetBool("ready");
			p.host = p.steamId == t.host;
			if (p.steamId.empty() || p.team < 1 || p.team > 2) continue;
			if (p.steamId == own) {
				t.mySide = p.team;
				out.accepted = p.accepted;
			}
			t.players.push_back(p);
		}
	}
	for (const int side : {1, 2}) {
		LeagueMatchTeam team;
		team.side = side;
		for (const LeaguePlayerCard &p : t.players) {
			if (p.team == side) team.players.push_back(p);
		}
		t.teams.push_back(team);
	}
	return true;
}
