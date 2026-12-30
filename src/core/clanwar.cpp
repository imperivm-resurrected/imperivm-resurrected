// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/clanwar.h"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "core/clanemblem.h"
#include "i18n/tr.h"

const WarProvinceList &WarProvinces()
{
	static const WarProvinceList kList = {{
		{"Tarraconensis", 0, 255, 403, "mountain_passes", 0},
		{"Lusitania", 0, 92, 468, "coastal", 0},
		{"Baetica", 0, 184, 587, "mediterranean", 0},
		{"Aquitania", 1, 404, 208, "coastal", 0},
		{"Lugdunensis", 1, 450, 73, "randommap", 1},
		{"Narbonensis", 1, 527, 267, "continent", 0},
		{"Germania", 1, 806, 68, "continent", 2},
		{"Cisalpina", 2, 751, 207, "mountain_passes", 1},
		{"Italia", 2, 890, 413, "mediterranean", 0},
		{"Sicilia", 2, 858, 636, "island", 0},
		{"Sardinia and Corsica", 2, 681, 460, "large_islands", 0},
		{"Illyricum", 3, 1030, 284, "mountain_passes", 1},
		{"Pannonia", 3, 1035, 112, "randommap", 1},
		{"Dacia", 3, 1251, 111, "mountain_passes", 2},
		{"Thracia", 4, 1299, 287, "continent", 0},
		{"Macedonia", 4, 1164, 407, "mountain_passes", 0},
		{"Achaea", 4, 1188, 558, "small_islands", 0},
		{"Creta", 4, 1295, 703, "island", 0},
		{"Asia", 5, 1432, 514, "coastal", 0},
		{"Galatia", 5, 1623, 475, "mountain_passes", 1},
		{"Syria", 5, 1799, 651, "coastal", 0},
		{"Judaea", 5, 1823, 918, "continent", 0},
		{"Aegyptus", 6, 1528, 981, "coastal", 0},
		{"Cyrenaica", 6, 1195, 964, "coastal", 0},
		{"Tripolitania", 6, 871, 979, "coastal", 0},
		{"Africa", 6, 648, 838, "mediterranean", 0},
		{"Numidia", 6, 424, 888, "randommap", 0},
		{"Mauretania", 6, 140, 890, "mountain_passes", 0},
		{"Scythia", 3, 1630, 70, "continent", 2},
		{"Armenia", 5, 1851, 316, "mountain_passes", 2},
	}};
	return kList;
}

const char *WarRegionName(int region)
{
	static const char *const kNames[kWarRegions] = {"Hispania", "Gallia and Germania", "Italia and the islands", "The Danube", "Graecia", "The East", "The African coast"};
	return region >= 0 && region < kWarRegions ? kNames[region] : "";
}

namespace {

bool IsProvince(int p) { return p >= 0 && p < kProvinces; }

template <class F> void Each(const Json &j, const char *key, F read)
{
	const Json *list = j.Get(key);
	if (!list || list->type != Json::Array) return;
	for (const Json &v : list->arr) read(v);
}

WarClan ReadWarClan(const Json *v)
{
	WarClan c;
	static_cast<ClanMark &>(c) = ClanMarkFromJson(v);
	if (!v || v->type != Json::Object) return c;
	c.points = std::max(0, v->GetInt("points"));
	c.provinces = std::max(0, v->GetInt("provinces"));
	c.day = std::max(0, v->GetInt("day"));
	Each(*v, "defence", [&](const Json &at) {
		if (at.type == Json::Number) c.defence.push_back(static_cast<int64_t>(at.num));
	});
	return c;
}

}

namespace {

WarContent ReadWarContent(const Json &j)
{
	return {LeagueParseModsRule(j.Get("mods")), LeagueParseRoomSettings(j.Get("settings"))};
}

}

