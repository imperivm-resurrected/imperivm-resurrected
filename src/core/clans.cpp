// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/clans.h"

#include <algorithm>
#include <cmath>

#include "core/clanemblem_data.h"

namespace {

template <class T, class F> void Each(const Json &j, const char *key, std::vector<T> &out, F read)
{
	const Json *list = j.Get(key);
	if (!list || list->type != Json::Array) return;
	for (const Json &v : list->arr) {
		T item;
		if (v.type == Json::Object && read(v, item)) out.push_back(item);
	}
}

bool ReadRow(const Json &v, ClanRow &r)
{
	static_cast<ClanMark &>(r) = ClanMarkFromJson(&v);
	r.place = std::max(0, v.GetInt("place"));
	r.members = std::max(0, v.GetInt("members"));
	r.active = std::max(0, v.GetInt("active"));
	r.points = std::max(0, v.GetInt("points"));
	r.wins = std::max(0, v.GetInt("wins"));
	r.losses = std::max(0, v.GetInt("losses"));
	r.level = std::max(0, v.GetInt("level"));
	r.xp = std::max(0, v.GetInt("xp"));
	r.provinces = std::max(0, v.GetInt("provinces"));
	r.frame = ClanFrameFrom(v.GetString("frame"));
	r.backdrop = ClanPrizeLevel(ClanLook::Backdrop, v.GetString("backdrop"));
	r.ink = ClanPrizeLevel(ClanLook::Ink, v.GetString("ink"));
	r.metal = ClanPrizeLevel(ClanLook::Metal, v.GetString("metal"));
	r.join = ClanJoinFrom(v.GetString("join"));
	return r.Shown();
}

bool ReadPage(const Json *v, ClanPage &out)
{
	out = ClanPage();
	if (!v || v->type != Json::Object || !ReadRow(*v, out.row)) return false;
	Each(*v, "members", out.members, [](const Json &m, ClanMember &o) {
		o.steamId = m.GetIdText("steamId");
		o.name = m.GetString("name");
		o.role = std::max(ClanRole::Member, ClanRoleFrom(m.GetString("role")));
		o.glory = m.GetInt("glory", -1);
		o.counts = m.GetBool("counts");
		o.seenDay = std::max(0, m.GetInt("seenDay"));
		o.joinedAt = m.GetInt64("joinedAt");
		return !o.steamId.empty();
	});
	out.row.members = static_cast<int>(out.members.size());
	out.about = v->GetString("about");
	out.levelFrom = v->GetInt("levelFrom");
	out.levelTo = v->GetInt("levelTo");
	out.champion = v->GetBool("champion");
	out.createdAt = v->GetInt64("createdAt");
	Each(*v, "seasons", out.seasons, [](const Json &s, ClanSeason &o) {
		o.season = s.GetInt("season");
		o.place = s.GetInt("place");
		o.points = s.GetInt("points");
		return o.place > 0;
	});
	Each(*v, "battles", out.battles, [](const Json &b, ClanBattle &o) {
		o.id = b.GetInt64("id");
		o.at = b.GetInt64("at");
		o.won = b.GetBool("won");
		o.counted = b.GetBool("counted", true);
		o.challenge = b.GetInt64("challenge") > 0;
		o.size = b.GetInt("size");
		o.durationMs = static_cast<uint32_t>(std::max<int64_t>(0, b.GetInt64("durationMs")));
		o.map = b.GetString("map");
		o.rival = ClanMarkFromJson(b.Get("rival"));
		return o.rival.Shown();
	});
	return true;
}

// The next letter of a UTF-8 text; empty for a byte that is none.
std::string Letter(const std::string &s, size_t &i)
{
	const unsigned char c = static_cast<unsigned char>(s[i]);
	const size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
	bool whole = n && i + n <= s.size();
	for (size_t k = 1; whole && k < n; k++) whole = (static_cast<unsigned char>(s[i + k]) & 0xc0) == 0x80;
	if (!whole) {
		i++;
		return std::string();
	}
	const std::string out = s.substr(i, n);
	i += n;
	return out;
}

int Rounded(double v, int low, int high)
{
	return static_cast<int>(std::lround(std::max<double>(low, std::min<double>(high, v))));
}

}

