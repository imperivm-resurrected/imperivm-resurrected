// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/league.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>

namespace {

std::string Lower(std::string s)
{
	for (char &c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return s;
}

std::string Trim(const std::string &s)
{
	const size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos) return std::string();
	return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

bool StartsWith(const std::string &s, const char *prefix)
{
	return s.compare(0, strlen(prefix), prefix) == 0;
}

// The host of an http(s) address, lower case and without the port.
std::string HostOf(const std::string &lowerUrl)
{
	const size_t scheme = lowerUrl.find("://");
	if (scheme == std::string::npos) return std::string();
	std::string host = lowerUrl.substr(scheme + 3);
	host = host.substr(0, host.find_first_of("/?#"));
	if (const size_t at = host.find('@'); at != std::string::npos) host = host.substr(at + 1);
	if (!host.empty() && host[0] == '[') return host.substr(0, host.find(']') + 1);
	return host.substr(0, host.find(':'));
}

bool LocalHost(const std::string &host)
{
	const std::string suffix = ".localhost";
	return host == "localhost" || host == "127.0.0.1" || host == "[::1]" ||
		(host.size() > suffix.size() && host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0);
}

bool CleanUrl(const std::string &url)
{
	for (unsigned char c : url) {
		if (c <= ' ' || c == '"' || c == '<' || c == '>' || c == '\\' || c == 0x7f) return false;
	}
	return true;
}

// An address the mod may open or ask: https, or plain http only to this computer. `lower` is `url` in lower case.
bool AllowedUrl(const std::string &url, const std::string &lower)
{
	if (!CleanUrl(url) || HostOf(lower).empty()) return false;
	return StartsWith(lower, "https://") || (StartsWith(lower, "http://") && LocalHost(HostOf(lower)));
}

// Plain ASCII lower case, with the accents of the Spanish names taken off.
std::string Folded(const std::string &s)
{
	static const std::pair<const char *, char> kAccents[] = {{"\xC3\xA1", 'a'}, {"\xC3\xA9", 'e'}, {"\xC3\xAD", 'i'}, {"\xC3\xB3", 'o'}, {"\xC3\xBA", 'u'},
		{"\xC3\x81", 'a'}, {"\xC3\x89", 'e'}, {"\xC3\x8D", 'i'}, {"\xC3\x93", 'o'}, {"\xC3\x9A", 'u'}};
	std::string out;
	for (size_t i = 0; i < s.size();) {
		bool replaced = false;
		for (const auto &a : kAccents) {
			if (s.compare(i, 2, a.first) == 0) {
				out += a.second;
				i += 2;
				replaced = true;
				break;
			}
		}
		if (replaced) continue;
		out += static_cast<char>(tolower(static_cast<unsigned char>(s[i])));
		i++;
	}
	return Trim(out);
}

struct TierRow {
	LeagueTier tier;
	const char *id, *english, *name;
};
const TierRow kTiers[] = {
	{LeagueTier::Recruit, "recluta", "recruit", "Recruit"},
	{LeagueTier::Legionary, "legionario", "legionary", "Legionary"},
	{LeagueTier::Signifer, "signifero", "signifer", "Optio"},
	{LeagueTier::Centurion, "centurion", "centurion", "Centurion"},
	{LeagueTier::Tribune, "tribuno", "tribune", "Tribune"},
	{LeagueTier::Legate, "legado", "legate", "Legate"},
	{LeagueTier::Praetorian, "pretoriano", "praetorian", "Consul"},
	{LeagueTier::Imperator, "imperator", "imperator", "Imperator"},
};

// A season's number, as a number or as text; -1 for null or anything else.
int SeasonNumber(const Json *v)
{
	if (!v) return -1;
	if (v->type == Json::Number) return v->num >= 0 ? static_cast<int>(v->num) : -1;
	if (v->type == Json::String) {
		const std::string s = Trim(v->str);
		if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos || s.size() > 6) return -1;
		return atoi(s.c_str());
	}
	return -1;
}

bool FounderTier(const Json *v)
{
	return v && v->type == Json::String && Folded(v->str) == "founder";
}

LeagueReward RewardOf(const Json &j)
{
	LeagueReward r;
	r.season = std::max(0, SeasonNumber(j.Get("season")));
	r.seasonName = j.GetString("seasonName");
	r.queue = j.GetString("queue", "1v1");
	// The test season gives the Founder's vexillum in place of the rank's (its tier is "founder"); its frame and title keep the highest
	// rank reached, peakTier.
	r.founder = FounderTier(j.Get("tier"));
	r.tier = LeagueTierFromJson(j.Get("tier"));
	if (r.tier == LeagueTier::None) r.tier = LeagueTierFromJson(j.Get("peakTier"));
	r.place = std::max(0, j.GetInt("place"));
	r.games = std::max(0, j.GetInt("games"));
	r.frame = j.GetBool("frame");
	return r;
}

// A queue's standing in /me (`key`): the season's best, the streak and the placement inside it, or with `beside` also next to it.
LeagueRanked RankedOf(const Json &j, const char *key, const char *queue, bool beside)
{
	LeagueRanked k;
	const Json *r = j.Get(key);
	const bool inside = r && r->type == Json::Object;
	if (inside) {
		k.present = true;
		k.queue = r->GetString("queue", queue);
		k.season = r->GetInt("season");
		k.tier = LeagueTierFromJson(r->Get("tier"));
		k.division = LeagueDivisionOf(k.tier, r->Get("division"));
		k.glory = r->GetInt("glory");
		k.placementLeft = r->GetInt("placementLeft");
		k.shield = r->GetInt("shield");
		k.wins = r->GetInt("wins");
		k.losses = r->GetInt("losses");
		k.position = r->GetInt("position");
		k.elite = r->GetBool("elite");
		k.streak = r->GetInt("streak");
	}
	else k.queue = queue;
	auto standing = [&](const char *name) {
		const Json *v = inside ? r->Get(name) : nullptr;
		return v ? v : beside ? j.Get(name) : nullptr;
	};
	k.peak = LeaguePeakFromJson(standing("peak"));
	if (const Json *s = standing("streak"); s && s->type == Json::Number) k.streak = static_cast<int>(s->num);
	if (const Json *list = standing("placementResults"); list && list->type == Json::Array) {
		for (const Json &m : list->arr) {
			const std::string mark = m.type == Json::String ? Lower(Trim(m.str)) : std::string();
			if (mark == "win") k.placement.push_back(LeaguePlacementMark::Win);
			else if (mark == "loss") k.placement.push_back(LeaguePlacementMark::Loss);
			else if (mark == "void") k.placement.push_back(LeaguePlacementMark::Void);
		}
	}
	if (const Json *list = inside ? r->Get("gloryHistory") : nullptr; list && list->type == Json::Array) {
		k.gloryKnown = true;
		for (const Json &p : list->arr) {
			const Json *glory = p.type == Json::Object ? p.Get("glory") : nullptr;
			if (!glory || glory->type != Json::Number) continue;
			k.gloryHistory.push_back({p.GetInt64("at"), std::max(0, static_cast<int>(glory->num))});
		}
	}
	return k;
}

std::string OptionValue(const std::string &text, const char *label)
{
	const std::string prefix = std::string(label) + ": ";
	for (size_t a = 0; a < text.size();) {
		size_t b = text.find('\n', a);
		if (b == std::string::npos) b = text.size();
		if (text.compare(a, prefix.size(), prefix) == 0) return Trim(text.substr(a + prefix.size(), b - a - prefix.size()));
		a = b + 1;
	}
	return std::string();
}

}

