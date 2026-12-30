// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cmath>
#include <cstdlib>
#include <map>
#include <string>

#include "core/clans.h"
#include "core/leagueteam.h"

namespace {

Json Parse(const std::string &text)
{
	Json j;
	CHECK(Json::Parse(text, j));
	return j;
}

const std::string kRow = R"("place":2,"id":7,"tag":"LEG","name":"Legio X","emblem":"1|romano|liso|c3c9cd|4b5157|4b5157","join":"open","active":1,"points":3100,"wins":4,"losses":1)";
// The ladder counts the members and the page lists them, under the same name.
const std::string kPage = "{" + kRow + R"(,"members":[{"steamId":"76561198000000001","name":"Marco","role":"leader","glory":2100,"counts":true,"active":true,"seenDay":20815,"joinedAt":5},
	{"steamId":"76561198000000002","name":null,"role":"duke","glory":null,"counts":false,"active":false,"seenDay":null,"joinedAt":6},{"name":"nobody"}],
	"seasons":[{"season":0,"place":1,"points":900}],
	"battles":[{"id":3,"at":77,"won":true,"size":2,"durationMs":1500000,"map":"Delta","counted":false,"challenge":null,"rival":{"id":9,"tag":"ORD","name":"Orda","emblem":""}},{"id":4,"rival":null},{"id":5,"at":70,"won":false,"size":3,"durationMs":null,"map":"Delta","rival":{"id":9,"tag":"ORD","name":"Orda","emblem":""}}],"renameAt":99})";