ClanJoin ClanJoinFrom(const std::string &s)
{
	return s == "open" ? ClanJoin::Open : s == "invite" ? ClanJoin::Invite : ClanJoin::Request;
}

const char *ClanJoinId(ClanJoin join)
{
	return join == ClanJoin::Open ? "open" : join == ClanJoin::Invite ? "invite" : "request";
}

const char *ClanRoleId(ClanRole role)
{
	return role == ClanRole::Leader ? "leader" : role == ClanRole::Officer ? "officer" : "member";
}

bool ParseClanBoard(const Json &j, ClanBoard &out)
{
	out = ClanBoard();
	const Json *rows = j.Get("rows");
	if (!rows || rows->type != Json::Array) return false;
	Each(j, "rows", out.rows, ReadRow);
	out.total = std::max(static_cast<int>(out.rows.size()), j.GetInt("total"));
	return true;
}

bool ParseClanPage(const Json &j, ClanPage &out)
{
	return ReadPage(j.Get("clan"), out);
}

bool ParseClanMine(const Json &j, ClanMine &out)
{
	out = ClanMine();
	if (j.type != Json::Object || !j.Get("clan")) return false;
	if (ReadPage(j.Get("clan"), out.clan)) {
		out.role = std::max(ClanRole::Member, ClanRoleFrom(j.GetString("role")));
		out.renameAt = j.Get("clan")->GetInt64("renameAt");
		if (const Json *defence = j.Get("clan")->Get("defence"); defence && defence->type == Json::Object) {
			out.defence = std::max(0, std::min(23, defence->GetInt("hour", 21)));
			out.defenceAt = defence->GetInt64("at");
		}
	}
	const auto asker = [](const Json &a, ClanAsker &o) {
		o.steamId = a.GetIdText("steamId");
		o.name = a.GetString("name");
		o.at = a.GetInt64("at");
		return !o.steamId.empty();
	};
	Each(j, "requests", out.requests, asker);
	Each(j, "invited", out.invited, asker);
	const auto invite = [](const Json &i, ClanInvite &o) {
		o.clan = ClanMarkFromJson(&i);
		o.members = i.GetInt("members");
		o.from = i.GetString("from");
		o.at = i.GetInt64("at");
		return o.clan.Shown();
	};
	Each(j, "invites", out.invites, invite);
	Each(j, "asked", out.asked, invite);
	Each(j, "challenges", out.challenges, [](const Json &c, ClanChallenge &o) {
		o.id = c.GetInt64("id");
		o.endsAt = c.GetInt64("endsAt");
		o.sent = c.GetBool("sent");
		const std::string status = c.GetString("status");
		o.on = status == "on";
		o.done = status == "done";
		o.size = c.GetInt("size");
		o.bestOf = c.GetInt("bestOf");
		o.wins = c.GetInt("wins");
		o.losses = c.GetInt("losses");
		o.rival = ClanMarkFromJson(c.Get("rival"));
		o.province = c.GetInt("province", -1);
		if (o.province >= kProvinces) o.province = -1;
		o.playAt = c.GetInt64("playAt");
		o.counted = c.GetBool("counted");
		o.outcome = c.GetString("outcome");
		if (const Json *times = c.Get("times")) {
			for (const Json &t : times->arr) {
				if (t.type == Json::Number) o.times.push_back(static_cast<int64_t>(t.num));
			}
		}
		Each(c, "people", o.people, [](const Json &p, ClanChallenge::Person &person) {
			person.steamId = p.GetIdText("steamId");
			const Json *going = p.Get("going");
			person.going = going && going->type == Json::Bool ? p.GetBool("going") : -1;
			person.here = p.GetBool("here");
			return !person.steamId.empty();
		});
		Each(c, "rivals", o.rivals, [](const Json &p, ClanAsker &rival) {
			rival.steamId = p.GetIdText("steamId");
			rival.name = p.GetString("name");
			return !rival.steamId.empty();
		});
		return o.id > 0 && o.rival.Shown() && (o.on || o.done || status == "sent");
	});
	ReadClanErrands(j.Get("errands"), out.errands);
	ReadClanPurse(j.Get("war"), out.war);
	out.mods = LeagueParseModsRule(j.Get("mods"));
	return true;
}

const ClanChallenge::Person *ClanChallenge::Of(const std::string &steamId) const
{
	for (const Person &p : people) {
		if (p.steamId == steamId) return &p;
	}
	return nullptr;
}