std::string LeagueBaseUrl(const std::string &configured)
{
	std::string s = Trim(configured);
	while (!s.empty() && s.back() == '/') s.pop_back();
	return AllowedUrl(s, Lower(s)) ? s : kLeagueDefaultUrl;
}

bool LeagueUrlIsDefault(const std::string &base)
{
	return Lower(base) == kLeagueDefaultUrl;
}

LeagueTier LeagueTierFromId(const std::string &id)
{
	const std::string f = Folded(id);
	for (const TierRow &r : kTiers) {
		if (f == r.id || f == r.english) return r.tier;
	}
	return LeagueTier::None;
}

LeagueTier LeagueTierFromJson(const Json *v)
{
	if (!v) return LeagueTier::None;
	if (v->type == Json::Number) {
		const int n = static_cast<int>(v->num);
		return n >= 1 && n <= kLeagueTierCount ? static_cast<LeagueTier>(n) : LeagueTier::None;
	}
	if (v->type == Json::String) {
		const std::string s = Trim(v->str);
		if (!s.empty() && isdigit(static_cast<unsigned char>(s[0]))) {
			Json n = Json::MakeNumber(atoi(s.c_str()));
			return LeagueTierFromJson(&n);
		}
		return LeagueTierFromId(s);
	}
	if (v->type == Json::Object) return LeagueTierFromJson(v->Get("id"));
	return LeagueTier::None;
}

const char *LeagueTierServerId(LeagueTier t)
{
	for (const TierRow &r : kTiers) {
		if (r.tier == t) return r.english;
	}
	return "";
}

const char *LeagueTierName(LeagueTier t)
{
	for (const TierRow &r : kTiers) {
		if (r.tier == t) return r.name;
	}
	return "Unranked";
}

bool LeagueTierHasDivisions(LeagueTier t)
{
	return t >= LeagueTier::Recruit && t <= LeagueTier::Legate;
}

int LeagueTierGloryFrom(LeagueTier t)
{
	if (!LeagueTierHasDivisions(t)) return -1;
	return (static_cast<int>(t) - 1) * 300;
}

int LeagueDivisionFromJson(const Json *v)
{
	if (!v) return 0;
	int n = 0;
	if (v->type == Json::Number) n = static_cast<int>(v->num);
	else if (v->type == Json::String) {
		const std::string s = Trim(v->str);
		if (s == "I" || s == "i") n = 1;
		else if (s == "II" || s == "ii") n = 2;
		else if (s == "III" || s == "iii") n = 3;
		else n = atoi(s.c_str());
	}
	return n >= 1 && n <= 3 ? n : 0;
}

int LeagueDivisionOf(LeagueTier tier, const Json *v)
{
	return LeagueTierHasDivisions(tier) ? LeagueDivisionFromJson(v) : 0;
}

std::string LeagueDivisionText(int division)
{
	switch (division) {
	case 1: return "I";
	case 2: return "II";
	case 3: return "III";
	default: return std::string();
	}
}

std::string LeagueRankText(const std::string &tierName, int division)
{
	const std::string d = LeagueDivisionText(division);
	return d.empty() ? tierName : tierName + " " + d;
}

