// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <cstdio>
#include <set>
#include <string>

#include "core/clanfight.h"
#include "core/clans.h"
#include "i18n/tr.h"

static int g_failed = 0;
#define CHECK(x) \
	do { \
		if (!(x)) { \
			printf("FAILED line %d: %s\n", __LINE__, #x); \
			g_failed++; \
		} \
	} while (0)

static const std::string &English()
{
	static const std::string language = "english";
	return language;
}

static Json Read(const std::string &text)
{
	Json j;
	CHECK(Json::Parse(text, j));
	return j;
}

// The hours of defence of a clan, from eight in the evening of each of the next days.
static std::string Defended()
{
	std::string out;
	for (int64_t i = 0; i < 28; i++) out += (i ? "," : "") + std::to_string(i * 86400000 + 72000000);
	return out;
}
const std::string kLobo = "{\"id\":7,\"tag\":\"LOB\",\"name\":\"Lobos\",\"emblem\":\"x\",\"points\":12,\"provinces\":3,\"day\":7,\"defence\":[" + Defended() + "]}";
const std::string kToro = "{\"id\":9,\"tag\":\"TOR\",\"name\":\"Toros\",\"emblem\":\"y\",\"points\":4,\"provinces\":1,\"day\":1,\"defence\":[" + Defended() + "]}";

// Hispania whole for the clan 7, Numidia of the clan 9; Tarraconensis and Mauretania touch as in the server.
static std::string WarText(const std::string &held)
{
	std::string rules;
	const char *const near[kProvinces] = {"1,2,3,5", "0,2", "0,1,27"};
	for (int i = 0; i < kProvinces; i++) {
		const std::string n = i < 3 ? near[i] : i == 27 ? "2,26" : i == 26 ? "25,27" : "";
		rules += std::string(i ? "," : "") + "{\"region\":0,\"value\":" + (i == 0 || i == 2 ? "2" : "1") + ",\"near\":[" + n + "]}";
	}
	return std::string("{\"war\":{\"campaign\":{\"id\":3,\"startsAt\":1000,\"endsAt\":2592001000},\"nextAt\":2592001000,\"rules\":[") + rules + "],\"provinces\":[" + held + "],\"clans\":[" + kLobo + "," + kToro +
		"],\"attacks\":[{\"id\":5,\"province\":26,\"from\":" + kLobo + ",\"to\":" + kToro + ",\"size\":2,\"bestOf\":3,\"playAt\":0,\"endsAt\":9,\"winsFrom\":0,\"winsTo\":0}],\"log\":[{\"at\":5,\"province\":1,\"how\":\"claimed\",\"clan\":" + kLobo +
		",\"other\":null}],\"past\":[{\"id\":2,\"startsAt\":0,\"endsAt\":1000,\"winner\":" + kLobo + "}]}}";
}
const char kHeld[] = "{\"province\":0,\"clan\":7,\"since\":1,\"safeUntil\":0},{\"province\":1,\"clan\":7,\"since\":1,\"safeUntil\":0},{\"province\":2,\"clan\":7,\"since\":1,\"safeUntil\":0},{\"province\":26,\"clan\":9,\"since\":1,\"safeUntil\":0}";

static void Map()
{
	ClanWar w;
	CHECK(!ReadClanWar(nullptr, w));
	CHECK(!ReadClanWar(Read("{\"war\":{\"rules\":[]}}").Get("war"), w));
	const Json j = Read(WarText(kHeld));
	CHECK(ReadClanWar(j.Get("war"), w));
	CHECK(w.id == 3 && w.clans.size() == 2 && w.attacks.size() == 1 && w.log.size() == 1 && w.past.size() == 1 && w.past[0].winner.name == "Lobos");
	CHECK(w.Clan(9) && w.Clan(9)->points == 4 && w.Clan(9)->defence.size() == 28 && !w.Clan(0) && !w.Clan(1));
	CHECK(w.Whole(0, 7) && !w.Whole(6, 9) && !w.Whole(1, 0));
	CHECK(w.DayOf(7) == 2 + 1 + 2 + 3);
	CHECK(w.DayOf(9) == 1);
	CHECK(w.Reaches(7, 27) && w.Reaches(7, 3) && !w.Reaches(7, 26) && w.Reaches(55, 26));
	ClanPurse purse;
	purse.on = true;
	purse.standards = 1;
	const int64_t now = 5000;
	CHECK(!WarMoveOn(w, purse, 7, 2, 27, now).why && WarMoveOn(w, purse, 7, 2, 27, now).claim);
	CHECK(WarMoveOn(w, purse, 7, 1, 27, now).why);
	CHECK(WarMoveOn(w, purse, 7, 2, 1, now).why);
	CHECK(WarMoveOn(w, purse, 7, 2, 20, now).why);
	CHECK(WarMoveOn(w, purse, 55, 2, 26, now).why);
	CHECK(!WarMoveOn(w, purse, 55, 2, 1, now).why && !WarMoveOn(w, purse, 55, 2, 1, now).claim);
	CHECK(WarMoveOn(w, purse, 55, 2, 1, w.endsAt - kWarSoonest).why);
	CHECK(!WarMoveOn(w, purse, 55, 2, 20, w.endsAt - kWarSoonest).why);
	purse.claimAt = 6000;
	CHECK(WarMoveOn(w, purse, 7, 2, 27, now).until == 6000);
	CHECK(!WarMoveOn(w, purse, 55, 2, 1, now).why);
	purse.standards = 0;
	CHECK(WarMoveOn(w, purse, 55, 2, 1, now).why);
	w.held[1].safeUntil = 9000;
	CHECK(WarMoveOn(w, purse, 55, 2, 1, now).until == 9000);
	w.id = 0;
	CHECK(WarMoveOn(w, purse, 55, 2, 1, now).why);

	WarCampaign c;
	CHECK(ParseWarCampaign(Read(std::string("{\"campaign\":{\"id\":2,\"startsAt\":1,\"endsAt\":2,\"clans\":[") + kLobo + "],\"owners\":[7,0,9]}}"), c));
	CHECK(c.clans.size() == 1 && c.owners[0] == 7 && c.owners[2] == 9 && c.owners[29] == 0);
	CHECK(!ParseWarCampaign(Read("{}"), c));

	std::set<std::string> names;
	for (const WarProvince &p : WarProvinces()) {
		names.insert(p.name);
		CHECK(p.region >= 0 && p.region < kWarRegions && p.x > 0 && p.x < kWarMapW && p.y > 0 && p.y < kWarMapH && p.season >= 0 && p.season < 3);
	}
	CHECK(names.size() == static_cast<size_t>(kProvinces));
	// The first and the last moment of March 2027 in Madrid.
	CHECK(WarMonth(1803855600000LL, 1806530400000LL) == "March 2027");
	CHECK(WarMonth(1803855600000LL, 0) == "March 2027");
}

static void Life()
{
	ClanMine m;
	CHECK(ParseClanMine(Read(std::string("{\"clan\":{\"id\":7,\"tag\":\"LOB\",\"name\":\"Lobos\",\"emblem\":\"x\",\"level\":4,\"xp\":950,\"levelFrom\":900,\"levelTo\":1500,\"frame\":\"bronze\",\"champion\":true,\"defence\":{\"hour\":21,\"at\":1800000000000},\"about\":\"# Hi\",\"createdAt\":5,"
		"\"members\":[{\"steamId\":\"1\",\"name\":\"A\",\"role\":\"leader\"}]},\"role\":\"leader\",\"errands\":{\"endsAt\":9,\"xp\":200,\"list\":[{\"kind\":\"play\",\"target\":5,\"progress\":7,\"done\":true,\"shares\":[{\"steamId\":\"1\",\"n\":2},{\"steamId\":\"2\",\"n\":5}]},"
		"{\"kind\":\"civ_win\",\"civ\":\"Egypt\",\"target\":4,\"progress\":1},{\"kind\":\"civ\",\"target\":4,\"progress\":1},"
		"{\"kind\":\"dance\",\"target\":5,\"progress\":1}]},\"war\":{\"standards\":2,\"points\":8,\"claimAt\":0},\"challenges\":[{\"id\":5,\"status\":\"on\",\"sent\":false,\"size\":2,\"bestOf\":3,\"endsAt\":9,\"rival\":") + kToro +
		",\"province\":26,\"times\":[],\"playAt\":77,\"counted\":false,\"outcome\":null,\"people\":[{\"steamId\":\"1\",\"going\":true,\"here\":false},{\"steamId\":\"2\",\"going\":null,\"here\":true}],\"rivals\":[{\"steamId\":\"8\",\"name\":\"H\"}]},"
		"{\"id\":6,\"status\":\"sent\",\"sent\":true,\"size\":2,\"bestOf\":3,\"endsAt\":9,\"rival\":" + kToro + "}]}"), m));
	CHECK(m.clan.row.frame == ClanFrame::Bronze && m.clan.champion && m.clan.about == "# Hi" && m.clan.levelTo == 1500);
	// One this version does not know, or without the civilization it asks for, is left out.
	CHECK(m.errands.list.size() == 2 && m.errands.list[0].civ.empty() && m.errands.list[1].civ == "Egypt");
	CHECK(m.errands.list[0].progress == 5 && m.errands.list[0].shares[0].steamId == "2");
	CHECK(m.war.on && m.war.standards == 2);
	CHECK(m.defence == 21 && m.DefenceFrom(21) == 1800000000000 && m.DefenceFrom(23) == 1800007200000 && m.DefenceFrom(0) == 1800010800000);
	CHECK(m.challenges[0].rivals.size() == 1 && m.challenges[0].rivals[0].name == "H" && m.challenges[1].rivals.empty());
	CHECK(m.challenges.size() == 2 && m.challenges[0].War() && !m.challenges[1].War() && m.challenges[0].playAt == 77);
	CHECK(m.challenges[0].Of("1") && m.challenges[0].Of("1")->going == 1 && m.challenges[0].Of("2")->going == -1 && m.challenges[0].Of("2")->here && !m.challenges[0].Of("3"));

	ClanHistory h;
	CHECK(!ParseClanHistory(Read("{}"), h));
	CHECK(ParseClanHistory(Read(std::string("{\"stats\":{\"cups\":1,\"wins\":2,\"bestStreak\":3,\"bestPlace\":4,\"conquests\":5},\"events\":[{\"at\":1,\"kind\":\"founded\",\"name\":\"A\"},{\"at\":2,\"kind\":\"what\"},"
		"{\"at\":3,\"kind\":\"taken\",\"province\":8,\"how\":\"absent\",\"rival\":") + kToro + ",\"wins\":0,\"losses\":0},{\"at\":4,\"kind\":\"cup\",\"cup\":\"Oro\",\"id\":12,\"players\":[\"A\",\"B\"]},"
		"{\"at\":5,\"kind\":\"campaign\",\"campaign\":2,\"startsAt\":1803855600000,\"place\":1,\"points\":90},{\"at\":6,\"kind\":\"held\",\"province\":88}]}"), h));
	CHECK(h.cups == 1 && h.conquests == 5 && h.events.size() == 4);
	CHECK(ClanEventTold(h.events[1]).text == "Italia, taken from Toros" && ClanEventTold(h.events[1]).under == "They did not come");
	CHECK(ClanEventTold(h.events[2]).text == "Winners of Oro" && ClanEventTold(h.events[2]).under == "A, B");
	CHECK(ClanEventTold(h.events[3]).under.find("March 2027") == 0);
	for (int i = 0; i < kClanFrames; i++) CHECK(ClanFrameFrom(ClanFrameId(static_cast<ClanFrame>(i))) == static_cast<ClanFrame>(i));
	CHECK(ClanFrameFrom("later") == ClanFrame::None);
}

// The prizes of the levels, as the league's src/clanlevels.ts gives them.
static void Prizes()
{
	const char *const expected[kClanPrizes] = {"frame none", "backdrop hispania", "frame bronze", "ink bronze", "backdrop britannia", "frame silver", "ink silver", "metal silver", "frame gold", "backdrop egypt",
		"ink gold", "metal gold", "frame iron", "backdrop germania", "ink ruby", "backdrop carthage", "frame purple", "ink purple", "metal purple", "frame eagle"};
	for (int level = 1; level <= kClanPrizes; level++) {
		const ClanPrize &prize = ClanPrizeOf(level);
		CHECK(std::string(ClanLookId(prize.look)) + " " + prize.id == expected[level - 1]);
		CHECK(ClanPrizeLevel(prize.look, prize.id) == level);
	}
	CHECK(ClanPrizeLevel(ClanLook::Ink, "later") == 0);
	CHECK(ClanMetalOf(0) == ClanMetal::None && ClanMetalOf(8) == ClanMetal::Silver && ClanMetalOf(19) == ClanMetal::Purple);
	CHECK(ClanNameInk(0) != ClanNameInk(11) && ClanNameInk(11) != ClanNameInk(18));

	ClanMine m;
	CHECK(ParseClanMine(Read("{\"clan\":{\"id\":7,\"tag\":\"LOB\",\"name\":\"Lobos\",\"emblem\":\"x\",\"level\":23,\"xp\":38000,\"levelFrom\":37950,\"levelTo\":41400,\"frame\":\"eagle\",\"metal\":\"purple\",\"backdrop\":\"egypt\",\"ink\":null},\"role\":\"leader\"}"), m));
	CHECK(m.clan.row.level == 23 && m.clan.row.frame == ClanFrame::Eagle && m.clan.row.metal == 19 && m.clan.row.backdrop == 10 && m.clan.row.ink == 0);
}

static void Calls()
{
	ClanAsk a;
	a.op = ClanOp::Attack;
	a.id = 8;
	a.size = 2;
	a.bestOf = 3;
	a.times = {1803855600000LL, 2, 3};
	CHECK(ClanCallOf(a).path == "/v1/clans/war/8/attack");
	CHECK(ClanCallOf(a).body.find("1803855600000") != std::string::npos);
	a.op = ClanOp::AcceptChallenge;
	CHECK(ClanCallOf(a).path == "/v1/clans/challenges/8/accept" && ClanCallOf(a).body.find("\"time\"") != std::string::npos);
	a.times.clear();
	CHECK(ClanCallOf(a).body.empty());
	a.op = ClanOp::Claim;
	CHECK(ClanCallOf(a).path == "/v1/clans/war/8/claim");
	a.op = ClanOp::Going;
	a.going = false;
	CHECK(ClanCallOf(a).body.find("false") != std::string::npos);
	a.op = ClanOp::Write;
	a.page = "";
	CHECK(std::string(ClanCallOf(a).method) == "PATCH" && ClanCallOf(a).body.find("\"about\"") != std::string::npos && ClanCallOf(a).body.find("join") == std::string::npos);
	a.op = ClanOp::Wear;
	a.look = "ink";
	a.worn = "gold";
	CHECK(std::string(ClanCallOf(a).method) == "PATCH" && ClanCallOf(a).body == "{\"ink\":\"gold\"}");
	a.worn.clear();
	CHECK(ClanCallOf(a).body == "{\"ink\":null}");
	CHECK(ClanRefusalOf("province_safe").arg == ClanRefusal::Time);
}

// What the war is played with: the list the server sends, free mods without it, and the player's own with their "here".
static void Content()
{
	const std::string mods = "\"mods\":[{\"gbId\":730058,\"fileId\":1908860,\"name\":\"Community Mod\",\"version\":\"12R\"}],\"settings\":{\"spectators\":true,\"specDelay\":60}";
	ClanPurse p;
	ReadClanPurse(Read("{\"war\":{\"standards\":2," + mods + "}}").Get("war"), p);
	CHECK(p.content.mods.set && p.content.mods.mods.size() == 1 && p.content.mods.mods[0].fileId == 1908860);
	ReadClanPurse(Read("{\"war\":{\"standards\":2,\"mods\":[]}}").Get("war"), p);
	CHECK(p.content.mods.BaseGame());
	ReadClanPurse(Read("{\"war\":{\"standards\":2}}").Get("war"), p);
	CHECK(!p.content.mods.set);
	ClanWar w;
	CHECK(ReadClanWar(Read(WarText(kHeld)).Get("war"), w) && !w.content.mods.set);
	ClanAsk a;
	a.op = ClanOp::Ready;
	a.id = 4;
	CHECK(ClanCallOf(a).path == "/v1/clans/challenges/4/ready" && ClanCallOf(a).body == "{\"mods\":[]}");
	a.mods.resize(1);
	a.mods[0].gbId = 730058;
	a.mods[0].fileId = 1908860;
	CHECK(ClanCallOf(a).body.find("1908860") != std::string::npos);
}

static void Colours()
{
	const auto clan = [](int id, const char *emblem) {
		WarClan c;
		c.id = id;
		c.emblem = emblem;
		return c;
	};
	const std::string teal = "1|romano|cuartel|d9b04a|1f7a72|6e1220|lobo,f1eee8,0,0,104,0,0", red = "1|romano|cuartel|d9b04a|b3161b|6e1220|lobo,f1eee8,0,0,104,0,0";
	const std::vector<WarClan> some = {clan(9, teal.c_str()), clan(3, teal.c_str()), clan(5, red.c_str())}, turned = {some[2], some[1], some[0]};
	const std::vector<uint32_t> a = WarColours(some), b = WarColours(turned);
	CHECK(a.size() == 3 && a[1] == 0x1f7a72 && a[2] == 0xb3161b);
	CHECK(a[0] != a[1] && a[0] != a[2]);
	CHECK(a[0] == b[2] && a[1] == b[1] && a[2] == b[0]);
	std::vector<WarClan> many;
	for (int i = 0; i < 12; i++) many.push_back(clan(i + 1, teal.c_str()));
	CHECK(WarColours(many).size() == 12);
	CHECK(WarColours({clan(1, "")}).size() == 1);
}

static void Hours()
{
	const int64_t h = 3600000, d = 24 * h, now = 1800000000000LL, end = now + 20 * d;
	// They defend from 10 hours after now, every day.
	std::vector<int64_t> days;
	for (int i = 0; i < 11; i++) days.push_back(now + 10 * h + i * d);
	const std::vector<int64_t> t = WarTimes(days, now, end);
	CHECK(t.size() == 3 && t[0] == now + 58 * h && t[1] == now + 82 * h && t[2] == now + 106 * h);
	CHECK(WarTimes(days, now, now + 90 * h).size() == 2);
	CHECK(WarTimes({}, now, end).empty());
	// An hour at a time within the three of the day, and to the next day that is free.
	CHECK(WarHourStep(days, t, 0, false, 1, now, end) == now + 59 * h);
	CHECK(WarHourStep(days, t, 0, false, -1, now, end) == 0);
	CHECK(WarHourStep(days, {t[0] + 2 * h, t[1], t[2]}, 0, false, 1, now, end) == 0);
	CHECK(WarHourStep(days, {t[0] + 2 * h, t[1], t[2]}, 0, true, 1, now, end) == now + 132 * h);
	CHECK(WarHourStep(days, t, 0, true, 1, now, end) == now + 130 * h);
	CHECK(WarHourStep(days, t, 0, true, -1, now, end) == 0);
	CHECK(WarHourStep(days, t, 2, true, 1, now, now + 110 * h) == 0);
	CHECK(WarHourStep(days, t, 7, false, 1, now, end) == 0);
	CHECK(WarHourFits(days, t, 0, t[0] + h, now, end) && !WarHourFits(days, t, 0, t[1] + h, now, end) && !WarHourFits(days, t, 0, t[0] + 3 * h, now, end));
	// The day that begins 47 hours from now can be from its second hour.
	CHECK(WarTimes({now + 47 * h, now + 71 * h, now + 95 * h}, now, end)[0] == now + 48 * h);
}

static void Fights()
{
	ClanNow n;
	CHECK(!ParseClanNow(nullptr, "1", n));
	Json null;
	CHECK(ParseClanNow(&null, "1", n) && !n.challenge && !n.fight);
	const std::string challenge = std::string("\"challenge\":{\"id\":5,\"size\":3,\"bestOf\":3,\"wins\":1,\"losses\":0,\"own\":") + kLobo + ",\"rival\":" + kToro +
		",\"province\":26,\"playAt\":7,\"dueAt\":9,\"attacking\":true,\"ready\":[{\"steamId\":\"1\",\"name\":\"A\",\"mine\":true},{\"steamId\":\"3\",\"name\":\"C\",\"mine\":false}]}";
	Json j = Read("{" + challenge + ",\"fight\":null}");
	CHECK(ParseClanNow(&j, "1", n) && n.challenge == 5 && n.size == 3 && n.meReady && n.Count(true) == 1 && n.Count(false) == 1 && !n.fight && n.own.name == "Lobos" && n.rival.name == "Toros");
	CHECK(ParseClanNow(&j, "2", n) && !n.meReady);
	j = Read("{" + challenge + ",\"serverNow\":50,\"fight\":{\"id\":8,\"no\":2,\"status\":\"ready\",\"host\":\"3\",\"lobby\":\"77\",\"map\":null,\"settings\":{\"preset\":\"competitive\",\"hideCivs\":true},\"acceptBy\":60,\"roomBy\":70,"
		"\"startBy\":0,\"startedAt\":null,\"players\":[{\"steamId\":\"1\",\"name\":\"A\",\"team\":1,\"accepted\":true},{\"steamId\":\"3\",\"name\":\"C\",\"team\":2,\"accepted\":true,\"inRoom\":true},{\"steamId\":\"\",\"team\":2}]}}");
	CHECK(ParseClanNow(&j, "1", n) && n.fight == 8 && n.no == 2 && n.accepted);
	CHECK(n.ticket.id == -8 && LeagueRankedRoomTag(n.ticket.id) == "clan:8" && n.ticket.status == LeagueMatchStatus::Ready && n.ticket.mySide == 1);
	CHECK(n.ticket.host == "3" && LeagueTicketLobby(n.ticket) == 77 && n.ticket.players.size() == 2 && n.ticket.players[1].host && n.ticket.players[1].inRoom);
	CHECK(n.ticket.teams.size() == 2 && n.ticket.teams[1].players.size() == 1 && n.ticket.map.name == WarProvinces()[26].terrain && n.ticket.settings.hideCivs == 1);
}

int main()
{
	TrSetLanguageSource(&English);
	Map();
	Life();
	Prizes();
	Calls();
	Content();
	Colours();
	Hours();
	Fights();
	printf(g_failed ? "%d FAILED\n" : "OK\n", g_failed);
	return g_failed ? 1 : 0;
}
