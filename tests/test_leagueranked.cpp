// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstdint>
#include <string>

#include "core/json.h"
#include "core/league.h"
#include "core/leagueranked.h"

namespace {

Json Parse(const std::string &text)
{
	Json j;
	CHECK(Json::Parse(text, j));
	return j;
}

int TierNumber(LeagueTier t) { return static_cast<int>(t); }

// Hundredths, so the bar's fractions compare as whole numbers.
int Pct(float v) { return static_cast<int>(v * 100 + 0.5f); }

void Season()
{
	LeagueSeason s;
	CHECK(LeagueParseSeason(Parse(R"({"number":0,"name":"Trial of Arms","names":{"es":"Prueba de armas","en":"Trial of Arms","it":"Prova d'armi"},
		"theme":"beta","startsAt":1000,"endsAt":86401000,"beta":true,"active":true,"queues":["1v1"],"contentKey":null,
		"maps":[{"name":"mediterranean","type":"random","size":"small"},{"name":"continent","type":"random","size":"small"}],
		"settings":{"preset":"competitive","hideCivs":true,"specDelay":120,"fog":true,"explored":false,"diplomacy":"locked","cheats":false,
		"gameType":"[cm] competitive conquest","pauses":{"count":3,"totalSec":180}},"tiers":[{"id":"recruit","name":"Recruit","from":0}],"newMaps":["Coastal","Island"]})"),
		s));
	CHECK_EQ(s.number, 0);
	CHECK(s.newMaps.size() == 2 && s.newMaps[1] == "Island");
	CHECK(s.beta);
	CHECK(s.active);
	CHECK_EQ(s.theme, std::string("beta"));
	CHECK_EQ(s.contentKey, std::string());
	CHECK_EQ(LeagueSeasonName(s, "es"), std::string("Prueba de armas"));
	CHECK_EQ(LeagueSeasonName(s, "it"), std::string("Prova d'armi"));
	CHECK_EQ(LeagueSeasonName(s, "fr"), std::string("Trial of Arms"));
	CHECK_EQ(static_cast<int>(s.maps.size()), 2);
	CHECK_EQ(s.maps[0].name, std::string("mediterranean"));
	CHECK_EQ(s.maps[1].size, std::string("small"));
	CHECK_EQ(s.settings.preset, std::string("competitive"));
	CHECK_EQ(s.settings.hideCivs, 1);
	CHECK_EQ(s.settings.fog, 1);
	CHECK_EQ(s.settings.explored, 0);
	CHECK_EQ(s.settings.cheats, 0);
	CHECK_EQ(s.settings.specDelay, 120);
	CHECK_EQ(s.settings.diplomacy, std::string("locked"));
	CHECK_EQ(s.settings.gameType, std::string("[cm] competitive conquest"));
	CHECK_EQ(s.settings.pauseCount, 3);
	CHECK_EQ(s.settings.pauseSeconds, 180);
	// What the server leaves out stays unknown.
	const LeagueRoomSettings empty = LeagueParseRoomSettings(nullptr);
	CHECK_EQ(empty.fog, -1);
	CHECK_EQ(empty.specDelay, -1);
	const Json noSpectators = Parse(R"({"spectators":false})");
	CHECK_EQ(LeagueParseRoomSettings(&noSpectators).specDelay, 0);
	CHECK(!LeagueParseSeason(Parse(R"({"error":"no_season","message":"There is no season yet"})"), s));

	CHECK_EQ(LeagueDaysLeft(86401000, 1000), 1);
	CHECK_EQ(LeagueDaysLeft(86401000, 2000), 1);
	CHECK_EQ(LeagueDaysLeft(2 * 86400000LL + 1, 0), 3);
	CHECK_EQ(LeagueDaysLeft(1000, 5000), 0);
	CHECK_EQ(Pct(LeagueSeasonElapsed(s, 1000)), 0);
	CHECK_EQ(Pct(LeagueSeasonElapsed(s, 1000 + 43200000)), 50);
	CHECK_EQ(Pct(LeagueSeasonElapsed(s, 999999999)), 100);

	{
		const int64_t day = 86400000;
		LeagueSeason t;
		t.number = 3;
		t.active = true;
		t.startsAt = 100 * day;
		t.endsAt = 190 * day;
		LeagueSeasonTold told;
		CHECK(LeagueSeasonNoticeFor(t, 101 * day, told) == LeagueSeasonNotice::Started);
		CHECK(LeagueSeasonNoticeFor(t, 101 * day + 1, told) == LeagueSeasonNotice::None);
		CHECK(LeagueSeasonNoticeFor(t, 150 * day, told) == LeagueSeasonNotice::None);
		CHECK(LeagueSeasonNoticeFor(t, 184 * day, told) == LeagueSeasonNotice::WeekLeft);
		CHECK(LeagueSeasonNoticeFor(t, 185 * day, told) == LeagueSeasonNotice::None);
		CHECK(LeagueSeasonNoticeFor(t, 189 * day + 1, told) == LeagueSeasonNotice::LastDay);
		CHECK(LeagueSeasonNoticeFor(t, 189 * day + 2, told) == LeagueSeasonNotice::None);
		CHECK(LeagueSeasonNoticeFor(t, 190 * day, told) == LeagueSeasonNotice::None);
		// Back after a long time on the last day: only the last day is told; and past the first 3 days nobody is told it started.
		LeagueSeasonTold late;
		CHECK(LeagueSeasonNoticeFor(t, 104 * day, late) == LeagueSeasonNotice::None);
		CHECK(LeagueSeasonNoticeFor(t, 189 * day + 1, late) == LeagueSeasonNotice::LastDay);
		CHECK_EQ(late.weekLeft, 3);
		// The next season is told again; one that is not being played is not.
		t.number = 4;
		CHECK(LeagueSeasonNoticeFor(t, 101 * day, told) == LeagueSeasonNotice::Started);
		t.active = false;
		LeagueSeasonTold none;
		CHECK(LeagueSeasonNoticeFor(t, 101 * day, none) == LeagueSeasonNotice::None);
	}

	CHECK_EQ(LeagueLangCode("spanish"), std::string("es"));
	CHECK_EQ(LeagueLangCode("Italian"), std::string("it"));
	CHECK_EQ(LeagueLangCode("english"), std::string("en"));
	CHECK_EQ(LeagueLangCode("german"), std::string("en"));
}