bool ClanCanRemove(ClanRole mine, ClanRole theirs)
{
	return mine == ClanRole::Leader ? theirs != ClanRole::Leader : mine == ClanRole::Officer && theirs == ClanRole::Member;
}

ClanCall ClanCallOf(const ClanAsk &a)
{
	const std::string clan = "/v1/clans/" + std::to_string(static_cast<long long>(a.id));
	const std::string challenge = "/v1/clans/challenges/" + std::to_string(static_cast<long long>(a.id));
	const std::string mine = "/v1/clans/mine";
	Json body = Json::MakeObject();
	switch (a.op) {
	case ClanOp::Found:
	case ClanOp::Change:
		if (!a.name.empty()) body.Set("name", Json::MakeString(a.name));
		if (!a.tag.empty()) body.Set("tag", Json::MakeString(a.tag));
		if (!a.emblem.empty()) body.Set("emblem", Json::MakeString(a.emblem));
		if (a.defence >= 0) body.Set("defence", Json::MakeNumber(a.defence));
		body.Set("join", Json::MakeString(ClanJoinId(a.join)));
		return {a.op == ClanOp::Found ? "POST" : "PATCH", mine, body.Dump()};
	case ClanOp::Disband: return {"DELETE", mine, ""};
	case ClanOp::Leave: return {"POST", mine + "/leave", ""};
	case ClanOp::Join: return {"POST", clan + "/join", ""};
	case ClanOp::Unask: return {"DELETE", clan + "/join", ""};
	case ClanOp::Accept: return {"POST", clan + "/accept", ""};
	case ClanOp::Decline: return {"POST", clan + "/decline", ""};
	case ClanOp::Invite:
		body.Set("steamId", Json::MakeString(a.steamId));
		return {"POST", mine + "/invite", body.Dump()};
	case ClanOp::AcceptRequest: return {"POST", mine + "/requests/" + a.steamId + "/accept", ""};
	case ClanOp::DeclineRequest: return {"POST", mine + "/requests/" + a.steamId + "/decline", ""};
	case ClanOp::SetRole:
		body.Set("role", Json::MakeString(ClanRoleId(a.role)));
		return {"POST", mine + "/members/" + a.steamId + "/role", body.Dump()};
	case ClanOp::Remove: return {"DELETE", mine + "/members/" + a.steamId, ""};
	case ClanOp::Report:
		body.Set("reason", Json::MakeString(a.reason));
		return {"POST", clan + "/report", body.Dump()};
	case ClanOp::Challenge:
		body.Set("size", Json::MakeNumber(a.size));
		body.Set("bestOf", Json::MakeNumber(a.bestOf));
		return {"POST", clan + "/challenge", body.Dump()};
	case ClanOp::AcceptChallenge:
		if (a.times.empty()) return {"POST", challenge + "/accept", ""};
		body.Set("time", Json::MakeNumber(static_cast<double>(a.times[0])));
		return {"POST", challenge + "/accept", body.Dump()};
	case ClanOp::Write:
		body.Set("about", Json::MakeString(a.page));
		return {"PATCH", mine, body.Dump()};
	case ClanOp::Wear:
		body.Set(a.look, a.worn.empty() ? Json() : Json::MakeString(a.worn));
		return {"PATCH", mine, body.Dump()};
	case ClanOp::Claim: return {"POST", "/v1/clans/war/" + std::to_string(static_cast<long long>(a.id)) + "/claim", ""};
	case ClanOp::Attack: {
		Json times;
		times.type = Json::Array;
		for (const int64_t t : a.times) times.arr.push_back(Json::MakeNumber(static_cast<double>(t)));
		body.Set("size", Json::MakeNumber(a.size));
		body.Set("bestOf", Json::MakeNumber(a.bestOf));
		body.Set("times", times);
		return {"POST", "/v1/clans/war/" + std::to_string(static_cast<long long>(a.id)) + "/attack", body.Dump()};
	}
	case ClanOp::Going:
		body.Set("going", Json::MakeBool(a.going));
		return {"POST", challenge + "/going", body.Dump()};
	case ClanOp::Unready: return {"POST", challenge + "/unready", ""};
	case ClanOp::Ready:
		body.Set("mods", LeagueModsOwnJson(a.mods));
		return {"POST", challenge + "/ready", body.Dump()};
	default: return {"POST", challenge + "/decline", ""};
	}
}