bool ReadClanWar(const Json *j, ClanWar &out)
{
	out = ClanWar();
	if (!j || j->type != Json::Object) return false;
	const Json *rules = j->Get("rules");
	if (!rules || rules->type != Json::Array || rules->arr.size() != static_cast<size_t>(kProvinces)) return false;
	if (const Json *c = j->Get("campaign")) {
		if (c->type == Json::Object) {
			out.id = c->GetInt64("id");
			out.startsAt = c->GetInt64("startsAt");
			out.endsAt = c->GetInt64("endsAt");
		}
	}
	out.nextAt = j->GetInt64("nextAt");
	out.content = ReadWarContent(*j);
	for (const Json &r : rules->arr) {
		WarRule rule;
		rule.value = std::max(1, r.GetInt("value", 1));
		if (const Json *near = r.Get("near")) {
			for (const Json &n : near->arr) {
				if (n.type == Json::Number && IsProvince(static_cast<int>(n.num))) rule.touches.push_back(static_cast<int>(n.num));
			}
		}
		out.rules.push_back(rule);
	}
	Each(*j, "provinces", [&](const Json &v) {
		const int p = v.GetInt("province", -1);
		if (IsProvince(p)) out.held[p] = {v.GetInt("clan"), v.GetInt64("since"), v.GetInt64("safeUntil")};
	});
	Each(*j, "clans", [&](const Json &v) {
		const WarClan c = ReadWarClan(&v);
		if (c.Shown()) out.clans.push_back(c);
	});
	Each(*j, "attacks", [&](const Json &v) {
		WarAttack a;
		a.id = v.GetInt64("id");
		a.province = v.GetInt("province", -1);
		a.from = ClanMarkFromJson(v.Get("from"));
		a.to = ClanMarkFromJson(v.Get("to"));
		a.size = v.GetInt("size");
		a.bestOf = v.GetInt("bestOf");
		a.playAt = v.GetInt64("playAt");
		a.endsAt = v.GetInt64("endsAt");
		a.winsFrom = v.GetInt("winsFrom");
		a.winsTo = v.GetInt("winsTo");
		if (a.id > 0 && IsProvince(a.province)) out.attacks.push_back(a);
	});
	Each(*j, "log", [&](const Json &v) {
		WarLine l;
		l.at = v.GetInt64("at");
		l.province = v.GetInt("province", -1);
		l.how = v.GetString("how");
		l.clan = ClanMarkFromJson(v.Get("clan"));
		l.other = ClanMarkFromJson(v.Get("other"));
		if (IsProvince(l.province) && l.clan.Shown()) out.log.push_back(l);
	});
	Each(*j, "past", [&](const Json &v) {
		WarPast p;
		p.id = v.GetInt64("id");
		p.startsAt = v.GetInt64("startsAt");
		p.endsAt = v.GetInt64("endsAt");
		p.winner = ReadWarClan(v.Get("winner"));
		if (p.id > 0) out.past.push_back(p);
	});
	return true;
}

const WarClan *ClanWar::Clan(int id) const
{
	const auto it = std::find_if(clans.begin(), clans.end(), [&](const WarClan &c) { return c.id == id; });
	return id > 0 && it != clans.end() ? &*it : nullptr;
}

const WarAttack *ClanWar::AttackOn(int province) const
{
	const auto it = std::find_if(attacks.begin(), attacks.end(), [&](const WarAttack &a) { return a.province == province; });
	return it != attacks.end() ? &*it : nullptr;
}

int ClanWar::Value(int province) const { return IsProvince(province) && rules.size() == static_cast<size_t>(kProvinces) ? rules[static_cast<size_t>(province)].value : 1; }

bool ClanWar::Whole(int region, int clan) const
{
	bool any = false;
	for (int i = 0; i < kProvinces; i++) {
		if (WarProvinces()[i].region != region) continue;
		if (held[i].clan != clan) return false;
		any = true;
	}
	return any && clan > 0;
}

int ClanWar::DayOf(int clan) const
{
	int day = 0;
	for (int i = 0; i < kProvinces; i++) {
		if (held[i].clan == clan) day += Value(i) + (Whole(WarProvinces()[i].region, clan) ? 1 : 0);
	}
	return day;
}

bool ClanWar::Reaches(int clan, int province) const
{
	if (!IsProvince(province)) return false;
	bool any = false;
	for (int i = 0; i < kProvinces; i++) {
		if (held[i].clan != clan) continue;
		any = true;
		if (rules.size() != static_cast<size_t>(kProvinces)) return true;
		const std::vector<int> &near = rules[static_cast<size_t>(i)].touches;
		if (std::find(near.begin(), near.end(), province) != near.end()) return true;
	}
	return !any;
}

