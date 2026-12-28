// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnscope.h"
#include "net/turnseats.h"

namespace {
void CheckAccess(int visibility, bool password)
{
	OnlineRoom room;
	room.id = room.info.id = 42;
	room.info.visibility = visibility;
	room.info.password = password;
	CHECK(turns::PlayersRoom(room));
	room.info.specLobby = 77;
	room.info.specDelay = 30;
	CHECK(turns::PlayersRoom(room));
	room.info.watching = 3;
	room.info.spectators = 4;
	room.info.playing = true;
	CHECK(turns::PlayersRoom(room));
	const auto excluded = [&](auto change) {
		auto r = room;
		change(r);
		CHECK(!turns::PlayersRoom(r));
	};
	excluded([](auto &r) { r.id = 0; });
	// The league's matches too, whatever its rules for who drops.
	for (const char *tag : {"ranked:123", "tournament:123", "clan:123"}) {
		auto league = room;
		league.info.leagueTag = tag;
		league.info.dropAi = true;
		CHECK(turns::PlayersRoom(league));
	}
	// A saved match that goes on with the same players.
	auto saved = room;
	saved.info.saveName = "save";
	CHECK(turns::PlayersRoom(saved));
	excluded([](auto &r) { r.info.spectate = true; });
	excluded([](auto &r) { r.info.specLobby = r.id; });
	excluded([](auto &r) { r.info.specOnly = true; });
	// Whatever else the room is doing, its match has the only turns there are.
	saved.contentSync = true;
	saved.info.visibility = -1;
	CHECK(turns::PlayersRoom(saved));
	room.info.specLobby = 0;
	CHECK(turns::PlayersRoom(room));
	excluded([](auto &r) { r.info.spectate = true; });
	excluded([](auto &r) { r.info.specOnly = true; });
}
}

OnlineMember Member(uint64_t id, const char *name, int number, bool me = false)
{
	OnlineMember m;
	m.id = id;
	m.name = name;
	m.number = number;
	m.me = me;
	return m;
}

void Seats()
{
	using namespace turns;
	const std::vector<OnlineMember> four{Member(11, "Cayo", 1, true), Member(12, "Livia", 2), Member(13, "Bruto", 3), Member(14, "Bruto", 4)};
	std::array<uint64_t, kSeats> roster{};
	std::array<SeatFacts, kSeats> seats;
	// Through Steam: by the number, whatever the names say.
	seats[0] = {0, "Cayo"};
	seats[2] = {4, "Bruto"};
	seats[5] = {2, "Bruto"};
	seats[6] = {3, "x"};
	const auto unknown = [&](unsigned seat) { return roster[seat] == Session::Unknown(seat) && !Session::Known(roster[seat]); };
	CHECK(BindSeats(0x65, 0, seats, four, roster));
	CHECK(roster[0] == 11 && roster[2] == 14 && roster[5] == 12 && roster[6] == 13 && !roster[1]);
	// Straight to each other: by name, and two with the same one cannot be told apart.
	seats[2] = {0, "Bruto"};
	seats[5] = {0, "Livia"};
	seats[6] = {0, "Bruto"};
	CHECK(BindSeats(0x65, 0, seats, four, roster));
	CHECK(unknown(2) && roster[5] == 12 && unknown(6));
	// Unless one of them comes through Steam: the other is the only one left.
	seats[6].number = 3;
	CHECK(BindSeats(0x65, 0, seats, four, roster));
	CHECK(roster[2] == 14 && roster[5] == 12 && roster[6] == 13);
	// Two players, whatever the game calls the other one.
	const std::vector<OnlineMember> two{Member(12, "Livia", 2), Member(11, "Cayo", 1, true)};
	seats = {};
	CHECK(BindSeats(3, 0, seats, two, roster));
	CHECK(roster[0] == 11 && roster[1] == 12);
	// A number nobody has, somebody missing from the room, or one too many in it.
	seats[1].number = 9;
	CHECK(BindSeats(3, 0, seats, two, roster));
	CHECK(roster[1] == 12);
	seats[1].number = 0;
	CHECK(BindSeats(7, 0, seats, two, roster));
	CHECK(unknown(1) && unknown(2));
	CHECK(BindSeats(3, 0, seats, four, roster));
	CHECK(unknown(1));
	CHECK(!BindSeats(3, 2, seats, two, roster));
	CHECK(!BindSeats(3, 0, seats, {}, roster));
}