void Queue()
{
	LeagueQueueAnswer q;
	CHECK(LeagueParseQueue(Parse(R"({"status":"searching","queue":"1v1","since":1700000000000,"searching":4,"estimateSec":110})"), q));
	CHECK(q.status == LeagueQueueStatus::Searching);
	CHECK_EQ(static_cast<unsigned long long>(q.since), 1700000000000ULL);
	CHECK_EQ(q.searching, 4);
	CHECK_EQ(q.estimateSec, 110);

	CHECK(LeagueParseQueue(Parse(R"({"status":"found","match":{"id":42,"opponent":{"steamId":"76561198000000002","name":"Ambiorix",
		"tier":"legionary","division":1},"map":{"name":"continent","type":"random","size":"small"},"acceptBy":1700000020000,"accepted":false}})"),
		q));
	CHECK(q.status == LeagueQueueStatus::Found);
	CHECK_EQ(static_cast<unsigned long long>(q.matchId), 42ULL);
	CHECK_EQ(q.opponent.name, std::string("Ambiorix"));
	CHECK_EQ(q.opponent.steamId, std::string("76561198000000002"));
	CHECK_EQ(TierNumber(q.opponent.tier), TierNumber(LeagueTier::Legionary));
	CHECK_EQ(q.opponent.division, 1);
	CHECK_EQ(q.map.name, std::string("continent"));
	CHECK_EQ(static_cast<unsigned long long>(q.acceptBy), 1700000020000ULL);
	CHECK(!q.accepted);

	// After both accepted the queue says idle, with the match being played: a mod that restarted finds it so.
	CHECK(LeagueParseQueue(Parse(R"({"status":"idle","matchId":42})"), q));
	CHECK(q.status == LeagueQueueStatus::Idle);
	CHECK_EQ(static_cast<unsigned long long>(q.matchId), 42ULL);
	CHECK(LeagueParseQueue(Parse(R"({"status":"idle","matchId":null})"), q));
	CHECK_EQ(static_cast<unsigned long long>(q.matchId), 0ULL);
	// An opponent in placement has no tier.
	CHECK(LeagueParseQueue(Parse(R"({"status":"found","match":{"id":"7","opponent":{"steamId":"1","name":null,"tier":null,"division":null},
		"map":null,"acceptBy":5}})"),
		q));
	CHECK_EQ(TierNumber(q.opponent.tier), TierNumber(LeagueTier::None));
	CHECK_EQ(q.opponent.division, 0);
	CHECK_EQ(static_cast<unsigned long long>(q.matchId), 7ULL);
	CHECK(!LeagueParseQueue(Parse(R"({"status":"found"})"), q));
	CHECK(!LeagueParseQueue(Parse(R"({"status":"weird"})"), q));
}

void Ticket()
{
	LeagueMatchTicket t;
	CHECK(LeagueParseMatch(Parse(R"({"id":42,"status":"ready","queue":"1v1","host":"76561198000000001","lobby":null,"lobbyKey":"irm=ranked:42",
		"map":{"name":"continent","type":"random","size":"small"},"settings":{"preset":"competitive","hideCivs":true,"specDelay":120},
		"contentKey":null,"acceptBy":1700000020000,
		"players":[{"steamId":"76561198000000001","name":"Marcus","tier":"centurion","division":2,"accepted":true,"host":true},
		{"steamId":"76561198000000002","name":"Ambiorix","tier":null,"division":null,"accepted":true,"host":false}],
		"outcome":null,"ranked":null})"),
		t));
	CHECK_EQ(static_cast<unsigned long long>(t.id), 42ULL);
	CHECK(t.status == LeagueMatchStatus::Ready);
	CHECK_EQ(t.host, std::string("76561198000000001"));
	CHECK_EQ(t.lobby, std::string());
	CHECK_EQ(static_cast<unsigned long long>(LeagueTicketLobby(t)), 0ULL);
	CHECK_EQ(t.lobbyKey, std::string("irm=ranked:42"));
	CHECK_EQ(t.settings.specDelay, 120);
	CHECK_EQ(static_cast<int>(t.players.size()), 2);
	CHECK(t.players[0].host);
	CHECK(t.players[1].accepted);
	CHECK(!t.ranked.present);
	const LeaguePlayerCard *me = LeagueTicketPlayer(t, "76561198000000001", false);
	const LeaguePlayerCard *other = LeagueTicketPlayer(t, "76561198000000001", true);
	CHECK(me && me->name == "Marcus");
	CHECK(other && other->name == "Ambiorix");
	CHECK(!LeagueTicketPlayer(LeagueMatchTicket(), "1", false));

	CHECK(LeagueParseMatch(Parse(R"({"id":42,"status":"playing","host":"1","lobby":"109775241032912345","players":[]})"), t));
	CHECK(t.status == LeagueMatchStatus::Playing);
	CHECK_EQ(static_cast<unsigned long long>(LeagueTicketLobby(t)), 109775241032912345ULL);

	CHECK(LeagueParseMatch(Parse(R"({"id":42,"status":"done","outcome":"a","ranked":{"gloryBefore":288,"gloryAfter":309,"delta":21,
		"tierBefore":"recruit","divisionBefore":1,"tierAfter":"legionary","divisionAfter":3,"promoted":true,"demoted":false,"shield":3,
		"placementLeft":0}})"),
		t));
	CHECK(t.status == LeagueMatchStatus::Done);
	CHECK(t.ranked.present);
	CHECK_EQ(t.ranked.delta, 21);
	CHECK_EQ(TierNumber(t.ranked.tierAfter), TierNumber(LeagueTier::Legionary));
	CHECK_EQ(t.ranked.divisionAfter, 3);
	CHECK(t.ranked.promoted);
	CHECK_EQ(t.ranked.shield, 3);
	CHECK(LeagueParseMatch(Parse(R"({"id":9,"status":"cancelled","outcome":"declined"})"), t));
	CHECK(t.status == LeagueMatchStatus::Cancelled);
	CHECK_EQ(t.outcome, std::string("declined"));
	CHECK(!LeagueParseMatch(Parse(R"({"id":9,"status":"lost"})"), t));
	CHECK(!LeagueParseMatch(Parse(R"({"error":"not_found","message":"Match not found"})"), t));

	CHECK(LeagueParseMatch(Parse(R"({"id":9,"status":"cancelled","outcome":"abandoned","abandonedBy":"system","fault":"76561198000000001",
		"readyAt":1000,"roomDueAt":181000,"startedAt":null})"),
		t));
	CHECK_EQ(t.abandonedBy, std::string("system"));
	CHECK_EQ(t.fault, std::string("76561198000000001"));
	CHECK_EQ(static_cast<unsigned long long>(t.roomDueAt), 181000ULL);
	CHECK(!LeagueTicketAbandonable(t));

	// The tag the host's room carries is the one the report reads back.
	CHECK_EQ(LeagueRankedRoomTag(42), std::string("ranked:42"));
	LeagueMatchKind kind = LeagueMatchKind::Normal;
	int64_t id = 0;
	CHECK(LeagueParseRoomTag(LeagueRankedRoomTag(42), kind, id));
	CHECK(kind == LeagueMatchKind::Ranked);
	CHECK_EQ(static_cast<unsigned long long>(id), 42ULL);
}