int LeagueDivisionIndex(int glory)
{
	return std::min(kLeagueDivisionCount - 1, std::max(0, glory) / 100);
}

LeagueTier LeagueIndexTier(int index)
{
	index = std::min(kLeagueDivisionCount - 1, std::max(0, index));
	return static_cast<LeagueTier>(static_cast<int>(LeagueTier::Recruit) + index / 3);
}

int LeagueIndexDivision(int index)
{
	index = std::min(kLeagueDivisionCount - 1, std::max(0, index));
	return 3 - index % 3;
}

LeagueMetal LeagueMetalFromId(const std::string &id)
{
	const std::string s = Lower(Trim(id));
	if (s == "gold") return LeagueMetal::Gold;
	if (s == "silver") return LeagueMetal::Silver;
	if (s == "bronze") return LeagueMetal::Bronze;
	if (s == "season") return LeagueMetal::Season;
	return LeagueMetal::None;
}

LeagueBadge LeagueBadgeFromJson(const Json *v)
{
	LeagueBadge b;
	if (!v || v->type != Json::Object) return b;
	const std::string kind = Lower(v->GetString("kind"));
	b.id = v->GetIdText("id");
	b.tier = LeagueTierFromJson(v->Get("tier"));
	b.division = LeagueDivisionFromJson(v->Get("division"));
	if (kind == "rank") {
		if (b.tier == LeagueTier::None) b.tier = LeagueTierFromId(b.id);
		b.kind = b.tier == LeagueTier::None ? LeagueBadgeKind::None : LeagueBadgeKind::Rank;
	}
	else if (kind == "season") {
		b.kind = LeagueBadgeKind::Season;
		b.founder = FounderTier(v->Get("tier"));
	}
	else if (kind == "trophy") {
		b.kind = LeagueBadgeKind::Trophy;
		const Json *metal = v->Get("tier");
		b.metal = metal && metal->type == Json::String ? LeagueMetalFromId(metal->str) : LeagueMetal::None;
		if (b.metal == LeagueMetal::None) b.metal = LeagueMetal::Gold;
		b.tier = LeagueTier::None;
		b.count = std::max(0, v->GetInt("count"));
	}
	b.season = v->GetInt("season");
	b.title = v->GetString("title");
	if (!LeagueTierHasDivisions(b.tier)) b.division = 0;
	if (b.kind == LeagueBadgeKind::None) b = LeagueBadge();
	return b;
}

LeagueScale LeagueScaleOf(bool testSeason)
{
	return testSeason ? LeagueScale{20, 40, 10, 1500} : LeagueScale{25, 50, 13, 1600};
}

LeagueFrame LeagueFrameFromJson(const Json *v)
{
	LeagueFrame f;
	if (!v) return f;
	if (v->type != Json::Object) {
		f.season = SeasonNumber(v);
		return f;
	}
	f.season = SeasonNumber(v->Get("season"));
	if (f.season < 0) return LeagueFrame();
	f.tier = LeagueTierFromJson(v->Get("tier"));
	if (f.tier == LeagueTier::None) f.tier = LeagueTierFromJson(v->Get("peakTier"));
	f.founder = f.tier == LeagueTier::None && FounderTier(v->Get("tier"));
	if (f.tier != LeagueTier::None && !LeagueTierHasDivisions(f.tier)) f.place = std::max(0, v->GetInt("place"));
	f.seasonName = v->GetString("seasonName", v->GetString("name"));
	return f;
}

LeaguePeak LeaguePeakFromJson(const Json *v)
{
	LeaguePeak p;
	if (!v) return p;
	if (v->type == Json::Number) {
		p.place = std::max(0, static_cast<int>(v->num));
		p.present = p.place > 0;
		return p;
	}
	if (v->type != Json::Object) return p;
	p.present = true;
	p.glory = std::max(0, v->GetInt("glory"));
	p.place = std::max(0, v->GetInt("place"));
	p.tier = LeagueTierFromJson(v->Get("tier"));
	p.division = LeagueDivisionOf(p.tier, v->Get("division"));
	return p;
}

LeagueGloryAxis LeagueGloryAxisOf(const std::vector<LeagueGloryPoint> &points)
{
	LeagueGloryAxis a;
	if (points.empty()) return a;
	int lo = points[0].glory, hi = points[0].glory;
	for (const LeagueGloryPoint &p : points) {
		lo = std::min(lo, p.glory);
		hi = std::max(hi, p.glory);
	}
	// A little room around the line, so that a flat season does not lie on the axis.
	lo = std::max(0, lo - 10);
	hi += 10;
	static const int steps[] = {10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 2500, 5000};
	a.step = steps[sizeof(steps) / sizeof(steps[0]) - 1];
	for (int s : steps) {
		if (((hi / s + 1) * s - lo / s * s) / s <= 5) {
			a.step = s;
			break;
		}
	}
	a.low = lo / a.step * a.step;
	a.high = (hi / a.step + 1) * a.step;
	return a;
}

ClanRole ClanRoleFrom(const std::string &s)
{
	return s == "leader" ? ClanRole::Leader : s == "officer" ? ClanRole::Officer : s == "member" ? ClanRole::Member : ClanRole::None;
}