// Every player of a Steam room is reached through Steam, whatever the host says of where they came from.
void Addresses()
{
	using namespace turns;
	const std::vector<OnlineMember> three{Member(11, "Cayo", 3, true), Member(12, "Livia", 1), Member(13, "Bruto", 2)};
	const std::array<std::string, kSeats> names{"Livia", "Bruto", "Cayo"};
	const uint32_t own = 0xc0a80132, lan = 0x19010203;
	std::array<uint32_t, kSeats> at{0x7f4d0001, 0x7f4d0002, own};
	auto done = AddressesThroughSteam(2, names, three, at);
	CHECK(!done.changed && !done.unknown);
	CHECK(at[0] == 0x7f4d0001 && at[1] == 0x7f4d0002 && at[2] == own);
	// A guest who came to the host by another network: this computer keeps its own address, by which the game knows itself.
	at = {0x7f4d0001, lan, own};
	done = AddressesThroughSteam(2, names, three, at);
	CHECK_EQ(done.changed, 2u);
	CHECK(!done.unknown && at[0] == 0x7f4d0001 && at[1] == 0x7f4d0002 && at[2] == own && !at[3]);
	// Everybody by that network, and that guest's own view of it.
	at = {0x19010204, lan, own};
	done = AddressesThroughSteam(2, names, three, at);
	CHECK(done.changed == 3u && at[0] == 0x7f4d0001 && at[1] == 0x7f4d0002);
	// A name the room does not have: the only one left. With one more in the room, nobody can say, and it stays.
	at = {0x7f4d0001, lan, own};
	done = AddressesThroughSteam(2, {"Livia", "?", "Cayo"}, three, at);
	CHECK(done.changed == 2u && at[1] == 0x7f4d0002);
	auto more = three;
	more.push_back(Member(14, "Marco", 4));
	at = {0x7f4d0001, lan, own};
	done = AddressesThroughSteam(2, {"Livia", "?", "Cayo"}, more, at);
	CHECK(!done.changed && done.unknown == 2u && at[1] == lan);
	// Without their number yet, or without this computer in the room, nothing is touched.
	auto pending = three;
	pending[2].number = 0;
	at = {0x7f4d0001, lan, own};
	done = AddressesThroughSteam(2, names, pending, at);
	CHECK(!done.changed && done.unknown == 2u && at[1] == lan);
	done = AddressesThroughSteam(2, names, {}, at);
	CHECK(!done.changed && at[1] == lan);
	done = AddressesThroughSteam(kSeats, names, three, at);
	CHECK(!done.changed && at[1] == lan);
}

// Who the room still has in it, while somebody's seat is not known.
void RoomMembers()
{
	using namespace turns;
	OnlineRoom online;
	online.id = 42;
	online.info.playing = true;
	online.info.startedMs = 902;
	online.info.owner = 112;
	online.members = {Member(111, "Cayo", 1, true), Member(112, "Livia", 2), Member(113, "Bruto", 3)};
	online.members[1].owner = true;
	Room room;
	room.lobby = 42;
	room.match = 902;
	room.roster = {111, Session::Unknown(1), Session::Unknown(2)};
	unsigned mask = 0, owner = 0;
	CHECK(Membership(online, room, 111, mask, owner));
	CHECK_EQ(mask, 7u);
	CHECK_EQ(owner, kSeats);
	room.roster[2] = 112;
	CHECK(Membership(online, room, 111, mask, owner));
	CHECK_EQ(mask, 7u);
	CHECK_EQ(owner, 2u);
	// Nobody is left in the room who could be the one missing.
	online.members.pop_back();
	CHECK(Membership(online, room, 111, mask, owner));
	CHECK_EQ(mask, 5u);
	// Somebody who comes back is not a player yet, but a room whose owner is one of them says nothing.
	room.roster[1] = 113;
	online.members.push_back(Member(114, "Bruto", 4));
	CHECK(Membership(online, room, 111, mask, owner));
	CHECK_EQ(mask, 5u);
	std::swap(online.members[1].owner, online.members[2].owner);
	online.info.owner = 114;
	CHECK(!Membership(online, room, 111, mask, owner));
}

int main()
{
	Seats();
	Addresses();
	RoomMembers();
	CheckAccess(0, false);
	CheckAccess(0, true);
	CheckAccess(1, false);
	CheckAccess(2, false);
	return test::Summary("turnscope");
}