// Who calling off a match before its game would lock out, as the server decides it.
void AbandonCost()
{
	const std::string host = "76561198000000001", guest = "76561198000000002";
	LeagueMatchTicket t;
	CHECK(LeagueParseMatch(Parse(R"({"id":42,"status":"ready","host":"76561198000000001","readyAt":1000,"roomDueAt":181000,"startedAt":null,
		"players":[{"steamId":"76561198000000001","inRoom":false},{"steamId":"76561198000000002","inRoom":false}]})"),
		t));
	CHECK(LeagueTicketAbandonable(t));
	// No room yet: within the host's time whoever walks away; after it, the host.
	CHECK(LeagueAbandonCosts(t, guest, 60000));
	CHECK(LeagueAbandonCosts(t, host, 60000));
	CHECK(!LeagueAbandonCosts(t, guest, 181000));
	CHECK(LeagueAbandonCosts(t, host, 181000));

	CHECK(LeagueParseMatch(Parse(R"({"id":42,"status":"playing","host":"76561198000000001","lobby":"5","startedAt":null,
		"players":[{"steamId":"76561198000000001","inRoom":true},{"steamId":"76561198000000002","inRoom":false}]})"),
		t));
	// A room the guest never reached: nobody.
	CHECK(!LeagueAbandonCosts(t, host, 60000));
	CHECK(!LeagueAbandonCosts(t, guest, 60000));
	t.players[1].inRoom = true;
	// Both in it: whoever leaves.
	CHECK(LeagueAbandonCosts(t, guest, 60000));
	CHECK(LeagueAbandonCosts(t, host, 60000));

	t.startedAt = 70000;
	CHECK(!LeagueTicketAbandonable(t));
	CHECK(!LeagueAbandonCosts(t, guest, 80000));
}

void Board()
{
	LeagueBoard b;
	CHECK(LeagueParseBoard(Parse(R"({"season":0,"total":612,"offset":140,"me":147,"rows":[
		{"position":141,"steamId":"11","name":"Corvus","tier":"signifer","division":1,"glory":812,"wins":40,"losses":30},
		{"position":147,"steamId":"76561198000000001","name":"Marcus","tier":"centurion","division":2,"glory":964,"wins":38,"losses":27},
		{"position":1,"steamId":"12","name":"Scipio","tier":"imperator","division":null,"glory":1811,"wins":112,"losses":41}]})"),
		b));
	CHECK_EQ(b.total, 612);
	CHECK_EQ(b.offset, 140);
	CHECK_EQ(b.me, 147);
	CHECK_EQ(static_cast<int>(b.rows.size()), 3);
	CHECK_EQ(TierNumber(b.rows[2].tier), TierNumber(LeagueTier::Imperator));
	CHECK_EQ(b.rows[2].division, 0);
	const LeagueBoardRow *mine = LeagueBoardFind(b, "76561198000000001");
	CHECK(mine && mine->position == 147 && mine->glory == 964);
	CHECK(!LeagueBoardFind(b, "99"));
	CHECK(!LeagueBoardFind(b, ""));
	CHECK(LeagueParseBoard(Parse(R"({"season":null,"total":0,"offset":0,"rows":[]})"), b));
	CHECK_EQ(b.total, 0);
	CHECK(!LeagueParseBoard(Parse(R"({"total":3})"), b));

	CHECK_EQ(LeagueBoardPageOf(1, 13), 0);
	CHECK_EQ(LeagueBoardPageOf(13, 13), 0);
	CHECK_EQ(LeagueBoardPageOf(14, 13), 13);
	CHECK_EQ(LeagueBoardPageOf(147, 13), 143);
	CHECK_EQ(LeagueBoardPageOf(0, 13), 0);
	CHECK_EQ(LeagueWinRate(38, 27), 58);
	CHECK_EQ(LeagueWinRate(0, 0), 0);
	CHECK_EQ(LeagueWinRate(1, 2), 33);
}

void ReportAndErrors()
{
	LeagueReportAnswer a;
	CHECK(LeagueParseReportAnswer(Parse(R"({"status":"confirmed","outcome":"a","ranked":{"gloryBefore":45,"gloryAfter":64,"delta":19,
		"tierBefore":"recruit","divisionBefore":3,"tierAfter":"recruit","divisionAfter":3,"promoted":false,"demoted":false,"shield":0,"placementLeft":0}})"),
		a));
	CHECK_EQ(a.status, std::string("confirmed"));
	CHECK(a.ranked.present);
	CHECK_EQ(a.ranked.gloryAfter, 64);
	CHECK(LeagueParseReportAnswer(Parse(R"({"status":"awaiting_other"})"), a));
	CHECK_EQ(a.status, std::string("awaiting_other"));
	CHECK(!a.ranked.present);
	CHECK(!LeagueParseReportAnswer(Parse(R"({"ok":true})"), a));

	LeagueError e = LeagueParseError(Parse(R"({"until":1700000300000,"error":"banned","message":"You cannot search for a while"})"));
	CHECK_EQ(e.code, std::string("banned"));
	CHECK_EQ(static_cast<unsigned long long>(e.until), 1700000300000ULL);
	e = LeagueParseError(Parse(R"({"matchId":42,"matchStatus":"ready","error":"in_match","message":"You already have a match"})"));
	CHECK_EQ(static_cast<unsigned long long>(e.matchId), 42ULL);
	e = LeagueParseError(Parse(R"({"contentKey":"c7d1","error":"wrong_content","message":"The season needs other gameplay content"})"));
	CHECK_EQ(e.contentKey, std::string("c7d1"));
	e = LeagueParseError(Parse(R"({"status":"cancelled","queueBanUntil":99})"));
	CHECK_EQ(static_cast<unsigned long long>(e.until), 99ULL);

	// Too many requests: the poll waits what the server asks, never less than its usual pace.
	e = LeagueParseError(Parse(R"({"retryAfter":2,"error":"rate_limited","message":"Too many requests; wait a moment"})"));
	CHECK_EQ(e.code, std::string("rate_limited"));
	CHECK_EQ(e.retryAfter, 2);
	CHECK_EQ(static_cast<int>(LeagueRetryAfterMs(429, e, 1000)), 2000);
	CHECK_EQ(static_cast<int>(LeagueRetryAfterMs(429, e, 5000)), 5000);
	e.retryAfter = 45;
	CHECK_EQ(static_cast<int>(LeagueRetryAfterMs(429, e, 3000)), 45000);
	CHECK_EQ(static_cast<int>(LeagueRetryAfterMs(429, LeagueError(), 0)), 5000);
	e.retryAfter = 100000;
	CHECK_EQ(static_cast<int>(LeagueRetryAfterMs(429, e, 0)), 3600000);
	// Anything else keeps the usual retry.
	CHECK_EQ(static_cast<int>(LeagueRetryAfterMs(503, e, 6000)), 6000);
	CHECK_EQ(static_cast<int>(LeagueRetryAfterMs(0, e, 6000)), 6000);
	CHECK_EQ(LeagueParseError(Parse(R"({"retryAfter":-3})")).retryAfter, 0);
}