ClanMark ClanMarkFromJson(const Json *v)
{
	ClanMark m;
	if (!v || v->type != Json::Object) return m;
	m.id = std::max(0, v->GetInt("id"));
	m.tag = v->GetString("tag");
	m.name = v->GetString("name");
	m.emblem = v->GetString("emblem");
	m.role = ClanRoleFrom(v->GetString("role"));
	m.showTag = v->GetBool("showTag");
	return m;
}

bool LeagueParsePlayersLookup(const Json &j, std::map<uint64_t, LeagueLookupEntry> &out)
{
	const Json *list = &j;
	if (const Json *players = j.Get("players"); players && players->type == Json::Object) list = players;
	if (list->type != Json::Object) return false;
	for (const auto &kv : list->obj) {
		const uint64_t id = _strtoui64(kv.first.c_str(), nullptr, 10);
		if (!id || kv.second.type != Json::Object) continue;
		LeagueLookupEntry e;
		if (const Json *p = kv.second.Get("patron"); p && p->type == Json::Object) {
			e.patronTier = p->GetString("tier");
			e.patronPlace = p->GetInt("place");
		}
		e.badge = LeagueBadgeFromJson(kv.second.Get("badge"));
		e.frame = LeagueFrameFromJson(kv.second.Get("frame"));
		e.linked = kv.second.GetBool("linked");
		e.clan = ClanMarkFromJson(kv.second.Get("clan"));
		out[id] = e;
	}
	return true;
}

LeagueMastery LeagueMasteryFromJson(const Json *v)
{
	LeagueMastery m;
	if (!v || v->type != Json::Object) return m;
	m.present = true;
	m.level = std::max(0, std::min(kLeagueMasteryTop, v->GetInt("level")));
	m.master = m.Top() ? std::max(1, v->GetInt("master", 1)) : 0;
	m.wins = std::max(0, v->GetInt("wins"));
	m.levelWins = std::max(0, v->GetInt("levelWins"));
	const Json *next = v->Get("nextWins");
	m.nextWins = !next || next->type != Json::Number ? -1 : std::max(m.levelWins, static_cast<int>(next->num));
	return m;
}

const char *LeagueMasteryName(int level)
{
	static const char *const kNames[kLeagueMasteryTop + 1] = {"Novice", "Apprentice", "Veteran", "Expert", "Master"};
	return kNames[std::max(0, std::min(kLeagueMasteryTop, level))];
}

int LeagueMasteryWins(int level)
{
	static const int kWins[kLeagueMasteryTop + 1] = {0, 3, 10, 25, 50};
	return kWins[std::max(0, std::min(kLeagueMasteryTop, level))];
}

float LeagueMasteryProgress(const LeagueMastery &m)
{
	if (m.nextWins < 0) return 1.0f;
	const int span = m.nextWins - m.levelWins;
	if (span <= 0) return 0.0f;
	return std::max(0.0f, std::min(1.0f, static_cast<float>(m.wins - m.levelWins) / static_cast<float>(span)));
}

int LeagueMasteryWinsLeft(const LeagueMastery &m)
{
	return m.nextWins < 0 ? 0 : std::max(0, m.nextWins - m.wins);
}

LeagueMasteryChange LeagueMasteryChangeFromJson(const Json *v)
{
	LeagueMasteryChange c;
	if (!v || v->type != Json::Object) return c;
	c.civ = Trim(v->GetString("civ"));
	if (c.civ.empty()) return c;
	c.present = true;
	c.mastery = LeagueMasteryFromJson(v);
	c.levelBefore = std::max(0, std::min(c.mastery.level, v->GetInt("levelBefore", c.mastery.level)));
	c.masterBefore = c.levelBefore < c.mastery.level ? 0 : std::max(0, std::min(c.mastery.master, v->GetInt("masterBefore", c.mastery.master)));
	return c;
}

std::vector<LeagueCupTitle> LeagueParseCupTitles(const Json *v)
{
	std::vector<LeagueCupTitle> out;
	if (!v || v->type != Json::Array) return out;
	for (const Json &t : v->arr) {
		if (t.type != Json::Object || Trim(t.GetString("name")).empty()) continue;
		LeagueCupTitle x;
		x.kind = t.GetString("kind");
		x.name = Trim(t.GetString("name"));
		if (const Json *cup = t.Get("tournament"); cup && cup->type == Json::Object) x.cupName = cup->GetString("name");
		const Json *season = t.Get("season");
		x.season = season && season->type == Json::Number ? static_cast<int>(season->num) : -1;
		out.push_back(x);
	}
	return out;
}