bool ParseWarCampaign(const Json &j, WarCampaign &out)
{
	out = WarCampaign();
	const Json *c = j.Get("campaign");
	if (!c || c->type != Json::Object) return false;
	out.id = c->GetInt64("id");
	out.startsAt = c->GetInt64("startsAt");
	out.endsAt = c->GetInt64("endsAt");
	Each(*c, "clans", [&](const Json &v) {
		const WarClan clan = ReadWarClan(&v);
		if (clan.id > 0) out.clans.push_back(clan);
	});
	const Json *owners = c->Get("owners");
	for (size_t i = 0; owners && owners->type == Json::Array && i < owners->arr.size() && i < static_cast<size_t>(kProvinces); i++) {
		if (owners->arr[i].type == Json::Number) out.owners[i] = static_cast<int>(owners->arr[i].num);
	}
	return out.id > 0;
}

static std::string MonthYear(const tm &t)
{
	static const char *const kMonths[] = {"January %s", "February %s", "March %s", "April %s", "May %s", "June %s", "July %s", "August %s", "September %s", "October %s",
		"November %s", "December %s"};
	return TrFmt(kMonths[std::max(0, std::min(11, t.tm_mon))], {std::to_string(t.tm_year + 1900)});
}

std::string MonthOf(int64_t ms)
{
	const time_t at = static_cast<time_t>(ms / 1000);
	tm t = {};
	return localtime_s(&t, &at) ? std::string() : MonthYear(t);
}

std::string WarMonth(int64_t startsAt, int64_t endsAt)
{
	// Two days in, whatever the clock of the player.
	const time_t at = static_cast<time_t>(((endsAt > startsAt ? endsAt - 5LL * 86400000 : startsAt + 2LL * 86400000)) / 1000);
	tm t = {};
	return gmtime_s(&t, &at) ? std::string() : MonthYear(t);
}

void ReadClanPurse(const Json *j, ClanPurse &out)
{
	out = ClanPurse();
	if (!j || j->type != Json::Object) return;
	out.on = true;
	out.standards = std::max(0, j->GetInt("standards"));
	out.points = std::max(0, j->GetInt("points"));
	out.claimAt = j->GetInt64("claimAt");
	out.content = ReadWarContent(*j);
}

WarMove WarMoveOn(const ClanWar &war, const ClanPurse &purse, int clan, int members, int province, int64_t now)
{
	WarMove m;
	if (!IsProvince(province)) return {false, "That is no longer there.", 0};
	const WarHold &h = war.held[province];
	m.claim = !h.clan;
	int sent = 0;
	for (const WarAttack &a : war.attacks) sent += a.from.id == clan;
	if (!war.id || !purse.on || now >= war.endsAt) m.why = "The war is not being fought now.";
	else if (h.clan == clan) m.why = "That province is already yours.";
	else if (members < 2) m.why = "A clan needs two members for the war.";
	else if (!war.Reaches(clan, province)) m.why = "It does not touch any of your provinces.";
	else if (war.AttackOn(province)) m.why = "It is already being attacked.";
	else if (h.safeUntil > now) m.why = "It has just been fought for: it can be attacked in %s.", m.until = h.safeUntil;
	else if (purse.standards <= 0) m.why = "The clan has no standards left: each errand of the week gives one.";
	else if (m.claim && purse.claimAt > now) m.why = "One free province a day: the next one in %s.", m.until = purse.claimAt;
	else if (!m.claim && sent >= 2) m.why = "Two attacks at a time are the most.";
	else if (!m.claim && (!war.Clan(h.clan) || WarTimes(war.Clan(h.clan)->defence, now, war.endsAt).size() < 3)) m.why = "The month ends before that battle could be fought.";
	return m;
}

namespace {

// The day of the defence an hour falls in, or -1.
int DayAt(const std::vector<int64_t> &days, int64_t at)
{
	for (size_t i = 0; i < days.size(); i++) {
		if (at >= days[i] && at < days[i] + kWarDefence) return static_cast<int>(i);
	}
	return -1;
}

}

bool WarHourFits(const std::vector<int64_t> &days, const std::vector<int64_t> &times, size_t i, int64_t at, int64_t now, int64_t endsAt)
{
	const int day = DayAt(days, at);
	if (day < 0 || at < now + kWarSoonest || at > now + kWarLatest || at + 6LL * 3600000 > endsAt) return false;
	for (size_t k = 0; k < times.size(); k++) {
		if (k != i && DayAt(days, times[k]) == day) return false;
	}
	return true;
}

std::vector<int64_t> WarTimes(const std::vector<int64_t> &days, int64_t now, int64_t endsAt)
{
	std::vector<int64_t> out;
	for (const int64_t day : days) {
		for (int64_t at = day; out.size() < 3 && at < day + kWarDefence; at += 3600000) {
			if (!WarHourFits(days, out, out.size(), at, now, endsAt)) continue;
			out.push_back(at);
			break;
		}
	}
	return out;
}