void Backoff()
{
	CHECK(LeagueRetriable(0));
	CHECK(LeagueRetriable(200));
	CHECK(LeagueRetriable(408));
	CHECK(LeagueRetriable(429));
	CHECK(LeagueRetriable(503));
	CHECK(!LeagueRetriable(400));
	CHECK(!LeagueRetriable(404));
	CHECK(!LeagueRetriable(426));
	CHECK_EQ(LeagueParseRetryAfter("120"), 120);
	CHECK_EQ(LeagueParseRetryAfter(" 7\r\n"), 7);
	CHECK_EQ(LeagueParseRetryAfter("Wed, 21 Oct 2026 07:28:00 GMT"), 0);
	CHECK_EQ(LeagueParseRetryAfter(""), 0);
	CHECK_EQ(LeagueParseRetryAfter("-5"), 0);
	auto ms = [](int status, int fails, int retryAfter, int64_t normal, int64_t first, int64_t cap) {
		return static_cast<int>(LeagueBackoffMs(status, fails, retryAfter, normal, first, cap));
	};
	// A success keeps the pace; a failure that may pass doubles from the first wait, never below the pace, up to the cap.
	CHECK_EQ(ms(200, 0, 0, 120000, 30000, 1800000), 120000);
	CHECK_EQ(ms(0, 1, 0, 120000, 30000, 1800000), 120000);
	CHECK_EQ(ms(0, 3, 0, 120000, 30000, 1800000), 120000);
	CHECK_EQ(ms(503, 4, 0, 120000, 30000, 1800000), 240000);
	CHECK_EQ(ms(503, 30, 0, 120000, 30000, 1800000), 1800000);
	CHECK_EQ(ms(0, 1, 0, 5000, 6000, 60000), 6000);
	CHECK_EQ(ms(0, 2, 0, 5000, 6000, 60000), 12000);
	CHECK_EQ(ms(0, 5, 0, 5000, 6000, 60000), 60000);
	// A 429 waits what the server asks, even past the cap; Cloudflare's own, which says nothing, minutes.
	CHECK_EQ(ms(429, 1, 30, 5000, 6000, 60000), 30000);
	CHECK_EQ(ms(429, 1, 600, 5000, 6000, 60000), 600000);
	CHECK_EQ(ms(429, 1, 2, 5000, 6000, 60000), 5000);
	CHECK_EQ(ms(429, 1, 0, 5000, 6000, 1800000), 300000);
	CHECK_EQ(ms(429, 2, 0, 5000, 6000, 1800000), 600000);
	CHECK_EQ(ms(429, 9, 0, 5000, 6000, 1800000), 1800000);
	CHECK_EQ(ms(429, 1, 0, 5000, 6000, 60000), 60000);
	// A refusal that stays (an unofficial build, a page that does not exist) waits the cap at once.
	CHECK_EQ(ms(426, 1, 0, 120000, 30000, 1800000), 1800000);
	CHECK_EQ(ms(404, 1, 0, 0, 3000, 600000), 600000);
}

void MeBadgeTeamRank()
{
	LeagueMe me;
	CHECK(LeagueParseMe(Parse(R"({"steamId":"1","name":"Me","ranked":{"queue":"1v1","season":2,"tier":"centurion","division":2,"glory":964,
		"placementLeft":0},"ranked2v2":{"queue":"2v2","season":2,"tier":"tribune","division":3,"glory":1210,"placementLeft":0},
		"badge":{"kind":"rank","id":"2v2"},"badges":[]})"),
		me));
	const std::vector<LeagueBadgeChoice> choices = LeagueBadgeChoices(me);
	CHECK_EQ(static_cast<int>(choices.size()), 3);
	CHECK_EQ(choices[0].kind, std::string("rank"));
	CHECK(!choices[0].chosen);
	CHECK_EQ(choices[1].kind, std::string("rank"));
	CHECK_EQ(choices[1].id, std::string("2v2"));
	CHECK(choices[1].chosen);
	CHECK_EQ(TierNumber(choices[1].look.tier), TierNumber(LeagueTier::Tribune));
	CHECK_EQ(choices[2].kind, std::string("none"));
}

void MeBadges()
{
	LeagueMe me;
	CHECK(LeagueParseMe(Parse(R"({"steamId":"1","name":"Me","ranked":{"queue":"1v1","season":2,"tier":"centurion","division":2,"glory":964,
		"placementLeft":0,"shield":1,"wins":38,"losses":27,"position":147,"elite":false},"queueBanUntil":null,"badge":{"kind":"rank","id":"1v1"},
		"badges":[{"kind":"rank","id":"1v1","season":2,"tier":"centurion","division":2},{"kind":"season","id":1,"season":1,"tier":"tribune"},
		{"kind":"trophy","id":5,"season":1,"tier":"official","title":"Copa de Invierno"}]})"),
		me));
	CHECK_EQ(me.ranked.season, 2);
	CHECK_EQ(me.badgeKind, std::string("rank"));
	CHECK_EQ(me.badgeId, std::string("1v1"));
	CHECK_EQ(static_cast<int>(me.badges.size()), 3);
	CHECK_EQ(me.badges[1].season, 1);
	CHECK_EQ(me.badges[2].title, std::string("Copa de Invierno"));
	std::vector<LeagueBadgeChoice> choices = LeagueBadgeChoices(me);
	CHECK_EQ(static_cast<int>(choices.size()), 4);
	CHECK_EQ(choices[0].kind, std::string("rank"));
	CHECK(choices[0].chosen);
	CHECK(choices[0].look.kind == LeagueBadgeKind::Rank);
	CHECK_EQ(TierNumber(choices[0].look.tier), TierNumber(LeagueTier::Centurion));
	CHECK_EQ(choices[1].kind, std::string("season"));
	CHECK_EQ(choices[1].id, std::string("1"));
	CHECK_EQ(choices[2].kind, std::string("trophy"));
	CHECK_EQ(choices[2].id, std::string("5"));
	CHECK_EQ(choices[3].kind, std::string("none"));
	CHECK(!choices[3].chosen);

	CHECK(LeagueParseMe(Parse(R"({"steamId":"1","badge":{"kind":"none","id":null},"badges":[]})"), me));
	CHECK_EQ(me.badgeKind, std::string("none"));
	CHECK_EQ(me.badgeId, std::string());
	choices = LeagueBadgeChoices(me);
	CHECK_EQ(static_cast<int>(choices.size()), 2);
	CHECK(!choices[0].chosen);
	CHECK(choices[0].look.kind == LeagueBadgeKind::None);
	CHECK(choices[1].chosen);
	CHECK(LeagueParseMe(Parse(R"({"steamId":"1","badge":{"kind":"season","id":1},"badges":[{"kind":"season","id":1,"season":1,"tier":"tribune"}]})"), me));
	choices = LeagueBadgeChoices(me);
	CHECK(choices[1].chosen);
	CHECK(!choices[0].chosen);

	// The cups are one choice per metal, with how many; wearing any of them marks its metal.
	CHECK(LeagueParseMe(Parse(R"({"steamId":"1","badge":{"kind":"trophy","id":8},"badges":[{"kind":"trophy","id":7,"tier":"gold","title":"A"},
		{"kind":"trophy","id":8,"tier":"gold","title":"B"},{"kind":"trophy","id":9,"tier":"silver","title":"C"},{"kind":"trophy","id":10,"tier":"gold","title":"D"}]})"),
		me));
	choices = LeagueBadgeChoices(me);
	CHECK_EQ(static_cast<int>(choices.size()), 4);
	CHECK_EQ(choices[1].kind, std::string("trophy"));
	CHECK_EQ(choices[1].id, std::string("7"));
	CHECK(choices[1].look.metal == LeagueMetal::Gold);
	CHECK_EQ(choices[1].look.count, 3);
	CHECK(choices[1].chosen);
	CHECK(choices[2].look.metal == LeagueMetal::Silver);
	CHECK_EQ(choices[2].look.count, 1);
	CHECK(!choices[2].chosen);
	CHECK_EQ(choices[3].kind, std::string("none"));
}