bool LeagueParseMe(const Json &j, LeagueMe &out)
{
	if (j.type != Json::Object) return false;
	out = LeagueMe();
	out.steamId = j.GetIdText("steamId");
	out.name = j.GetString("name");
	// The duel's best, streak and placement may also come beside `ranked`, from a server before the 2v2; the 2v2's only inside.
	out.ranked = RankedOf(j, "ranked", "1v1", true);
	out.ranked2v2 = RankedOf(j, "ranked2v2", "2v2", false);
	if (const Json *queues = j.Get("queues"); queues && queues->type == Json::Array) {
		for (const Json &q : queues->arr) {
			if (q.type == Json::String && !q.str.empty()) out.queues.push_back(Lower(Trim(q.str)));
		}
	}
	if (const Json *list = j.Get("rewards"); list && list->type == Json::Array) {
		for (const Json &r : list->arr) {
			if (r.type == Json::Object && SeasonNumber(r.Get("season")) >= 0) out.rewards.push_back(RewardOf(r));
		}
	}
	if (const Json *c = j.Get("ceremony"); c && c->type == Json::Object && SeasonNumber(c->Get("season")) >= 0) {
		LeagueCeremony &cer = out.ceremony;
		cer.present = true;
		cer.reward = RewardOf(*c);
		cer.wins = std::max(0, c->GetInt("wins"));
		cer.losses = std::max(0, c->GetInt("losses"));
		cer.finalTier = LeagueTierFromJson(c->Get("finalTier"));
		cer.finalDivision = LeagueDivisionOf(cer.finalTier, c->Get("finalDivision"));
	}
	if (const Json *e = j.Get("equipped"); e && e->type == Json::Object) {
		out.equippedFrame = SeasonNumber(e->Get("frame"));
		out.equippedTitle = SeasonNumber(e->Get("title"));
	}
	if (const Json *h = j.Get("hidden"); h && h->type == Json::Object) {
		out.hidden.known = true;
		out.hidden.patron = h->GetBool("patron");
		out.hidden.clan = h->GetBool("clan");
		out.hidden.tagKnown = h->Get("tag") != nullptr;
		out.hidden.tag = h->GetBool("tag", true);
		if (const Json *laurel = h->Get("laurel"); laurel && laurel->type == Json::Object) {
			out.hidden.patronTier = laurel->GetString("tier");
			out.hidden.patronPlace = std::max(0, laurel->GetInt("place"));
		}
		out.hidden.mark = ClanMarkFromJson(h->Get("mark"));
	}
	out.queueBanUntil = j.GetInt64("queueBanUntil");
	if (const Json *ban = j.Get("ban"); ban && ban->type == Json::Object) {
		out.ban.until = ban->GetInt64("until");
		out.ban.kind = Lower(ban->GetString("kind"));
		out.ban.reason = ban->GetString("reason");
	}
	if (!out.ban.until) out.ban.until = out.queueBanUntil;
	if (!out.queueBanUntil) out.queueBanUntil = out.ban.until;
	out.badge = LeagueBadgeFromJson(j.Get("badge"));
	if (const Json *b = j.Get("badge"); b && b->type == Json::Object) {
		out.badgeKind = Lower(b->GetString("kind"));
		out.badgeId = b->GetIdText("id");
	}
	if (const Json *list = j.Get("badges"); list && list->type == Json::Array) {
		for (const Json &b : list->arr) {
			const LeagueBadge badge = LeagueBadgeFromJson(&b);
			if (badge.Shown()) out.badges.push_back(badge);
		}
	}
	if (const Json *list = j.Get("mastery"); list && list->type == Json::Array) {
		out.masteryKnown = true;
		for (const Json &c : list->arr) {
			if (c.type != Json::Object || Trim(c.GetString("civ")).empty()) continue;
			LeagueCivMastery m;
			m.civ = Trim(c.GetString("civ"));
			m.games = std::max(0, c.GetInt("games"));
			m.mastery = LeagueMasteryFromJson(&c);
			if (const Json *s = c.Get("season"); s && s->type == Json::Object) {
				m.seasonGames = std::max(0, s->GetInt("games"));
				m.seasonWins = std::max(0, std::min(m.seasonGames, s->GetInt("wins")));
			}
			out.mastery.push_back(m);
		}
	}
	out.cupTitles = LeagueParseCupTitles(j.Get("cupTitles"));
	if (const Json *r = j.Get("recap"); r && r->type == Json::Object && SeasonNumber(r->Get("season")) >= 0) {
		LeagueRecap &rc = out.recap;
		rc.present = true;
		rc.season = SeasonNumber(r->Get("season"));
		rc.name = r->GetString("name");
		rc.queue = r->GetString("queue", "1v1");
		rc.games = std::max(0, r->GetInt("games"));
		rc.wins = std::max(0, r->GetInt("wins"));
		rc.losses = std::max(0, r->GetInt("losses"));
		rc.rewarded = r->GetBool("rewarded");
		rc.frame = r->GetBool("frame");
		if (const Json *miss = r->Get("missing"); miss && miss->type == Json::Object) {
			if (const Json *v = miss->Get("vexillum"); v && v->type == Json::Object) {
				rc.vexGames = std::max(0, v->GetInt("games"));
				rc.vexWins = std::max(0, v->GetInt("wins"));
			}
			if (const Json *f = miss->Get("frame"); f && f->type == Json::Object) {
				rc.frameGames = std::max(0, f->GetInt("games"));
				rc.frameWins = std::max(0, f->GetInt("wins"));
			}
		}
	}
	if (const Json *list = j.Get("cups"); list && list->type == Json::Array) {
		out.cupsKnown = true;
		for (const Json &c : list->arr) {
			if (c.type != Json::Object) continue;
			LeagueCup cup;
			cup.id = c.GetInt64("id");
			cup.name = Trim(c.GetString("name"));
			if (!cup.id || cup.name.empty()) continue;
			const Json *official = c.Get("official");
			cup.official = official && official->type == Json::Bool && official->b;
			cup.mode = Lower(c.GetString("mode")) == "2v2" ? "2v2" : "1v1";
			cup.format = Lower(c.GetString("format"));
			cup.season = SeasonNumber(c.Get("season"));
			cup.finishedAt = c.GetInt64("finishedAt");
			cup.placement = std::max(0, c.GetInt("placement"));
			cup.entries = std::max(0, c.GetInt("entries"));
			out.cups.push_back(cup);
		}
	}
	return true;
}

