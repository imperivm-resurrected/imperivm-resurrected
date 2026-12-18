// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnsampling.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace {
using namespace turns;

Room Seats(unsigned local)
{
	Room r;
	r.lobby = 900;
	r.host = 2;
	r.local = local;
	r.roster = {134, 0, 789, 0, 319, 0, 0, 403};
	return r;
}

OnlineRoom Lobby(const Room &r)
{
	OnlineRoom lobby;
	lobby.id = lobby.info.id = r.lobby;
	lobby.info.owner = r.roster[r.host];
	lobby.owner = r.local == r.host;
	for (unsigned i : {7u, 4u, 0u, 2u}) {
		OnlineMember m;
		m.id = r.roster[i];
		m.me = i == r.local;
		m.owner = i == r.host;
		lobby.members.push_back(m);
	}
	return lobby;
}

std::vector<NetPeerStat> Stats(const Room &r, unsigned slow)
{
	std::vector<NetPeerStat> stats;
	for (unsigned i : {4u, 0u, 2u, 7u}) {
		if (i == r.local) continue;
		NetPeerStat s;
		s.id = r.roster[i];
		s.ping = r.local == slow || i == slow ? 500 : 30;
		s.quality = 1.0f;
		s.connected = true;
		stats.push_back(s);
	}
	return stats;
}

void Handoff(unsigned slow, unsigned expected)
{
	CostTable costs{};
	for (unsigned seat : {0u, 2u, 4u, 7u}) {
		const Room r = Seats(seat);
		auto lobby = Lobby(r);
		auto stats = Stats(r, slow);
		LobbySamples samples;
		for (unsigned n = 0; n < 10; ++n) {
			std::reverse(lobby.members.begin(), lobby.members.end());
			std::reverse(stats.begin(), stats.end());
			samples.Observe(lobby, 17, stats, 1000 * n);
		}
		lobby.info.playing = true;
		samples.Observe(lobby, 17, {}, 10020);
		CHECK(samples.Matches(r, 17, 12000));
		costs[seat] = samples.Read(r, 17, stats, 12000);
		for (unsigned i = 0; i < kSeats; ++i) {
			const unsigned value = i == seat || !r.roster[i] ? 0u : (seat == slow || i == slow ? 500u : 30u);
			CHECK_EQ(costs[seat][i], value);
		}
		CHECK_EQ(lobby.info.owner, 789u);
		CHECK_EQ(lobby.id, 900u);
		CHECK_EQ(lobby.members.size(), 4u);
		CHECK_EQ(lobby.owner, seat == 2);
	}
	CHECK_EQ(Elect(0x95, 2, costs).seat, expected);
}

void Freshness()
{
	Room r = Seats(0);
	auto lobby = Lobby(r);
	const auto good = Stats(r, 7);
	const auto slow = Stats(r, 2);
	LobbySamples samples;
	CHECK(!samples.Matches(r, 3, 0));
	CHECK_EQ(samples.Read(r, 3, good, 0)[7], 500u);
	samples.Observe(lobby, 3, good, 1000);
	samples.Observe(lobby, 3, slow, 1050);
	CHECK_EQ(samples.Read(r, 3, slow, 1100)[2], 30u);
	CHECK_EQ(samples.Read(r, 4, slow, 1100)[2], 500u);
	CHECK_EQ(samples.Read(r, 3, slow, 32000)[2], 500u);
	CHECK(!samples.Matches(r, 3, 900));
	auto changed = r;
	changed.roster[7] = 9001;
	CHECK(!samples.Matches(changed, 3, 1100));
	changed = r;
	changed.host = 4;
	CHECK(!samples.Matches(changed, 3, 1100));
	changed = r;
	changed.lobby++;
	CHECK(!samples.Matches(changed, 3, 1100));
	auto broken = good;
	broken[0].connected = false;
	CHECK_EQ(samples.Read(r, 3, broken, 1100)[4], 0u);
	samples.Observe(lobby, 3, slow, 2000);
	CHECK(samples.Read(r, 3, slow, 2100)[2] > 30);
	lobby.transfer.key = "other-owner";
	samples.Observe(lobby, 3, slow, 3000);
	CHECK(!samples.Matches(r, 3, 3000));
	lobby = Lobby(r);
	samples.Observe(lobby, 3, good, 4000);
	lobby.members.pop_back();
	samples.Observe(lobby, 3, good, 5000);
	CHECK(!samples.Matches(r, 3, 5100));
	lobby = Lobby(r);
	samples.Observe(lobby, 3, good, 6000);
	lobby.info.lan = true;
	samples.Observe(lobby, 3, good, 7000);
	CHECK(!samples.Matches(r, 3, 7100));
}

void IndependentBroadcast()
{
	const Room r = Seats(0);
	auto lobby = Lobby(r);
	auto stats = Stats(r, 7);
	NetPeerStat viewer;
	viewer.id = 5555;
	viewer.ping = 3000;
	viewer.connected = true;
	stats.push_back(viewer);
	LobbySamples samples;
	samples.Observe(lobby, 17, stats, 1000);
	lobby.info.specLobby = 77;
	lobby.info.watching = 3;
	samples.Observe(lobby, 17, stats, 2000);
	lobby.info.specLobby = 78;
	lobby.info.watching = 1;
	samples.Observe(lobby, 17, stats, 3000);
	CHECK(samples.Matches(r, 17, 3500));
	CHECK_EQ(samples.Read(r, 17, Stats(r, 2), 3500)[2], 30u);
	CHECK_EQ(samples.Read(r, 17, Stats(r, 2), 3500)[7], 500u);
	lobby.info.spectate = true;
	samples.Observe(lobby, 17, stats, 4000);
	CHECK(!samples.Matches(r, 17, 4100));
}
}

int main()
{
	Handoff(2, 0);
	Handoff(7, 2);
	Freshness();
	IndependentBroadcast();
	return test::Summary("turnsampling");
}