void Glory()
{
	LeagueGloryPlace p = LeagueGloryPlaceOf(0);
	CHECK_EQ(TierNumber(p.tier), TierNumber(LeagueTier::Recruit));
	CHECK_EQ(p.division, 3);
	CHECK_EQ(p.into, 0);
	CHECK(p.capped);
	p = LeagueGloryPlaceOf(299);
	CHECK_EQ(TierNumber(p.tier), TierNumber(LeagueTier::Recruit));
	CHECK_EQ(p.division, 1);
	CHECK_EQ(p.into, 99);
	p = LeagueGloryPlaceOf(964);
	CHECK_EQ(TierNumber(p.tier), TierNumber(LeagueTier::Centurion));
	CHECK_EQ(p.division, 3);
	CHECK_EQ(p.into, 64);
	p = LeagueGloryPlaceOf(1699);
	CHECK_EQ(TierNumber(p.tier), TierNumber(LeagueTier::Legate));
	CHECK_EQ(p.division, 2);
	CHECK(p.capped);
	// Legate I has no top: the Glory keeps adding up.
	p = LeagueGloryPlaceOf(1850);
	CHECK_EQ(TierNumber(p.tier), TierNumber(LeagueTier::Legate));
	CHECK_EQ(p.division, 1);
	CHECK_EQ(p.into, 150);
	CHECK(!p.capped);
	p = LeagueGloryPlaceOf(-20);
	CHECK_EQ(p.into, 0);

	LeagueTier t = LeagueTier::None;
	int d = 0;
	LeagueNextDivision(LeagueTier::Centurion, 2, t, d);
	CHECK_EQ(TierNumber(t), TierNumber(LeagueTier::Centurion));
	CHECK_EQ(d, 1);
	LeagueNextDivision(LeagueTier::Legionary, 1, t, d);
	CHECK_EQ(TierNumber(t), TierNumber(LeagueTier::Signifer));
	CHECK_EQ(d, 3);
	LeagueNextDivision(LeagueTier::Legate, 1, t, d);
	CHECK_EQ(TierNumber(t), TierNumber(LeagueTier::None));
	LeagueNextDivision(LeagueTier::Imperator, 0, t, d);
	CHECK_EQ(TierNumber(t), TierNumber(LeagueTier::None));

	CHECK_EQ(LeagueWinsToNext(964), 2);
	CHECK_EQ(LeagueWinsToNext(999), 1);
	CHECK_EQ(LeagueWinsToNext(900), 5);
	CHECK_EQ(LeagueWinsToNext(1800), 0);
}

void Countdown()
{
	CHECK_EQ(Pct(LeagueCountdownFraction(20000, 0)), 100);
	CHECK_EQ(Pct(LeagueCountdownFraction(20000, 10000)), 50);
	CHECK_EQ(Pct(LeagueCountdownFraction(20000, 25000)), 0);
	CHECK_EQ(Pct(LeagueCountdownFraction(60000, 0)), 100);
	CHECK_EQ(LeagueCountdownSeconds(20000, 0), 20);
	CHECK_EQ(LeagueCountdownSeconds(20000, 7500), 13);
	CHECK_EQ(LeagueCountdownSeconds(20000, 19999), 1);
	CHECK_EQ(LeagueCountdownSeconds(20000, 20000), 0);
	CHECK_EQ(LeagueCountdownSeconds(20000, 30000), 0);
	CHECK_EQ(LeagueClockText(0), std::string("0:00"));
	CHECK_EQ(LeagueClockText(102000), std::string("1:42"));
	CHECK_EQ(LeagueClockText(-5), std::string("0:00"));
	CHECK_EQ(LeagueClockText(3723000), std::string("62:03"));
}

LeagueRankedResult Result(int before, int after, LeagueTier tb, int db, LeagueTier ta, int da, bool promoted, bool demoted, int shield = 0)
{
	LeagueRankedResult r;
	r.present = true;
	r.gloryBefore = before;
	r.gloryAfter = after;
	r.delta = after - before;
	r.tierBefore = tb;
	r.divisionBefore = db;
	r.tierAfter = ta;
	r.divisionAfter = da;
	r.promoted = promoted;
	r.demoted = demoted;
	r.shield = shield;
	return r;
}