bool LeagueParseLinkStart(const Json &j, LeagueLinkCode &out)
{
	out = LeagueLinkCode();
	out.code = j.GetString("code");
	out.pollToken = j.GetString("pollToken");
	out.url = j.GetString("url");
	out.steamUrl = j.GetString("steamUrl");
	out.expiresAt = j.GetInt64("expiresAt");
	return !out.code.empty() && !out.pollToken.empty();
}

std::string LeagueSteamLinkUrl(const std::string &steamUrl, const std::string &base)
{
	static const char kPath[] = "/v1/link/steam?";
	const std::string s = Trim(steamUrl);
	if (s.empty() || !CleanUrl(s) || LeagueBaseUrl(base) != base) return std::string();
	// The same scheme, host and port as the server, compared without case, and then its page; nothing else after the address.
	if (s.size() <= base.size() || Lower(s.substr(0, base.size())) != Lower(base)) return std::string();
	if (s.compare(base.size(), strlen(kPath), kPath) != 0 || s.find('#') != std::string::npos) return std::string();
	return s;
}

bool LeagueOfferLinkNow(bool linked, bool linking, bool steamReady, bool offeredThisSession, bool declined)
{
	return !linked && !linking && steamReady && !offeredThisSession && !declined;
}

LeagueLinkPoll LeagueParseLinkPoll(int httpStatus, const Json &j)
{
	LeagueLinkPoll p;
	if (httpStatus == 410) {
		p.status = LeaguePollStatus::Expired;
		return p;
	}
	const std::string status = Lower(j.GetString("status"));
	if (status == "pending") p.status = LeaguePollStatus::Pending;
	else if (status == "expired") p.status = LeaguePollStatus::Expired;
	else if (status == "linked") {
		p.gameToken = j.GetString("gameToken");
		p.steamId = j.GetIdText("steamId");
		p.name = j.GetString("name");
		p.status = p.gameToken.empty() ? LeaguePollStatus::Unknown : LeaguePollStatus::Linked;
	}
	return p;
}

std::string LeagueCodeDisplay(const std::string &code)
{
	std::string clean;
	for (unsigned char c : code) {
		if (isalnum(c)) clean += static_cast<char>(toupper(c));
	}
	if (clean.size() == 8) return clean.substr(0, 4) + "-" + clean.substr(4);
	return clean;
}

std::string LeagueUrlDisplay(const std::string &url)
{
	std::string s = Trim(url.empty() ? std::string(kLeagueLinkPage) : url);
	if (const size_t scheme = s.find("://"); scheme != std::string::npos) s = s.substr(scheme + 3);
	if (Lower(s).compare(0, 4, "www.") == 0) s = s.substr(4);
	s = s.substr(0, s.find_first_of("?#"));
	while (!s.empty() && s.back() == '/') s.pop_back();
	return s;
}

std::string LeagueBrowserUrl(const std::string &url)
{
	const std::string s = Trim(url);
	return AllowedUrl(s, Lower(s)) ? s : kLeagueLinkPage;
}

std::string LeagueMatchKey(uint64_t lobby, int64_t startedAtMs)
{
	return std::to_string(lobby) + ":" + std::to_string(startedAtMs);
}

const char *LeagueMatchKindId(LeagueMatchKind k)
{
	switch (k) {
	case LeagueMatchKind::Ranked: return "ranked";
	case LeagueMatchKind::Tournament: return "tournament";
	case LeagueMatchKind::Clan: return "clan";
	default: return "normal";
	}
}

bool LeagueParseRoomTag(const std::string &tag, LeagueMatchKind &kind, int64_t &matchId)
{
	const size_t colon = tag.find(':');
	if (colon == std::string::npos) return false;
	const std::string what = Lower(Trim(tag.substr(0, colon))), number = Trim(tag.substr(colon + 1));
	if (number.empty() || number.find_first_not_of("0123456789") != std::string::npos || number.size() > 15) return false;
	const int64_t id = _atoi64(number.c_str());
	if (id <= 0) return false;
	if (what == "ranked") kind = LeagueMatchKind::Ranked;
	else if (what == "tournament") kind = LeagueMatchKind::Tournament;
	else if (what == "clan") kind = LeagueMatchKind::Clan;
	else return false;
	matchId = id;
	return true;
}

bool LeagueRoomListed(const std::string &tag, bool playing, bool watchable)
{
	LeagueMatchKind kind = LeagueMatchKind::Normal;
	int64_t matchId = 0;
	return !LeagueParseRoomTag(tag, kind, matchId) || (playing && watchable);
}

LeagueMapFacts LeagueMapFromOptions(const std::string &optionsText, const std::string &lobbyMap)
{
	LeagueMapFacts m;
	const std::string scenario = OptionValue(optionsText, "Scenario"), type = OptionValue(optionsText, "Map type");
	m.size = OptionValue(optionsText, "Map size");
	if (!scenario.empty()) {
		m.name = scenario;
		m.type = "scenario";
	}
	else {
		m.name = !type.empty() ? type : Trim(lobbyMap);
		m.type = type;
	}
	return m;
}

