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

void Turn(PeerDelayWindow &w, uint64_t at, uint32_t tick, unsigned a, unsigned b, unsigned interval = 710)
{
	w.Note(at, tick, 127, 77, 0, 1, a);
	w.Note(at, tick, 127, 77, 0, 2, b);
	w.CompleteTurn(at, tick, interval, 120);
}

void EvidenceMatchesRealStalls()
{
	PeerDelayWindow w;
	Turn(w, 1000, 11, 570, 21);
	CHECK(w.Evidence(1100, {1, 2}).empty());
	Turn(w, 2000, 12, 565, 38);
	auto evidence = w.Evidence(2000, {2, 1});
	CHECK_EQ(evidence.size(), 1u);
	if (evidence.empty()) return;
	CHECK_EQ(evidence[0].number, 1);
	CHECK(evidence[0].ticks == (std::vector<uint32_t>{11, 12}));
	CHECK_EQ(evidence[0].firstRecentTick, 11u);
	CHECK(w.Evidence(2000, {1}).empty());
	CHECK(w.Evidence(2000, {1, 1}).empty());
	CHECK(w.Evidence(2000, {1, 3}).empty());
	CHECK(w.Evidence(2000, {1, 2, 3}).empty());
	evidence = w.Evidence(9000, {1, 2});
	CHECK_EQ(evidence.size(), 1u);
	if (evidence.empty()) return;
	CHECK_EQ(evidence[0].firstRecentTick, 12u);
	CHECK(w.Evidence(10000, {1, 2}).empty());
	Turn(w, 29500, 13, 568, 17);
	evidence = w.Evidence(31000, {1, 2});
	CHECK_EQ(evidence.size(), 1u);
	if (evidence.empty()) return;
	CHECK(evidence[0].ticks == (std::vector<uint32_t>{12, 13}));
	CHECK_EQ(evidence[0].firstRecentTick, 13u);
	CHECK(w.Evidence(32000, {1, 2}).empty());
}

void AmbiguousStalls()
{
	PeerDelayWindow w;
	Turn(w, 1000, 1, 600, 15);
	Turn(w, 1100, 1, 600, 15);
	Turn(w, 1500, 2, 248, 503);
	Turn(w, 2300, 3, 567, 260);
	// The second turn has an independent late source, so neither player can be singled out.
	CHECK(w.Evidence(2500, {1, 2}).empty());
	Turn(w, 11000, 4, 550, 3);
	CHECK(!w.Evidence(11001, {1, 2}).empty());
	Turn(w, 12400, 5, 3, 560);
	CHECK(w.Evidence(12500, {1, 2}).empty());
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
	CHECK(w.Evidence(6501, {1, 2}).empty());
}

void SharedStallRevokesEarlierEvidence()
{
	PeerDelayWindow w;
	bool shared = true;
	CHECK(w.Evidence(500, {1, 2}, &shared).empty());
	CHECK(!shared);
	Turn(w, 1000, 1, 570, 5);
	CHECK(w.Evidence(1000, {1, 2}, &shared).empty());
	CHECK(!shared);
	Turn(w, 1200, 2, 20, 5, 150);
	Turn(w, 2300, 3, 580, 5);
	CHECK(!w.Evidence(2300, {1, 2}, &shared).empty());
	CHECK(!shared);
	Turn(w, 2900, 4, 590, 555);
	CHECK(w.Evidence(2900, {1, 2}, &shared).empty());
	CHECK(shared);
	CHECK(w.Evidence(2900, {1, 2, 3}, &shared).empty());
	CHECK(!shared);
	Turn(w, 4000, 5, 590, 5);
	CHECK(w.Evidence(10899, {1, 2}).empty());
	CHECK(!w.Evidence(10900, {1, 2}).empty());
	Turn(w, 11200, 6, 5, 580);
	CHECK(w.Evidence(11201, {1, 2}, &shared).empty());
	CHECK(shared);
	// A stall without arrivals on the completed turn cannot certify an earlier source either.
	w.CompleteTurn(20000, 7, 750, 120);
	Turn(w, 21000, 8, 590, 5);
	CHECK(w.Evidence(21000, {1, 2}, &shared).empty());
	CHECK(!shared);
}

void LimitEvidenceOnTheWire()
{
	PeerDelayWindow w;
	for (uint32_t i = 1; i <= 25; i++) Turn(w, i * 700, i, 580, 18);
	auto evidence = w.Evidence(17501, {1, 2});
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
	EvidenceMatchesRealStalls();
	AmbiguousStalls();
	IncompleteTurnsNeverQualify();
	SharedStallRevokesEarlierEvidence();
	LimitEvidenceOnTheWire();
	return test::Summary("peerdelay");
}