void SteadyAnimation()
{
	const LeagueRankedResult win = Result(945, 964, LeagueTier::Centurion, 3, LeagueTier::Centurion, 3, false, false);
	CHECK(LeagueResultKindOf(win) == LeagueResultKind::Steady);
	CHECK_EQ(LeagueResultDurationMs(LeagueResultKind::Steady), 1200);
	LeagueResultFrame f = LeagueResultAt(win, 0);
	CHECK_EQ(Pct(f.bar), 45);
	CHECK_EQ(f.glory, 945);
	CHECK(!f.deltaShown);
	CHECK(!f.done);
	// From 300 ms the part to be won shows faintly and the delta appears.
	f = LeagueResultAt(win, 300);
	CHECK(f.deltaShown);
	CHECK_EQ(Pct(f.ghostFrom), 45);
	CHECK_EQ(Pct(f.ghostTo), 64);
	CHECK(!f.ghostLoss);
	float last = 0;
	int lastGlory = 0;
	for (uint32_t ms = 300; ms <= 1100; ms += 50) {
		f = LeagueResultAt(win, ms);
		CHECK(f.bar >= last);
		CHECK(f.glory >= lastGlory);
		last = f.bar;
		lastGlory = f.glory;
	}
	CHECK(LeagueResultAt(win, 1100).flash > 0);
	CHECK_EQ(LeagueResultAt(win, 1180).flash, 0);
	f = LeagueResultAt(win, 1200);
	CHECK(f.done);
	CHECK_EQ(Pct(f.bar), 64);
	CHECK_EQ(f.glory, 964);
	CHECK_EQ(Pct(f.ghostTo), 0);
	// Past the end, and skipping, is the end.
	CHECK_EQ(LeagueResultAt(win, 99999).glory, 964);
	// The delta counts up from 0 once it shows, and the sound of the win comes with it.
	CHECK_EQ(LeagueResultAt(win, 300).delta, 0);
	CHECK(LeagueResultAt(win, 700).delta > 0 && LeagueResultAt(win, 700).delta < 19);
	CHECK_EQ(LeagueResultAt(win, 1100).delta, 19);
	CHECK_EQ(LeagueResultCues(win, 200), 0);
	CHECK_EQ(LeagueResultCues(win, 300), kLeagueCueOutcome);
	CHECK_EQ(LeagueResultCues(win, 99999), kLeagueCueOutcome);

	const LeagueRankedResult loss = Result(964, 948, LeagueTier::Centurion, 3, LeagueTier::Centurion, 3, false, false);
	f = LeagueResultAt(loss, 400);
	CHECK(f.ghostLoss);
	CHECK_EQ(Pct(f.ghostFrom), 48);
	CHECK_EQ(Pct(f.ghostTo), 64);
	f = LeagueResultAt(loss, 1200);
	CHECK_EQ(Pct(f.bar), 48);
	CHECK_EQ(f.glory, 948);
}

void PromotionAnimation()
{
	const LeagueRankedResult up = Result(288, 309, LeagueTier::Recruit, 1, LeagueTier::Legionary, 3, true, false, 3);
	CHECK(LeagueResultKindOf(up) == LeagueResultKind::Promotion);
	LeagueResultFrame f = LeagueResultAt(up, 0);
	CHECK_EQ(Pct(f.bar), 88);
	CHECK(f.deltaShown);
	CHECK_EQ(TierNumber(f.tier), TierNumber(LeagueTier::Recruit));
	CHECK_EQ(f.oldAlpha, 255);
	f = LeagueResultAt(up, 650);
	CHECK_EQ(Pct(f.bar), 100);
	CHECK_EQ(f.glory, 300);
	CHECK(f.oldAlpha < 255 && f.oldAlpha > 102);
	CHECK(!f.switched);
	f = LeagueResultAt(up, 1100);
	CHECK(f.switched);
	CHECK_EQ(TierNumber(f.tier), TierNumber(LeagueTier::Legionary));
	CHECK_EQ(f.division, 3);
	CHECK(f.newScale > 85 && f.newScale < 100);
	CHECK(f.rays > 0);
	CHECK_EQ(Pct(f.bar), 0);
	CHECK(!f.shieldShown);
	f = LeagueResultAt(up, 2400);
	CHECK(f.done);
	CHECK_EQ(Pct(f.bar), 9);
	CHECK_EQ(f.glory, 309);
	CHECK_EQ(f.newScale, 100);
	CHECK_EQ(f.newAlpha, 255);
	CHECK(f.shieldShown);
	CHECK_EQ(f.rays, 160);

	// A division of the same rank: no rays.
	const LeagueRankedResult division = Result(1190, 1205, LeagueTier::Centurion, 1, LeagueTier::Tribune, 3, true, false, 3);
	CHECK(LeagueResultAt(division, 2400).rays > 0);
	const LeagueRankedResult same = Result(895, 912, LeagueTier::Signifer, 1, LeagueTier::Centurion, 3, true, false, 3);
	CHECK(LeagueResultAt(same, 2400).rays > 0);
	const LeagueRankedResult step = Result(1095, 1110, LeagueTier::Centurion, 2, LeagueTier::Centurion, 1, true, false, 0);
	CHECK_EQ(LeagueResultAt(step, 2400).rays, 0);
	CHECK(!LeagueResultAt(step, 2400).shieldShown);
	CHECK_EQ(LeagueResultCues(up, 0), kLeagueCueOutcome);
	CHECK_EQ(LeagueResultCues(up, 800), kLeagueCueOutcome | kLeagueCueRank);
	CHECK_EQ(LeagueResultAt(up, 2400).delta, 21);
}

void DemotionAndPlacement()
{
	const LeagueRankedResult down = Result(600, 575, LeagueTier::Signifer, 3, LeagueTier::Legionary, 1, false, true);
	CHECK(LeagueResultKindOf(down) == LeagueResultKind::Demotion);
	LeagueResultFrame f = LeagueResultAt(down, 200);
	CHECK_EQ(Pct(f.bar), 0);
	CHECK(f.deltaShown);
	CHECK_EQ(f.oldAlpha, 255);
	f = LeagueResultAt(down, 1000);
	CHECK(f.switched);
	CHECK_EQ(TierNumber(f.tier), TierNumber(LeagueTier::Legionary));
	CHECK_EQ(Pct(f.bar), 100);
	CHECK(f.newAlpha > 0 && f.newAlpha < 255);
	f = LeagueResultAt(down, 1800);
	CHECK(f.done);
	CHECK_EQ(Pct(f.bar), 75);
	CHECK_EQ(f.glory, 575);
	CHECK(f.ghostLoss);
	CHECK_EQ(Pct(f.ghostFrom), 75);
	CHECK_EQ(Pct(f.ghostTo), 100);
	CHECK_EQ(f.rays, 0);

	LeagueRankedResult placing = Result(0, 0, LeagueTier::None, 0, LeagueTier::None, 0, false, false);
	placing.placementLeft = 3;
	CHECK(LeagueResultKindOf(placing) == LeagueResultKind::Placement);
	CHECK(LeagueResultAt(placing, 600).done);
	CHECK(!LeagueResultAt(placing, 600).deltaShown);

	const LeagueRankedResult placed = Result(0, 812, LeagueTier::None, 0, LeagueTier::Signifer, 1, false, false);
	CHECK(LeagueResultKindOf(placed) == LeagueResultKind::PlacementDone);
	f = LeagueResultAt(placed, 300);
	CHECK_EQ(TierNumber(f.tier), TierNumber(LeagueTier::None));
	f = LeagueResultAt(placed, 2000);
	CHECK(f.done);
	CHECK_EQ(TierNumber(f.tier), TierNumber(LeagueTier::Signifer));
	CHECK_EQ(f.glory, 812);
	CHECK_EQ(Pct(f.bar), 12);
	CHECK(f.rays > 0);
}