int64_t WarHourStep(const std::vector<int64_t> &days, const std::vector<int64_t> &times, size_t i, bool day, int by, int64_t now, int64_t endsAt)
{
	const int from = i < times.size() ? DayAt(days, times[i]) : -1;
	if (from < 0) return 0;
	if (!day) {
		const int64_t at = times[i] + by * 3600000LL;
		return DayAt(days, at) == from && WarHourFits(days, times, i, at, now, endsAt) ? at : 0;
	}
	const int64_t into = times[i] - days[static_cast<size_t>(from)];
	for (int d = from + by; d >= 0 && d < static_cast<int>(days.size()); d += by) {
		for (const int64_t at : {into, 0LL, 3600000LL, 7200000LL}) {
			if (WarHourFits(days, times, i, days[static_cast<size_t>(d)] + at, now, endsAt)) return days[static_cast<size_t>(d)] + at;
		}
	}
	return 0;
}

namespace {

// By how the eye tells them more than by the numbers ("redmean").
double Apart(uint32_t a, uint32_t b)
{
	const double r0 = a >> 16 & 0xff, r1 = b >> 16 & 0xff, red = (r0 + r1) / 2, r = r0 - r1;
	const double g = static_cast<double>(a >> 8 & 0xff) - (b >> 8 & 0xff), l = static_cast<double>(a & 0xff) - (b & 0xff);
	return std::sqrt((2 + red / 256) * r * r + 4 * g * g + (2 + (255 - red) / 256) * l * l);
}

// As the map paints it: a bright one is held down for the land to be seen under it.
uint32_t OnTheMap(uint32_t c)
{
	const double r = c >> 16 & 0xff, g = c >> 8 & 0xff, b = c & 0xff, light = 0.3 * r + 0.55 * g + 0.15 * b, k = light > 160 ? 160 / light : 1;
	return static_cast<uint32_t>(r * k) << 16 | static_cast<uint32_t>(g * k) << 8 | static_cast<uint32_t>(b * k);
}

uint32_t Turned(uint32_t c, double by)
{
	const double r = (c >> 16 & 0xff) / 255.0, g = (c >> 8 & 0xff) / 255.0, b = (c & 0xff) / 255.0;
	const double top = std::max({r, g, b}), low = std::min({r, g, b}), d = top - low;
	double hue = d <= 0 ? 0 : top == r ? std::fmod((g - b) / d + 6, 6.0) : top == g ? (b - r) / d + 2 : (r - g) / d + 4;
	const double full = std::max(0.5, top > 0 ? d / top : 0), light = std::max(0.55, std::min(0.85, top));
	hue = std::fmod(hue + by * 6, 6.0);
	uint32_t out = 0;
	for (const double n : {5.0, 3.0, 1.0}) {
		const double k = std::fmod(n + hue, 6.0), v = light - light * full * std::max(0.0, std::min({k, 4 - k, 1.0}));
		out = out << 8 | static_cast<uint32_t>(v * 255 + 0.5);
	}
	return out;
}

}

std::vector<uint32_t> WarColours(const std::vector<WarClan> &clans)
{
	std::vector<size_t> order(clans.size());
	for (size_t i = 0; i < order.size(); i++) order[i] = i;
	// The older clan keeps its own.
	std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return clans[a].id < clans[b].id; });
	std::vector<uint32_t> out(clans.size()), taken;
	for (const size_t i : order) {
		ClanEmblem e;
		std::vector<uint32_t> own;
		if (ParseClanEmblem(clans[i].emblem, e)) {
			own = {e.a, e.b};
			for (const ClanLayer &l : e.layers) own.push_back(l.ink);
		}
		else own = {0x7a746c};
		for (const int turn : {5, 2, 7, 3, 8, 1, 6, 4, 9}) own.push_back(Turned(own.front(), turn / 10.0));
		uint32_t best = own.front();
		double most = -1;
		for (const uint32_t c : own) {
			// The land that is nobody's is dark, and brown.
			if (Apart(c, 0) < 90 || Apart(OnTheMap(c), 0x5c544c) < 60) continue;
			double closest = 1e9;
			for (const uint32_t t : taken) closest = std::min(closest, Apart(OnTheMap(c), t));
			if (closest > most) most = closest, best = c;
			if (closest > 110) break;
		}
		out[i] = best;
		taken.push_back(OnTheMap(best));
	}
	return out;
}