ClanRefusal ClanRefusalOf(const std::string &code)
{
	static const struct {
		const char *code;
		ClanRefusal refusal;
	} kAll[] = {
		{"in_clan", {ClanRefusal::None, "That player is already in a clan."}},
		{"clan_full", {ClanRefusal::Max, "The clan is full: it has room for %s players."}},
		{"name_taken", {ClanRefusal::None, "Another clan has that name."}},
		{"tag_taken", {ClanRefusal::None, "That tag is taken."}},
		{"wrong_mods", {ClanRefusal::None, "The war is played with other gameplay mods: prepare them first."}},
		{"joined_late", {ClanRefusal::None, "You joined the clan after that attack was sent, so you can't fight in it."}},
		{"in_match", {ClanRefusal::None, "You are in another battle."}},
		{"new_clan", {ClanRefusal::Time, "A new clan can enter the war in %s."}},
		{"no_show", {ClanRefusal::Time, "The clan did not come to its last attack: it can attack again in %s."}},
		{"busy_day", {ClanRefusal::None, "The clan already has another battle that day."}},
		{"rival_claimed", {ClanRefusal::Time, "They have already been given a province today: try again in %s."}},
		{"renamed", {ClanRefusal::Time, "The name and the tag can change again in %s."}},
		{"not_allowed", {ClanRefusal::None, "Your role in the clan does not allow it."}},
		{"invite_only", {ClanRefusal::None, "That clan only takes players it invites."}},
		{"clan_banned", {ClanRefusal::None, "The league's team does not let you found or change clans."}},
		{"too_soon", {ClanRefusal::Time, "You can try that again in %s."}},
		{"not_linked", {ClanRefusal::None, "That player has not linked their league account yet."}},
		{"not_found", {ClanRefusal::None, "That is no longer there."}},
		{"no_clan", {ClanRefusal::None, "You are no longer in a clan."}},
		{"bad_emblem", {ClanRefusal::None, "That emblem can't be used."}},
		{"bad_name", {ClanRefusal::None, "The name needs 3 to 20 letters or digits."}},
		{"bad_tag", {ClanRefusal::None, "The tag needs 2 to 4 letters or digits."}},
		{"too_many", {ClanRefusal::Max, "There are already %s waiting: that is the most."}},
		{"challenged", {ClanRefusal::None, "There is already a challenge between the two clans."}},
		{"too_few", {ClanRefusal::None, "One of the clans does not have that many active players."}},
		{"bad_about", {ClanRefusal::None, "The page is too long or has a link that can't be used."}},
		{"not_earned", {ClanRefusal::None, "The clan has not earned that yet."}},
		{"no_war", {ClanRefusal::None, "The war is not being fought now."}},
		{"own_province", {ClanRefusal::None, "That province is already yours."}},
		{"too_far", {ClanRefusal::None, "It does not touch any of your provinces."}},
		{"no_standards", {ClanRefusal::None, "The clan has no standards left: each errand of the week gives one."}},
		{"province_taken", {ClanRefusal::None, "Another clan has just taken it."}},
		{"province_free", {ClanRefusal::None, "Nobody has that province any more: it can be taken."}},
		{"province_safe", {ClanRefusal::Time, "It has just been fought for: it can be attacked in %s."}},
		{"province_attacked", {ClanRefusal::None, "It is already being attacked."}},
		{"bad_times", {ClanRefusal::None, "The hours have to be on three different days, within the ones that clan defends."}},
		{"war_ending", {ClanRefusal::None, "The month ends before that battle could be fought."}},
		{"rival_busy", {ClanRefusal::None, "That clan is already defending two provinces."}},
		{"busy", {ClanRefusal::None, "The clan changed meanwhile. Try again."}},
	};
	for (const auto &r : kAll) {
		if (code == r.code) return r.refusal;
	}
	return ClanRefusal();
}