void History()
{
	// As the server lists the player's games (GET /v1/league/matches?mine=1).
	LeagueHistoryPage page;
	CHECK(LeagueParseHistory(Parse(R"({"matches":[
		{"id":41,"playedAt":1700000900000,"durationMs":1442000,"map":{"name":"mountain_passes","size":"medium"},
		 "opponent":{"steamId":"76561198000000002","name":"Ambiorix","tier":"centurion","division":2},"myCiv":"rome","opponentCiv":"gauls",
		 "result":"win","gloryDelta":19,"placed":false,"endedBy":"victory"},
		{"id":40,"playedAt":1700000500000,"durationMs":null,"map":{"name":"continent","size":"small"},
		 "opponent":{"steamId":"76561198000000003","name":null,"tier":null,"division":null},"myCiv":null,"opponentCiv":null,
		 "result":"pending","gloryDelta":null,"placed":false,"endedBy":null},
		{"id":39,"playedAt":1700000100000,"durationMs":900000,"map":{"name":"island","size":"small"},
		 "opponent":{"steamId":"76561198000000004","name":"Livia","tier":"imperator","division":null},"myCiv":"carthage","opponentCiv":"egypt",
		 "result":"loss","gloryDelta":null,"placed":true,"endedBy":"opponent_left"},
		{"id":38,"playedAt":1700000000000,"durationMs":60000,"map":{"name":"island"},"opponent":{"steamId":"5"},"result":"void","gloryDelta":0},
		{"id":37,"playedAt":1699999000000,"durationMs":60000,"map":null,"opponent":{"steamId":"6"},"result":"disputed","gloryDelta":-12},
		{"id":0,"playedAt":1},"junk"],"more":true})"),
		page));
	CHECK(page.more);
	CHECK_EQ(static_cast<int>(page.games.size()), 5);
	const LeagueHistoryGame &won = page.games[0];
	CHECK_EQ(static_cast<int>(won.id), 41);
	CHECK(won.result == LeagueGameResult::Win);
	CHECK(won.hasDelta);
	CHECK_EQ(won.gloryDelta, 19);
	CHECK(!won.placed);
	CHECK_EQ(won.map.name, std::string("mountain_passes"));
	CHECK_EQ(won.map.size, std::string("medium"));
	CHECK_EQ(won.opponent.name, std::string("Ambiorix"));
	CHECK_EQ(TierNumber(won.opponent.tier), TierNumber(LeagueTier::Centurion));
	CHECK_EQ(won.opponent.division, 2);
	CHECK_EQ(won.myCiv, std::string("rome"));
	CHECK_EQ(won.opponentCiv, std::string("gauls"));
	CHECK_EQ(static_cast<int>(won.durationMs), 1442000);
	CHECK_EQ(won.endedBy, std::string("victory"));
	// What the server does not know yet stays empty.
	const LeagueHistoryGame &pending = page.games[1];
	CHECK(pending.result == LeagueGameResult::Pending);
	CHECK(!pending.hasDelta);
	CHECK_EQ(static_cast<int>(pending.durationMs), 0);
	CHECK(pending.opponent.name.empty());
	CHECK_EQ(TierNumber(pending.opponent.tier), TierNumber(LeagueTier::None));
	CHECK(pending.myCiv.empty());
	// The game that ended the placement places, it gives no Glory.
	const LeagueHistoryGame &placed = page.games[2];
	CHECK(placed.placed);
	CHECK(!placed.hasDelta);
	CHECK(placed.result == LeagueGameResult::Loss);
	CHECK_EQ(TierNumber(placed.opponent.tier), TierNumber(LeagueTier::Imperator));
	CHECK_EQ(placed.opponent.division, 0);
	CHECK(page.games[3].result == LeagueGameResult::Void);
	CHECK(page.games[3].hasDelta);
	CHECK(page.games[4].result == LeagueGameResult::Disputed);
	CHECK(page.games[4].map.name.empty());
	// The next page goes on before the last game of this one; there is none without more.
	CHECK_EQ(static_cast<unsigned long long>(LeagueHistoryNextBefore(page)), 1699999000000ULL);
	page.more = false;
	CHECK_EQ(static_cast<int>(LeagueHistoryNextBefore(page)), 0);
	CHECK(LeagueParseHistory(Parse(R"({"matches":[],"more":false})"), page));
	CHECK(page.games.empty());
	CHECK_EQ(static_cast<int>(LeagueHistoryNextBefore(page)), 0);
	CHECK(!LeagueParseHistory(Parse(R"({"rows":[]})"), page));
	CHECK(!LeagueParseHistory(Parse("[]"), page));

	// "Report a problem" stays open for a day after the game.
	const int64_t day = 24LL * 3600 * 1000;
	CHECK(LeagueDisputeOpen(1000, 1000 + day - 1));
	CHECK(!LeagueDisputeOpen(1000, 1000 + day));
	CHECK(!LeagueDisputeOpen(0, 5));
}

void StatsAndClock()
{
	LeagueStats s;
	CHECK(LeagueParseStats(Parse(R"({"searching":3,"playing":2,"gamesToday":14,"serverNow":1700000000000})"), s));
	CHECK_EQ(s.searching, 3);
	CHECK_EQ(s.playing, 2);
	CHECK_EQ(s.gamesToday, 14);
	CHECK_EQ(static_cast<unsigned long long>(s.serverNow), 1700000000000ULL);
	CHECK(LeagueParseStats(Parse(R"({"searching":0,"playing":-1})"), s));
	CHECK_EQ(s.searching, 0);
	CHECK_EQ(s.playing, 0);
	CHECK_EQ(s.gamesToday, 0);
	CHECK(!LeagueParseStats(Parse(R"({"error":"rate_limited"})"), s));

	// The answer was written about halfway between the request and its answer.
	CHECK_EQ(static_cast<int>(LeagueClockOffsetMs(1000500, 1000000, 1000200)), 400);
	// A computer 5 minutes ahead.
	CHECK_EQ(static_cast<int>(LeagueClockOffsetMs(1000000, 1300000, 1300000)), -300000);
	CHECK_EQ(static_cast<int>(LeagueClockOffsetMs(0, 1000, 1200)), 0);
	CHECK_EQ(static_cast<int>(LeagueClockOffsetMs(5000, 1000, 900)), 4000);

	// The queue and the match say the server's time.
	LeagueQueueAnswer q;
	CHECK(LeagueParseQueue(Parse(R"({"status":"searching","since":1000,"searching":2,"estimateSec":30,"serverNow":2500})"), q));
	CHECK_EQ(static_cast<int>(q.serverNow), 2500);
	CHECK(LeagueParseQueue(Parse(R"({"status":"idle","matchId":null,"serverNow":7})"), q));
	CHECK_EQ(static_cast<int>(q.serverNow), 7);
	LeagueMatchTicket t;
	CHECK(LeagueParseMatch(Parse(R"({"id":9,"status":"ready","serverNow":1700000000123})"), t));
	CHECK_EQ(static_cast<unsigned long long>(t.serverNow), 1700000000123ULL);
}

