// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/peerdelay.h"

namespace {
void RollingMaxAndCount()
{
	PeerDelayWindow w;
	const uint64_t start = 0xfffffffeu;
	CHECK(w.Stats(start).empty());
	w.Note(start, 100, 127, 77, 1, 2, 300);
	w.Note(start, 100, 127, 77, 1, 2, 320);
	w.Note(start + 1, 101, 127, 77, 1, 2, 250);
	w.Note(start + 1, 102, 127, 77, 1, 2, 251);
	w.Note(start + 1, 102, 127, 77, 0, 2, 0);
	w.Note(start + 2, 103, 192, 168, 1, 2, 999);
	w.Note(start + 2, 103, 127, 77, 0, 0, 999);
	w.Note(start + 2, 103, 127, 77, 0, 256, 999);
	w.Note(start + 2, 103, 127, 77, 1, 2, 100001);
	auto stats = w.Stats(start + 29999);
	CHECK_EQ(stats.size(), 2u);
	if (stats.size() != 2) return;
	CHECK_EQ(stats[0].number, 2);
	CHECK_EQ(stats[0].maxMs, 0);
	CHECK_EQ(stats[0].over250, 0u);
	CHECK_EQ(stats[1].number, 258);
	CHECK_EQ(stats[1].maxMs, 320);
	CHECK_EQ(stats[1].over250, 2u);
	stats = w.Stats(start + 30000);
	CHECK_EQ(stats.size(), 2u);
	if (stats.size() != 2) return;
	CHECK_EQ(stats[1].maxMs, 251);
	CHECK_EQ(stats[1].over250, 1u);
	CHECK(w.Stats(start + 30001).empty());
}

void Pings(PeerDelayWindow &w, uint64_t at, int first = 400, int second = 30)
{
	w.SamplePings(at, 500, {{1, 101, first}, {2, 102, second}});
}

void Turn(PeerDelayWindow &w, uint64_t at, uint32_t tick, unsigned a, unsigned b, unsigned interval = 710)
{
	Pings(w, at);
	w.Note(at, tick, 127, 77, 0, 1, a);
	w.Note(at, tick, 127, 77, 0, 2, b);
	w.CompleteTurn(at, tick, interval, 120);
}

void EvidenceMatchesRealStalls()
{
	PeerDelayWindow w;
	Turn(w, 1000, 11, 570, 21);
	CHECK(w.Evidence(1100).empty());
	Turn(w, 2000, 12, 565, 38);
	auto evidence = w.Evidence(2000);
	CHECK_EQ(evidence.size(), 1u);
	if (evidence.empty()) return;
	CHECK_EQ(evidence[0].number, 1);
	CHECK(evidence[0].ticks == (std::vector<uint32_t>{11, 12}));
	CHECK_EQ(evidence[0].firstRecentTick, 11u);
	Pings(w, 9000);
	evidence = w.Evidence(9000);
	CHECK_EQ(evidence.size(), 1u);
	if (evidence.empty()) return;
	CHECK_EQ(evidence[0].firstRecentTick, 12u);
	CHECK(w.Evidence(10000).empty());
	Turn(w, 29500, 13, 568, 17);
	evidence = w.Evidence(31000);
	CHECK_EQ(evidence.size(), 1u);
	if (evidence.empty()) return;
	CHECK(evidence[0].ticks == (std::vector<uint32_t>{12, 13}));
	CHECK_EQ(evidence[0].firstRecentTick, 13u);
	CHECK(w.Evidence(32000).empty());
}

void AmbiguousStalls()
{
	PeerDelayWindow w;
	Turn(w, 1000, 1, 600, 15);
	Turn(w, 1100, 1, 600, 15);
	Turn(w, 1500, 2, 248, 503);
	Turn(w, 2300, 3, 567, 260);
	// The second turn has an independent late source, so neither player can be singled out.
	CHECK(w.Evidence(2500).empty());
	Turn(w, 11000, 4, 550, 3);
	CHECK(!w.Evidence(11001).empty());
	Turn(w, 12400, 5, 3, 560);
	CHECK(w.Evidence(12500).empty());
}

void IncompleteTurnsNeverQualify()
{
	PeerDelayWindow w;
	Turn(w, 500, 1, 670, 5);
	Turn(w, 1000, 2, 670, 5, 370);
	Turn(w, 1500, 3, 251, 5, 1510);
	Turn(w, 2500, 4, 320, 220, 440);
	w.Note(3500, 5, 127, 77, 0, 1, 750);
	w.CompleteTurn(3500, 5, 870, 120);
	w.Note(4500, 6, 127, 77, 0, 1, 750);
	w.Note(4500, 6, 127, 77, 0, 2, 14);
	w.CompleteTurn(4500, 7, 870, 120);
	w.Note(5500, 8, 127, 77, 0, 1, 750);
	w.Note(5500, 8, 127, 77, 0, 2, 14);
	w.Note(5500, 8, 192, 168, 0, 1, 251);
	w.CompleteTurn(5500, 8, 870, 120);
	Turn(w, 6500, 9, 9000, 5, 550);
	CHECK(w.Evidence(6501).empty());
}

void SharedStallRevokesEarlierEvidence()
{
	PeerDelayWindow w;
	bool shared = true;
	CHECK(w.Evidence(500, &shared).empty());
	CHECK(!shared);
	Turn(w, 1000, 1, 570, 5);
	CHECK(w.Evidence(1000, &shared).empty());
	CHECK(!shared);
	Turn(w, 1200, 2, 20, 5, 150);
	Turn(w, 2300, 3, 580, 5);
	CHECK(!w.Evidence(2300, &shared).empty());
	CHECK(!shared);
	Turn(w, 2900, 4, 590, 555);
	CHECK(w.Evidence(2900, &shared).empty());
	CHECK(shared);
	Turn(w, 4000, 5, 590, 5);
	Pings(w, 10899);
	CHECK(w.Evidence(10899).empty());
	CHECK(!w.Evidence(10900).empty());
	Turn(w, 11200, 6, 5, 580);
	CHECK(w.Evidence(11201, &shared).empty());
	CHECK(shared);
	// A stall without arrivals on the completed turn cannot certify an earlier source either.
	w.CompleteTurn(20000, 7, 750, 120);
	Turn(w, 21000, 8, 590, 5);
	CHECK(w.Evidence(21000, &shared).empty());
	CHECK(!shared);
}

NetTurnPackets Packets(unsigned firstAge, unsigned secondAge)
{
	NetTurnPackets packets;
	packets.peers[0] = {1, firstAge};
	packets.peers[1] = {2, secondAge};
	packets.count = 2;
	return packets;
}

void PacketArrivalsAndSteamPings()
{
	PeerDelayWindow w;
	const auto late = Packets(10, 630);
	Pings(w, 1000);
	w.CompleteTurn(1100, 1, 620, 120, late);
	w.CompleteTurn(1800, 2, 690, 120, late);
	CHECK_EQ(w.Evidence(1800).size(), 1u);
	CHECK(w.Evidence(3500).empty());
	Pings(w, 3500, 250, 10);
	CHECK(w.Evidence(3500).empty());
	Pings(w, 3600, -1, 10);
	CHECK(w.Evidence(3600).empty());
	Pings(w, 3700, 400, -1);
	CHECK(w.Evidence(3700).empty());
	Pings(w, 3800, 390, 280);
	w.CompleteTurn(4000, 3, 690, 120, late);
	bool shared = false;
	CHECK(w.Evidence(4000, &shared).empty());
	CHECK(shared);
	w.SamplePings(4500, 500, {{1, 999, 470}, {2, 102, 15}});
	CHECK(w.Evidence(4500).empty());
	w.SamplePings(4600, 501, {{1, 999, 470}, {2, 102, 15}});
	w.CompleteTurn(4700, 10, 690, 120, late);
	CHECK(w.Evidence(4700).empty());
	w.CompleteTurn(5500, 11, 690, 120, late);
	CHECK_EQ(w.Evidence(5500).size(), 1u);
	w.SamplePings(5600, 502, {{1, 999, 470}, {2, 102, 15}});
	CHECK(w.Evidence(5600).empty());
}

void PingAloneAndConflicts()
{
	const auto late = Packets(5, 600);
	PeerDelayWindow w;
	Pings(w, 1000);
	w.CompleteTurn(1120, 1, 120, 120, late);
	w.CompleteTurn(1240, 2, 120, 120, late);
	CHECK(w.Evidence(1240).empty());
	for (auto packets : {Packets(10, 20), Packets(500, 20), Packets(600, 1600)}) {
		w = {};
		Pings(w, 1000);
		w.CompleteTurn(1500, 1, 700, 120, packets);
		w.CompleteTurn(2200, 2, 700, 120, packets);
		CHECK(w.Evidence(2200).empty());
	}
	w = {};
	Pings(w, 1000);
	for (uint32_t tick = 1; tick <= 2; tick++) w.CompleteTurn(1500, tick, 551, 300, Packets(250, 510));
	CHECK(w.Evidence(1500).empty());
	w = {};
	w.SamplePings(1000, 500, {{1, 101, 400}, {2, 102, 40}, {3, 103, 50}});
	auto competing = Packets(680, 5);
	competing.peers[competing.count++] = {3, 640};
	w.CompleteTurn(1500, 1, 700, 120, competing);
	bool conflict = false;
	CHECK(w.Evidence(1500, &conflict).empty());
	CHECK(conflict);
	w = {};
	Pings(w, 1000, 250, 15);
	for (uint32_t tick = 1; tick <= 2; tick++) {
		w.Note(1000, tick, 127, 77, 0, 1, 580);
		w.Note(1000, tick, 127, 77, 0, 2, 5);
		w.CompleteTurn(1000, tick, 700, 120, late);
	}
	CHECK(w.Evidence(1000).empty());
	w = {};
	Pings(w, 1000);
	w.CompleteTurn(1500, 1, 700, 120, late);
	w.Note(2200, 2, 127, 77, 0, 2, 500);
	w.CompleteTurn(2200, 2, 700, 120, late);
	bool shared = false;
	CHECK(w.Evidence(2200, &shared).empty());
	CHECK(shared);
}

void RetriesKeepTheTurnStart()
{
	NetTurnClock clock;
	CHECK(!clock.Advance(1000, 1000, 14, 120).sequential);
	CHECK(clock.Advance(1200, 1200, 14, 200).repeated);
	CHECK(clock.Advance(1500, 1500, 14, 250).repeated);
	const auto step = clock.Advance(1640, 2240, 15, 120);
	CHECK(step.sequential);
	CHECK_EQ(step.elapsed, 1240u);
	CHECK_EQ(step.beforeAdvance, 640u);
	CHECK_EQ(step.budget, 120u);
	CHECK(clock.Advance(2300, 2300, 15, 0).repeated);
	CHECK_EQ(clock.Advance(3400, 3400, 16, 150).budget, 0u);
	CHECK(!clock.Advance(3600, 3600, 3, 120).sequential);
}

void LimitEvidenceOnTheWire()
{
	PeerDelayWindow w;
	for (uint32_t i = 1; i <= 25; i++) Turn(w, i * 700, i, 580, 18);
	auto evidence = w.Evidence(17501);
	CHECK_EQ(evidence.size(), 1u);
	if (evidence.empty()) return;
	CHECK_EQ(evidence[0].ticks.size(), 16u);
	CHECK_EQ(evidence[0].ticks.front(), 10u);
	CHECK_EQ(evidence[0].ticks.back(), 25u);
	CHECK_EQ(evidence[0].firstRecentTick, 14u);
}
}

int main()
{
	RollingMaxAndCount();
	RetriesKeepTheTurnStart();
	PacketArrivalsAndSteamPings();
	PingAloneAndConflicts();
	EvidenceMatchesRealStalls();
	AmbiguousStalls();
	IncompleteTurnsNeverQualify();
	SharedStallRevokesEarlierEvidence();
	LimitEvidenceOnTheWire();
	return test::Summary("peerdelay");
}