Json LeagueReportJson(const LeagueReport &r)
{
	Json o = Json::MakeObject();
	o.Set("key", Json::MakeString(r.key));
	o.Set("kind", Json::MakeString(LeagueMatchKindId(r.kind)));
	if (r.kind != LeagueMatchKind::Normal && r.matchId > 0) o.Set("matchId", Json::MakeNumber(static_cast<double>(r.matchId)));
	Json map = Json::MakeObject();
	map.Set("name", Json::MakeString(r.map.name));
	map.Set("type", Json::MakeString(r.map.type));
	map.Set("size", Json::MakeString(r.map.size));
	o.Set("map", map);
	o.Set("contentKey", Json::MakeString(r.contentKey));
	o.Set("startedAt", Json::MakeNumber(static_cast<double>(r.startedAt)));
	o.Set("durationMs", Json::MakeNumber(r.durationMs));
	o.Set("endedBy", Json::MakeString(r.endedBy));
	o.Set("dropAtMs", r.dropAtMs >= 0 ? Json::MakeNumber(static_cast<double>(r.dropAtMs)) : Json());
	Json players = Json::MakeArray();
	for (const LeagueReportPlayer &p : r.players) {
		Json e = Json::MakeObject();
		e.Set("steamId", Json::MakeString(p.steamId));
		e.Set("name", Json::MakeString(p.name));
		e.Set("team", Json::MakeNumber(p.team));
		e.Set("civ", Json::MakeString(p.civ));
		e.Set("result", Json::MakeString(p.result));
		e.Set("leftAtMs", p.leftAtMs >= 0 ? Json::MakeNumber(static_cast<double>(p.leftAtMs)) : Json());
		players.arr.push_back(e);
	}
	o.Set("players", players);
	Json hashes = Json::MakeArray();
	for (uint32_t h : r.hashes) hashes.arr.push_back(Json::MakeNumber(h));
	o.Set("hashes", hashes);
	if (r.ai >= 0) o.Set("ai", Json::MakeNumber(r.ai));
	if (r.stats.type == Json::Object) o.Set("stats", r.stats);
	return o;
}

void LeagueCheckpoints::Add(uint32_t tick, uint32_t hash)
{
	if (any_ && tick < lastTick_) Clear();
	any_ = true;
	lastTick_ = tick;
	if (tick == 0 || tick % kEvery != 0) return;
	const size_t index = tick / kEvery - 1;
	if (index >= kMax) return;
	if (hashes_.size() <= index) {
		hashes_.resize(index + 1, 0);
		have_.resize(index + 1, false);
	}
	hashes_[index] = hash;
	have_[index] = true;
}

std::vector<uint32_t> LeagueCheckpoints::Hashes() const
{
	std::vector<uint32_t> out;
	for (size_t i = 0; i < hashes_.size() && have_[i]; i++) out.push_back(hashes_[i]);
	return out;
}

void LeagueCheckpoints::Clear()
{
	hashes_.clear();
	have_.clear();
	lastTick_ = 0;
	any_ = false;
}

namespace {

// A ranked 2v2: a team stands while one of its humans is still in the game, whatever the AI of one who dropped does.
LeagueOutcome ResolveTeam(std::vector<LeagueSeat> seats, bool desync)
{
	LeagueOutcome out;
	auto standing = [&seats]() {
		std::set<int> teams;
		for (const LeagueSeat &s : seats) {
			if (s.human && s.state == 1 && !s.left) teams.insert(s.team);
		}
		return teams;
	};
	std::set<int> winners;
	for (const LeagueSeat &s : seats) {
		if (s.state == 3) winners.insert(s.team);
	}
	if (winners.empty() && !desync) {
		std::set<int> up = standing();
		if (up.size() != 1) {
			for (LeagueSeat &s : seats) {
				if (s.local && s.state == 1 && !s.left) {
					s.left = true;
					out.localLeft = true;
				}
			}
			up = standing();
		}
		if (up.size() == 1) winners = up;
	}
	bool loserLeft = false, loserSurrendered = false;
	for (const LeagueSeat &s : seats) {
		const bool won = !s.left && winners.count(s.team) != 0;
		out.results.push_back(s.left ? "left" : won ? "win" : "loss");
		const bool loser = !winners.count(s.team);
		loserLeft = loserLeft || (s.left && loser && !s.local);
		loserSurrendered = loserSurrendered || (s.surrendered && loser);
	}
	const bool decidedByGame = std::any_of(seats.begin(), seats.end(), [](const LeagueSeat &s) { return s.state == 3; });
	if (desync) out.endedBy = "desync";
	else if (loserSurrendered) out.endedBy = "surrender";
	else if (winners.empty() || out.localLeft) out.endedBy = "disconnect";
	else if (!decidedByGame && loserLeft) out.endedBy = "opponent_left";
	else out.endedBy = "victory";
	return out;
}

}