std::string ClanTagTyped(const std::string &typed)
{
	std::string out;
	int n = 0;
	for (size_t i = 0; i < typed.size() && n < kClanTagMax;) {
		std::string c = Letter(typed, i);
		if (c == "\xC3\xB1") c = "\xC3\x91";
		if (c.size() == 1 && c[0] >= 'a' && c[0] <= 'z') c[0] = static_cast<char>(c[0] - 'a' + 'A');
		const bool ok = c == "\xC3\x91" || (c.size() == 1 && ((c[0] >= 'A' && c[0] <= 'Z') || (c[0] >= '0' && c[0] <= '9')));
		if (!ok) continue;
		out += c;
		n++;
	}
	return out;
}

namespace {

std::string LineTyped(const std::string &typed, int most)
{
	std::string out;
	int n = 0;
	for (size_t i = 0; i < typed.size() && n < most;) {
		const std::string c = Letter(typed, i);
		if (c.empty() || (c.size() == 1 && static_cast<unsigned char>(c[0]) < 32)) continue;
		if (c == " " && (out.empty() || out.back() == ' ')) continue;
		out += c;
		n++;
	}
	return out;
}

}

std::string ClanNameTyped(const std::string &typed) { return LineTyped(typed, kClanNameMax); }

std::string ClanSearchTyped(const std::string &typed) { return LineTyped(typed, 40); }

int ClanLetters(const std::string &s)
{
	return static_cast<int>(std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xc0) != 0x80; }));
}

bool ClanNameOk(const std::string &name)
{
	const size_t end = name.find_last_not_of(' ');
	return end != std::string::npos && ClanLetters(name.substr(0, end + 1)) >= kClanNameMin;
}

bool ClanTagOk(const std::string &tag)
{
	return ClanLetters(tag) >= 2 && ClanTagTyped(tag) == tag;
}

void ClanEditor::Begin(const ClanEmblem &e)
{
	emblem = e;
	selected = static_cast<int>(e.layers.size()) - 1;
	m_undo.clear();
	m_redo.clear();
}

void ClanEditor::Keep()
{
	if (!m_undo.empty() && m_undo.back() == emblem) return;
	if (m_undo.size() >= kClanUndo) m_undo.erase(m_undo.begin());
	m_undo.push_back(emblem);
	m_redo.clear();
}

bool ClanEditor::CanUndo() const
{
	return std::any_of(m_undo.begin(), m_undo.end(), [this](const ClanEmblem &e) { return !(e == emblem); });
}

void ClanEditor::Undo()
{
	while (!m_undo.empty() && m_undo.back() == emblem) m_undo.pop_back();
	if (m_undo.empty()) return;
	m_redo.push_back(emblem);
	emblem = m_undo.back();
	m_undo.pop_back();
	Fix();
}

void ClanEditor::Redo()
{
	if (m_redo.empty()) return;
	m_undo.push_back(emblem);
	emblem = m_redo.back();
	m_redo.pop_back();
	Fix();
}

void ClanEditor::Fix()
{
	selected = std::min(selected, static_cast<int>(emblem.layers.size()) - 1);
	if (selected < 0 && !emblem.layers.empty()) selected = static_cast<int>(emblem.layers.size()) - 1;
}

ClanLayer *ClanEditor::Selected()
{
	return selected >= 0 && selected < static_cast<int>(emblem.layers.size()) ? &emblem.layers[static_cast<size_t>(selected)] : nullptr;
}

bool ClanEditor::Add(int symbol, uint32_t ink)
{
	if (emblem.layers.size() >= static_cast<size_t>(kClanLayers)) return false;
	Keep();
	ClanLayer l;
	l.symbol = symbol;
	l.ink = ink;
	l.wide = l.high = emblem.layers.empty() ? 100 : 60;
	emblem.layers.push_back(l);
	selected = static_cast<int>(emblem.layers.size()) - 1;
	return true;
}

void ClanEditor::Duplicate()
{
	const ClanLayer *l = Selected();
	if (!l || emblem.layers.size() >= static_cast<size_t>(kClanLayers)) return;
	ClanLayer copy = *l;
	Keep();
	// Beside the first, or it would seem that nothing happened.
	copy.x = copy.x + 8 > kClanMaxX ? copy.x - 8 : copy.x + 8;
	copy.y = copy.y + 8 > kClanMaxY ? copy.y - 8 : copy.y + 8;
	emblem.layers.insert(emblem.layers.begin() + selected + 1, copy);
	selected++;
}