void Lookup()
{
	std::map<uint64_t, LeagueLookupEntry> out;
	CHECK(LeagueParsePlayersLookup(Parse(R"({"1":{"patron":null,"badge":null,"linked":true},"2":{"clan":null},
		"3":{"clan":{"id":7,"tag":"LEG","name":"Legio X","emblem":"e","role":"officer"}},"4":{"clan":{"id":0,"tag":"LEG"}},"5":{"clan":"x"}})"), out));
	CHECK(!out[1].clan.Shown());
	CHECK(!out[2].clan.Shown());
	CHECK(out[3].clan.Shown() && out[3].clan.role == ClanRole::Officer);
	CHECK_EQ(out[3].clan.tag, std::string("LEG"));
	CHECK(!out[4].clan.Shown());
	CHECK(!out[5].clan.Shown());
}

void Reading()
{
	ClanBoard board;
	CHECK(ParseClanBoard(Parse(R"({"total":40,"offset":0,"rows":[{)" + kRow + R"(,"members":2},{"id":0},5]})"), board));
	CHECK_EQ(board.total, 40);
	CHECK_EQ(board.rows.size(), 1u);
	CHECK(board.rows[0].place == 2 && board.rows[0].members == 2);
	CHECK(board.rows[0].join == ClanJoin::Open);
	CHECK(!ParseClanBoard(Parse(R"({"error":"not_found"})"), board));

	ClanPage page;
	CHECK(ParseClanPage(Parse(R"({"clan":)" + kPage + "}"), page));
	CHECK_EQ(page.members.size(), 2u);
	CHECK_EQ(page.row.members, 2);
	CHECK(page.members[0].role == ClanRole::Leader && page.members[0].glory == 2100 && page.members[0].counts);
	CHECK(page.members[0].seenDay == 20815 && page.members[1].seenDay == 0);
	CHECK(page.members[1].role == ClanRole::Member && page.members[1].glory == -1 && page.members[1].name.empty());
	CHECK_EQ(page.seasons.size(), 1u);
	CHECK_EQ(page.battles.size(), 2u);
	CHECK(page.battles[0].durationMs == 1500000 && page.battles[1].durationMs == 0);
	CHECK(page.battles[0].won && !page.battles[0].counted && !page.battles[0].challenge && page.battles[0].rival.tag == "ORD");
	CHECK(!ParseClanPage(Parse(R"({"clan":null})"), page));
	CHECK(!page.Present());

	ClanMine mine;
	CHECK(ParseClanMine(Parse(R"({"clan":)" + kPage + R"(,"role":"officer","requests":[{"steamId":"5","name":"Livia","at":1}],"invited":[],"invites":[],"asked":[],
		"challenges":[{"id":1,"sent":false,"status":"sent","size":2,"bestOf":3,"wins":0,"losses":0,"endsAt":50,"rival":{"id":9,"tag":"ORD","name":"Orda","emblem":""}},
			{"id":2,"sent":true,"status":"later","rival":{"id":9,"tag":"ORD"}}]})"), mine));
	CHECK(mine.clan.Present() && mine.role == ClanRole::Officer && mine.Runs());
	CHECK(mine.renameAt == 99);
	CHECK_EQ(mine.requests.size(), 1u);
	CHECK_EQ(mine.challenges.size(), 1u);
	CHECK(!mine.challenges[0].sent && !mine.challenges[0].on && !mine.challenges[0].done);

	CHECK(ParseClanMine(Parse(R"({"clan":null,"role":null,"requests":[],"invited":[],"invites":[{"id":7,"tag":"LEG","name":"Legio X","emblem":"","members":3,"from":"Marco","at":8}],
		"asked":[{"id":9,"tag":"ORD","name":"Orda","emblem":"","members":1,"from":null,"at":9}],"challenges":[]})"), mine));
	CHECK(!mine.clan.Present() && mine.role == ClanRole::None && !mine.Runs());
	CHECK(mine.invites.size() == 1 && mine.invites[0].from == "Marco" && mine.asked.size() == 1);
	CHECK(!ParseClanMine(Parse(R"({"error":"rate_limited"})"), mine));
	CHECK(!ParseClanMine(Parse("[]"), mine));

	LeaguePartyState party;
	CHECK(LeagueParseParty(Parse(R"({"party":null,"invites":[],"clan":{"invites":1,"requests":2,"challenges":1}})"), party));
	CHECK_EQ(party.clan.Total(), 4);
	CHECK(LeagueParseParty(Parse(R"({"party":null,"invites":[]})"), party));
	CHECK_EQ(party.clan.Total(), 0);
}

void Rules()
{
	CHECK(ClanCanRemove(ClanRole::Leader, ClanRole::Officer));
	CHECK(!ClanCanRemove(ClanRole::Leader, ClanRole::Leader));
	CHECK(ClanCanRemove(ClanRole::Officer, ClanRole::Member));
	CHECK(!ClanCanRemove(ClanRole::Officer, ClanRole::Officer));
	CHECK(!ClanCanRemove(ClanRole::Member, ClanRole::Member));
	for (const char *code : {"in_clan", "clan_full", "name_taken", "tag_taken", "joined_late", "renamed", "not_allowed", "invite_only", "clan_banned", "too_soon", "not_linked", "not_found", "no_clan",
			 "bad_emblem", "bad_name", "bad_tag", "too_many", "challenged", "too_few", "busy"}) {
		const ClanRefusal r = ClanRefusalOf(code);
		CHECK(r.text != nullptr);
		CHECK_EQ(std::string(r.text ? r.text : "").find("%s") != std::string::npos, r.arg != ClanRefusal::None);
	}
	CHECK(ClanRefusalOf("teapot").text == nullptr);

	CHECK_EQ(ClanTagTyped("\xC3\xB1" "am"), std::string("\xC3\x91" "AM"));
	CHECK_EQ(ClanTagTyped(" l-e.g \xC3\xA9x12"), std::string("LEGX"));
	CHECK_EQ(ClanTagTyped("\xF0\x9F\x98\x80\xff"), std::string());
	CHECK_EQ(ClanNameTyped("  Los   \xC3\x91" "andues\n"), std::string("Los \xC3\x91" "andues"));
	CHECK_EQ(ClanNameTyped("Le\xC3" "gio\xF0\x9F" "s"), std::string("Legios"));
	CHECK_EQ(ClanLetters(ClanNameTyped(std::string(60, 'a'))), kClanNameMax);
	CHECK_EQ(ClanLetters(ClanSearchTyped(std::string(90, 'a'))), 40);
	CHECK(!ClanNameOk("ab  ") && ClanNameOk("ab c") && !ClanNameOk(""));
	CHECK(ClanTagOk("\xC3\x91" "A") && !ClanTagOk("\xC3\x91") && !ClanTagOk("leg"));
}

void Calls()
{
	const auto line = [](const ClanAsk &a) {
		const ClanCall c = ClanCallOf(a);
		return std::string(c.method) + " " + c.path + (c.body.empty() ? "" : " " + c.body);
	};
	ClanAsk a;
	a.id = 7;
	a.steamId = "76561198000000002";
	CHECK_EQ(line(a), std::string("POST /v1/clans/7/join"));
	a.op = ClanOp::Unask;
	CHECK_EQ(line(a), std::string("DELETE /v1/clans/7/join"));
	a.op = ClanOp::DeclineChallenge;
	CHECK_EQ(line(a), std::string("POST /v1/clans/challenges/7/decline"));
	a.op = ClanOp::Unready;
	CHECK_EQ(line(a), std::string("POST /v1/clans/challenges/7/unready"));
	a.op = ClanOp::Ready;
	CHECK(line(a).find("POST /v1/clans/challenges/7/ready {") == 0);
	a.op = ClanOp::Remove;
	CHECK_EQ(line(a), std::string("DELETE /v1/clans/mine/members/76561198000000002"));
	a.op = ClanOp::DeclineRequest;
	CHECK_EQ(line(a), std::string("POST /v1/clans/mine/requests/76561198000000002/decline"));
	a.op = ClanOp::SetRole;
	a.role = ClanRole::Leader;
	CHECK_EQ(Parse(ClanCallOf(a).body).GetString("role"), std::string("leader"));
	a.op = ClanOp::Challenge;
	a.size = 2;
	a.bestOf = 5;
	CHECK_EQ(Parse(ClanCallOf(a).body).GetInt("bestOf"), 5);
	// Only what changed goes, so a name kept does not count as changing it.
	a.op = ClanOp::Change;
	a.emblem = "1|x";
	const Json body = Parse(ClanCallOf(a).body);
	CHECK(!body.Get("name") && !body.Get("tag") && body.GetString("emblem") == "1|x" && body.GetString("join") == "request");
	CHECK_EQ(std::string(ClanCallOf(a).method), std::string("PATCH"));
	CHECK(!body.Get("defence"));
	a.defence = 0;
	CHECK_EQ(Parse(ClanCallOf(a).body).GetInt("defence", -1), 0);
}

void Editing()
{
	ClanEditor e;
	e.Begin(PlainClanEmblem());
	CHECK(!e.CanUndo() && !e.CanRedo() && !e.Selected());
	CHECK(e.Add(2, 0xffffff));
	CHECK_EQ(e.selected, 0);
	// A drag of many moves is one step.
	e.Keep();
	for (int i = 1; i <= 30; i++) e.Place(i, -i);
	CHECK_EQ(e.Selected()->x, 30);
	e.Undo();
	CHECK_EQ(e.Selected()->x, 0);
	e.Redo();
	CHECK_EQ(e.Selected()->x, 30);
	// A click that moved nothing leaves no step.
	e.Keep();
	e.Undo();
	CHECK_EQ(e.Selected()->x, 0);
	e.Undo();
	CHECK(!e.CanUndo() && !e.Selected());
	e.Redo();
	e.Redo();
	CHECK_EQ(e.Selected()->x, 30);
	e.Undo();
	e.Keep();
	e.Stretch(200, 50);
	CHECK(!e.CanRedo());

	e.Place(400, -400);
	CHECK(e.Selected()->x == kClanMaxX && e.Selected()->y == -kClanMaxY && e.Selected()->wide == 200 && e.Selected()->high == 50);
	// Larger or smaller, it stays four times as wide as it is tall.
	e.Scale(*e.Selected(), 100);
	CHECK(e.Selected()->wide == kClanMaxSize && e.Selected()->high == kClanMaxSize / 4);
	e.Scale(*e.Selected(), 0);
	CHECK(e.Selected()->high == kClanMinSize && e.Selected()->wide == 4 * kClanMinSize);
	e.Stretch(1000, 0);
	CHECK(e.Selected()->wide == kClanMaxSize && e.Selected()->high == kClanMinSize);
	e.Opacity(0);
	CHECK_EQ(e.Selected()->opacity, kClanMinOpacity);
	e.Turn(190);
	CHECK_EQ(e.Selected()->turn, -170);
	e.Turn(-190);
	CHECK_EQ(e.Selected()->turn, 170);
	e.Mirror();
	CHECK(e.emblem.layers.size() == 2 && e.Selected()->x == -kClanMaxX && e.Selected()->turn == -170 && e.Selected()->flip);
	e.Remove();
	for (int i = 1; i < kClanLayers; i++) CHECK(e.Add(i, 0));
	CHECK(!e.Add(1, 0));
	e.Duplicate();
	CHECK_EQ(e.emblem.layers.size(), static_cast<size_t>(kClanLayers));
	e.Raise(-1, true);
	CHECK(e.selected == 0 && e.emblem.layers[0].symbol == kClanLayers - 1);
	e.Raise(1);
	CHECK(e.selected == 1 && e.emblem.layers[1].symbol == kClanLayers - 1);
	e.Remove();
	CHECK_EQ(e.selected, 0);
	e.Duplicate();
	CHECK(e.selected == 1 && e.emblem.layers[1].symbol == e.emblem.layers[0].symbol && !(e.emblem.layers[1] == e.emblem.layers[0]));
	while (e.Selected()) e.Remove();
	CHECK(e.emblem.layers.empty() && e.selected == -1);
	e.Remove();
	e.Duplicate();
	e.Raise(1);
	for (int i = 0; i < 200; i++) e.Whole(RandomClanEmblem(static_cast<uint32_t>(i)));
	int steps = 0;
	while (e.CanUndo() && steps < 1000) {
		e.Undo();
		steps++;
	}
	CHECK_EQ(steps, static_cast<int>(kClanUndo));
	ClanEmblem back;
	CHECK(ParseClanEmblem(ClanEmblemCode(e.emblem), back));
}

// Whatever its turn, a handle goes where it is taken.
void Pulling()
{
	for (int turn = -180; turn <= 180; turn += 15) {
		for (int handle = 0; handle < kClanHandles; handle++) {
			ClanEditor e;
			e.Begin(PlainClanEmblem());
			e.Add(20, 0);
			ClanLayer *l = e.Selected();
			l->x = 7;
			l->y = -4;
			l->wide = 80;
			l->high = 50;
			l->turn = turn;
			const ClanLayer from = *l;
			ClanSpot was[kClanHandles], now[kClanHandles];
			ClanLayerHandles(e.emblem, from, was);
			e.Pull(handle, from, was[handle].x, was[handle].y, was[handle].x, was[handle].y);
			CHECK(*l == from);
			const double cx = 57, cy = 56, k = handle == kClanKnob ? 1 : 1.3, a = handle == kClanKnob ? 0.4 : 0;
			const double dx = (was[handle].x - cx) * k, dy = (was[handle].y - cy) * k;
			const double x = cx + dx * std::cos(a) - dy * std::sin(a), y = cy + dx * std::sin(a) + dy * std::cos(a);
			e.Pull(handle, from, was[handle].x, was[handle].y, x, y);
			ClanLayerHandles(e.emblem, *l, now);
			CHECK(std::hypot(now[handle].x - x, now[handle].y - y) < (handle == kClanKnob ? 2 : 1.6));
			CHECK(l->x == from.x && l->y == from.y);
			if (handle < kClanSide) CHECK(l->wide > 100 && std::abs(l->wide * 5 - l->high * 8) <= 8);
			else if (handle < kClanKnob) CHECK((handle % 2 ? l->high : l->wide) == (handle % 2 ? from.high : from.wide));
		}
	}
}

}

int main()
{
	Lookup();
	Reading();
	Rules();
	Calls();
	Editing();
	Pulling();
	return test::Summary("clans");
}