LeagueOutcome LeagueResolve(const std::vector<LeagueSeat> &input, bool desync, const LeagueDropRules &rules)
{
	if (rules.team) return ResolveTeam(input, desync);
	std::vector<LeagueSeat> seats = input;
	LeagueOutcome out;
	auto standing = [&seats]() {
		std::set<int> teams;
		for (const LeagueSeat &s : seats) {
			if (s.state == 1 && !s.left) teams.insert(s.team);
		}
		return teams;
	};
	std::set<int> winners;
	bool otherLeft = false;
	for (const LeagueSeat &s : seats) {
		if (s.state == 3) winners.insert(s.team);
		otherLeft = otherLeft || (s.left && !s.local);
	}
	if (winners.empty() && !desync) {
		std::set<int> up = standing();
		if (up.size() != 1) {
			for (LeagueSeat &s : seats) {
				if (s.local && s.state == 1 && !s.left) {
					s.left = true;
					out.localLeft = true;
				}
			}
			up = standing();
		}
		if (up.size() == 1) winners = up;
	}
	bool anyLeft = false, loserSurrendered = false;
	for (const LeagueSeat &s : seats) {
		const bool won = !s.left && winners.count(s.team) != 0;
		out.results.push_back(s.left ? "left" : won ? "win" : "loss");
		anyLeft = anyLeft || s.left;
		loserSurrendered = loserSurrendered || (s.surrendered && !winners.count(s.team));
	}
	if (desync) out.endedBy = "desync";
	else if (loserSurrendered) out.endedBy = "surrender";
	else if (rules.ranked && otherLeft && !out.localLeft) out.endedBy = "opponent_left";
	else if (anyLeft || winners.empty()) out.endedBy = "disconnect";
	else out.endedBy = "victory";
	return out;
}

std::vector<LeagueReportPlayer> LeagueReportPlayers(const std::vector<LeagueSeat> &seats, const LeagueOutcome &outcome)
{
	std::vector<size_t> order;
	std::set<int> teams;
	for (size_t i = 0; i < seats.size(); i++) {
		if (!seats[i].steamId) continue;
		order.push_back(i);
		teams.insert(seats[i].team);
	}
	std::sort(order.begin(), order.end(), [&seats](size_t a, size_t b) { return seats[a].index < seats[b].index; });
	std::vector<LeagueReportPlayer> out;
	for (size_t i : order) {
		const LeagueSeat &s = seats[i];
		LeagueReportPlayer p;
		p.steamId = std::to_string(s.steamId);
		p.name = s.name;
		p.civ = s.civ;
		p.team = static_cast<int>(std::distance(teams.begin(), teams.find(s.team))) + 1;
		p.result = i < outcome.results.size() ? outcome.results[i] : "loss";
		if (p.result == "left" || !s.local) p.leftAtMs = s.leftAtMs;
		out.push_back(p);
	}
	return out;
}

std::string LeagueQueueEncode(const std::vector<LeagueQueuedReport> &queue)
{
	Json list = Json::MakeArray();
	for (const LeagueQueuedReport &q : queue) {
		Json e = Json::MakeObject();
		e.Set("steamId", Json::MakeString(q.steamId));
		e.Set("tries", Json::MakeNumber(q.tries));
		e.Set("createdAt", Json::MakeNumber(static_cast<double>(q.createdAt)));
		e.Set("nextAt", Json::MakeNumber(static_cast<double>(q.nextAt)));
		e.Set("report", q.body);
		list.arr.push_back(e);
	}
	return list.Dump(1);
}

std::vector<LeagueQueuedReport> LeagueQueueDecode(const std::string &text)
{
	std::vector<LeagueQueuedReport> out;
	Json list;
	if (!Json::Parse(text, list) || list.type != Json::Array) return out;
	for (const Json &e : list.arr) {
		const Json *body = e.Get("report");
		if (e.type != Json::Object || !body || body->type != Json::Object || body->GetString("key").empty()) continue;
		LeagueQueuedReport q;
		q.steamId = e.GetString("steamId");
		q.tries = e.GetInt("tries");
		q.createdAt = e.GetInt64("createdAt");
		q.nextAt = e.GetInt64("nextAt");
		q.body = *body;
		if (!q.steamId.empty()) out.push_back(q);
	}
	return out;
}

void LeagueQueueAdd(std::vector<LeagueQueuedReport> &queue, const LeagueQueuedReport &item)
{
	const std::string key = item.body.GetString("key");
	queue.erase(std::remove_if(queue.begin(), queue.end(),
					[&](const LeagueQueuedReport &q) { return q.steamId == item.steamId && q.body.GetString("key") == key; }),
		queue.end());
	queue.push_back(item);
	if (queue.size() > kLeagueQueueMax) queue.erase(queue.begin(), queue.begin() + (queue.size() - kLeagueQueueMax));
}

size_t LeagueQueueReturned(std::vector<LeagueQueuedReport> &queue, const std::string &steamId, LeagueMatchKind kind, int64_t matchId, const std::string &key)
{
	const size_t before = queue.size();
	queue.erase(std::remove_if(queue.begin(), queue.end(),
					[&](const LeagueQueuedReport &q) {
						if (q.steamId != steamId || q.body.GetString("endedBy") != "disconnect") return false;
						if (kind == LeagueMatchKind::Ranked) return q.body.GetString("kind") == "ranked" && q.body.GetInt64("matchId") == matchId;
						return q.body.GetString("key") == key;
					}),
		queue.end());
	return before - queue.size();
}

size_t LeagueQueuePrune(std::vector<LeagueQueuedReport> &queue, int64_t nowMs)
{
	const size_t before = queue.size();
	queue.erase(std::remove_if(queue.begin(), queue.end(), [nowMs](const LeagueQueuedReport &q) { return nowMs - q.createdAt > kLeagueQueueKeepMs; }),
		queue.end());
	return before - queue.size();
}

int64_t LeagueRetryDelayMs(int tries)
{
	const int64_t kFirst = 30000, kLongest = 30 * 60 * 1000;
	const int shift = std::max(0, std::min(tries - 1, 10));
	return std::min(kLongest, kFirst << shift);
}