void ClanEditor::Mirror()
{
	const ClanLayer *l = Selected();
	if (!l || emblem.layers.size() >= static_cast<size_t>(kClanLayers)) return;
	ClanLayer copy = *l;
	Keep();
	copy.x = -copy.x;
	copy.turn = copy.turn == -kClanMaxTurn ? copy.turn : -copy.turn;
	copy.flip = !copy.flip;
	emblem.layers.insert(emblem.layers.begin() + selected + 1, copy);
	selected++;
}

void ClanEditor::Remove()
{
	if (!Selected()) return;
	Keep();
	emblem.layers.erase(emblem.layers.begin() + selected);
	if (selected > 0) selected--;
	Fix();
}

void ClanEditor::Raise(int by, bool ends)
{
	if (!Selected()) return;
	const int last = static_cast<int>(emblem.layers.size()) - 1;
	const int to = ends ? (by > 0 ? last : 0) : std::max(0, std::min(last, selected + by));
	if (to == selected) return;
	Keep();
	const ClanLayer l = *Selected();
	emblem.layers.erase(emblem.layers.begin() + selected);
	emblem.layers.insert(emblem.layers.begin() + to, l);
	selected = to;
}

void ClanEditor::Place(double x, double y)
{
	if (ClanLayer *l = Selected()) {
		l->x = Rounded(x, -kClanMaxX, kClanMaxX);
		l->y = Rounded(y, -kClanMaxY, kClanMaxY);
	}
}

void ClanEditor::Stretch(double wide, double high)
{
	if (ClanLayer *l = Selected()) {
		l->wide = Rounded(wide, kClanMinSize, kClanMaxSize);
		l->high = Rounded(high, kClanMinSize, kClanMaxSize);
	}
}

void ClanEditor::Scale(const ClanLayer &from, double times)
{
	const double least = static_cast<double>(kClanMinSize) / std::min(from.wide, from.high), most = static_cast<double>(kClanMaxSize) / std::max(from.wide, from.high);
	times = std::max(least, std::min(most, times));
	Stretch(from.wide * times, from.high * times);
}

void ClanEditor::Opacity(double percent)
{
	if (ClanLayer *l = Selected()) l->opacity = Rounded(percent, kClanMinOpacity, 100);
}

void ClanEditor::Pull(int handle, const ClanLayer &from, double x0, double y0, double x, double y)
{
	const double kDegree = 3.14159265358979 / 180, unit = kClanShapes[emblem.shape].scale / 200.0;
	const double cx = 50 + from.x, cy = kClanShapes[emblem.shape].middle + from.y, c = std::cos(from.turn * kDegree), n = std::sin(from.turn * kDegree);
	if (handle == kClanKnob) {
		const double turn = from.turn + (std::atan2(y - cy, x - cx) - std::atan2(y0 - cy, x0 - cx)) / kDegree, eighth = std::round(turn / 45) * 45;
		Turn(std::fabs(turn - eighth) < 3 ? eighth : turn);
	}
	else if (handle >= kClanSide) {
		// How far it was taken along the way that side looks: the other side goes as far, so that the middle stays.
		const double dx = x - x0, dy = y - y0, along = c * dx + n * dy, across = c * dy - n * dx;
		double wide = from.wide, high = from.high;
		if (handle == kClanSide || handle == kClanSide + 2) high += (handle == kClanSide ? -across : across) / unit;
		else wide += (handle == kClanSide + 3 ? -along : along) / unit;
		// The true proportions catch it as it passes.
		if (std::fabs(wide - high) < 2.5) (handle % 2 ? wide : high) = handle % 2 ? high : wide;
		Stretch(wide, high);
	}
	else {
		const double away = std::hypot(from.wide, from.high) * unit;
		Scale(from, 1 + (std::hypot(x - cx, y - cy) - std::hypot(x0 - cx, y0 - cy)) / away);
	}
}

void ClanEditor::Turn(double turn)
{
	if (ClanLayer *l = Selected()) {
		// Past half a turn it comes round the other way.
		while (turn > kClanMaxTurn) turn -= 360;
		while (turn < -kClanMaxTurn) turn += 360;
		l->turn = Rounded(turn, -kClanMaxTurn, kClanMaxTurn);
	}
}

void ClanEditor::Whole(const ClanEmblem &e)
{
	Keep();
	emblem = e;
	selected = static_cast<int>(e.layers.size()) - 1;
}