void BanAndPlacement()
{
	// 409 banned says why.
	LeagueError e = LeagueParseError(Parse(R"({"error":"banned","message":"You cannot search for a while","until":1700000300000,"kind":"desync"})"));
	CHECK_EQ(e.kind, std::string("desync"));
	CHECK_EQ(std::string(LeagueBanText(e.kind)), std::string("Too many of your games went out of sync: you can't search for a while."));
	CHECK_EQ(std::string(LeagueBanText("abandoned")), std::string("You left a ranked game: you can't search for a while."));
	CHECK_EQ(std::string(LeagueBanText("declined")), std::string("You declined or let a match go: you can't search for a while."));
	// An older server does not say why: declining is what locked the queue then.
	CHECK_EQ(std::string(LeagueBanText("")), std::string(LeagueBanText("declined")));

	// The end of the placement: `placed`, no delta, and the screen shows the rank reached.
	LeagueReportAnswer a;
	CHECK(LeagueParseReportAnswer(Parse(R"({"status":"confirmed","ranked":{"gloryBefore":0,"gloryAfter":975,"delta":null,"placed":true,
		"tierBefore":null,"divisionBefore":null,"tierAfter":"centurion","divisionAfter":2,"promoted":false,"demoted":false,"shield":0,"placementLeft":0}})"),
		a));
	CHECK(a.ranked.placed);
	CHECK_EQ(a.ranked.delta, 0);
	CHECK(LeagueResultKindOf(a.ranked) == LeagueResultKind::PlacementDone);
	// Even when the server had a provisional tier before it.
	a.ranked.tierBefore = LeagueTier::Signifer;
	a.ranked.divisionBefore = 1;
	CHECK(LeagueResultKindOf(a.ranked) == LeagueResultKind::PlacementDone);
	a.ranked.placed = false;
	CHECK(LeagueResultKindOf(a.ranked) != LeagueResultKind::PlacementDone);
	CHECK(!LeagueParseRankedResult(nullptr).placed);
}

void PlaceAndLines()
{
	// The place shows in the top half of the leaderboard only.
	CHECK(LeaguePlaceShown(1, 612));
	CHECK(LeaguePlaceShown(306, 612));
	CHECK(!LeaguePlaceShown(307, 612));
	CHECK(!LeaguePlaceShown(540, 612));
	CHECK(LeaguePlaceShown(1, 1));
	CHECK(!LeaguePlaceShown(0, 50));
	CHECK(!LeaguePlaceShown(3, 0));

	// The line under the last Imperator, only when one exists and someone who is not one follows.
	LeagueBoardRow imperator, praetorian, legate;
	imperator.tier = LeagueTier::Imperator;
	praetorian.tier = LeagueTier::Praetorian;
	legate.tier = LeagueTier::Legate;
	CHECK(LeagueImperatorLineAfter(imperator, &praetorian));
	CHECK(LeagueImperatorLineAfter(imperator, &legate));
	CHECK(!LeagueImperatorLineAfter(imperator, &imperator));
	CHECK(!LeagueImperatorLineAfter(imperator, nullptr));
	CHECK(!LeagueImperatorLineAfter(legate, &legate));
	CHECK(!LeagueImperatorLineAfter(praetorian, &legate));

	// Surrender from minute 5 of a ranked game; any time in the others.
	CHECK(!LeagueSurrenderAllowed(true, 0));
	CHECK(!LeagueSurrenderAllowed(true, 299999));
	CHECK(LeagueSurrenderAllowed(true, 300000));
	CHECK(LeagueSurrenderAllowed(false, 0));
}

void SeatsFromTicket()
{
	LeagueMatchTicket t;
	CHECK(LeagueParseMatch(Parse(R"({"id":9,"status":"playing","players":[{"steamId":"11","name":"Me"},{"steamId":"22","name":"Other"}]})"), t));
	auto seat = [](int index, bool human, bool local, uint64_t id) {
		LeagueSeat s;
		s.index = index;
		s.human = human;
		s.local = local;
		s.steamId = id;
		return s;
	};
	// The game's names told neither account: this computer is the first player of the ticket, the other human the second.
	std::vector<LeagueSeat> seats = {seat(0, true, true, 0), seat(1, true, false, 0), seat(2, false, false, 0)};
	LeagueSeatsFromTicket(seats, t, 11);
	CHECK_EQ(static_cast<unsigned long long>(seats[0].steamId), 11ULL);
	CHECK_EQ(static_cast<unsigned long long>(seats[1].steamId), 22ULL);
	CHECK_EQ(static_cast<unsigned long long>(seats[2].steamId), 0ULL);
	// An account already told is kept.
	seats = {seat(0, true, true, 11), seat(1, true, false, 33)};
	LeagueSeatsFromTicket(seats, t, 11);
	CHECK_EQ(static_cast<unsigned long long>(seats[1].steamId), 33ULL);
	// Two humans not told apart: neither gets the other's account.
	seats = {seat(0, true, true, 11), seat(1, true, false, 0), seat(2, true, false, 0)};
	LeagueSeatsFromTicket(seats, t, 11);
	CHECK_EQ(static_cast<unsigned long long>(seats[1].steamId), 0ULL);
	CHECK_EQ(static_cast<unsigned long long>(seats[2].steamId), 0ULL);
}

}

int main()
{
	Season();
	Queue();
	Ticket();
	AbandonCost();
	Board();
	ReportAndErrors();
	Backoff();
	MeBadges();
	MeBadgeTeamRank();
	Glory();
	Countdown();
	SteadyAnimation();
	PromotionAnimation();
	DemotionAndPlacement();
	History();
	StatsAndClock();
	BanAndPlacement();
	PlaceAndLines();
	SeatsFromTicket();
	return test::Summary("leagueranked");
}
