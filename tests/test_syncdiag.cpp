// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/syncdiag.h"

#include <algorithm>

namespace {

SyncSnapshot Snap(int32_t tick, uint32_t base)
{
	SyncSnapshot s;
	s.tick = tick;
	for (int i = 0; i < 8; i++) s.counters[i] = base + static_cast<uint32_t>(i);
	s.turn = 120;
	s.delay = 7;
	s.mask = 0x03;
	s.speed = 1000;
	s.clock = 4321;
	return s;
}

void TheHashIsTheXorOfTheCounters()
{
	SyncSnapshot s;
	s.counters[0] = 0xf0f0f0f0;
	s.counters[7] = 0x0f0f0f0f;
	CHECK_EQ(s.Hash(), 0xffffffffu);
	s.counters[3] = 0xffffffff;
	CHECK_EQ(s.Hash(), 0u);
}

void TheDiffNamesTheCountersThatSplit()
{
	const SyncSnapshot a = Snap(10, 100);
	SyncSnapshot b = a;
	CHECK_EQ(SyncCounterDiff(a.counters, b.counters), std::string());
	b.counters[1]++;
	b.counters[7]++;
	CHECK_EQ(SyncCounterDiff(a.counters, b.counters), std::string("threads, ai"));
	CHECK_EQ(SyncSnapshotDiff(a, b), std::string("threads, ai"));
}

void TheTimeOfTheGameIsComparedButNotTheDelay()
{
	const SyncSnapshot a = Snap(10, 100);
	SyncSnapshot b = a;
	b.delay = 60;
	CHECK_EQ(SyncSnapshotDiff(a, b), std::string());
	b.turn = 140;
	b.clock = 5000;
	CHECK_EQ(SyncSnapshotDiff(a, b), std::string("turn size, clock"));
	b.counters[0]++;
	CHECK_EQ(SyncSnapshotDiff(a, b), std::string("slots, turn size, clock"));
}

void SnapshotsTravelAndComeBack()
{
	std::vector<SyncSnapshot> list = {Snap(41, 0xdeadbe00), Snap(42, 0x1000)};
	list[1].mask = 0xff;
	list[1].counters[5] = 0x12345678;
	CHECK(list[0].Hash() != list[1].Hash());
	const std::string text = SyncEncode(true, 42, list);
	bool reply = false;
	int32_t tick = 0;
	std::vector<SyncSnapshot> back;
	CHECK(SyncDecode(text, reply, tick, back));
	CHECK(reply);
	CHECK_EQ(tick, 42);
	CHECK_EQ(back.size(), static_cast<size_t>(2));
	CHECK_EQ(SyncSnapshotLine(back[0]), SyncSnapshotLine(list[0]));
	CHECK_EQ(SyncSnapshotLine(back[1]), SyncSnapshotLine(list[1]));
	CHECK_EQ(back[1].mask, 0xffu);
	CHECK_EQ(back[0].clock, 4321u);
	CHECK(SyncFind(back, 41) != nullptr);
	CHECK(SyncFind(back, 43) == nullptr);
	CHECK(SyncFindHash(back, list[1].Hash()) == &back[1]);
}

void AnEmptyListAndBadTextAreTold()
{
	bool reply = true;
	int32_t tick = 5;
	std::vector<SyncSnapshot> back;
	CHECK(SyncDecode(SyncEncode(false, 7, {}), reply, tick, back));
	CHECK(!reply);
	CHECK_EQ(tick, 7);
	CHECK(back.empty());
	CHECK(!SyncDecode("", reply, tick, back));
	CHECK(!SyncDecode("SYNC9 0 1\n", reply, tick, back));
	CHECK(!SyncDecode("SYNC1 0 1\n12 nothing\n", reply, tick, back));
}

void TheFirstDifferenceIsTheEarliestCommonTick()
{
	std::vector<SyncSnapshot> mine = {Snap(10, 1), Snap(11, 2), Snap(12, 3), Snap(13, 4)};
	std::vector<SyncSnapshot> theirs = {Snap(11, 2), Snap(12, 3), Snap(13, 4), Snap(14, 5)};
	int32_t tick = -1;
	std::string what;
	CHECK(!SyncFirstDifference(mine, theirs, tick, what));
	theirs[2].counters[4] ^= 1;
	theirs[1].turn = 200;
	CHECK(SyncFirstDifference(mine, theirs, tick, what));
	CHECK_EQ(tick, 12);
	CHECK_EQ(what, std::string("turn size"));
}

// The seed of the random generator goes with them and decides nothing.
void TheSeedIsOnlyTold()
{
	SyncSnapshot a = Snap(10, 100), b = a;
	a.seed = 0xcafe0001;
	b.seed = 0xcafe0002;
	CHECK_EQ(a.Hash(), b.Hash());
	CHECK_EQ(SyncSnapshotDiff(a, b), std::string());
	SyncSnapshot back;
	CHECK(SyncSnapshotParse(SyncSnapshotLine(a), back));
	CHECK_EQ(back.seed, 0xcafe0001u);
	CHECK_EQ(back.clock, 4321u);
	const std::string line = SyncSnapshotLine(a);
	CHECK(SyncSnapshotParse(line.substr(0, line.find_last_of(' ')), back));
	CHECK_EQ(back.seed, 0u);
}

SyncDossier Dossier(int32_t tick, unsigned ops)
{
	SyncDossier d;
	d.match = 0x1122334455667788ull;
	d.tick = tick;
	for (int32_t t = tick - 3; t <= tick; ++t) d.snapshots.push_back(Snap(t, 7));
	d.opsTotal = ops;
	for (unsigned i = 0; i < ops; ++i) d.ops.push_back({tick - (i < ops / 2 ? 1 : 0), static_cast<uint16_t>(i), i % 2 ? 'M' : 'S', 0x8a0000u + i, i * 3, i * 5, 0x401000, i * 7});
	return d;
}

void ADossierTravelsInPieces()
{
	SyncDossier d = Dossier(5000, 1000);
	d.snapshots.back().seed = 0xffffffff;
	d.ops.back().hash = 0xdeadbeef;
	auto pieces = SyncDossierEncode(d, 4096);
	CHECK(pieces.size() > 5);
	for (const auto &p : pieces) CHECK(p.size() <= 4096 && SyncDossierReader::Match(p) == d.match);
	SyncDossierReader reader;
	SyncDossier back;
	// In any order, and one of them twice.
	std::reverse(pieces.begin(), pieces.end());
	CHECK(!reader.Add(pieces[1], back));
	for (size_t i = 0; i < pieces.size(); ++i) CHECK_EQ(reader.Add(pieces[i], back), i + 1 == pieces.size());
	CHECK(back.match == d.match && back.tick == d.tick && back.opsTotal == 1000 && back.ops.size() == 1000 && back.snapshots.size() == 4);
	CHECK_EQ(SyncOpLine(back.ops.back()), SyncOpLine(d.ops.back()));
	CHECK_EQ(SyncSnapshotLine(back.snapshots.back()), SyncSnapshotLine(d.snapshots.back()));
	// A later turn of the same match starts again.
	CHECK(!reader.Add(pieces[0], back));
	const auto other = SyncDossierEncode(Dossier(5001, 10), 4096);
	CHECK_EQ(other.size(), static_cast<size_t>(1));
	CHECK(reader.Add(other[0], back) && back.tick == 5001);
	// Only the first ones, saying how many there were.
	d = Dossier(5000, static_cast<unsigned>(kSyncMaxOps) + 500);
	pieces = SyncDossierEncode(d, 60 * 1024);
	CHECK_EQ(pieces.size(), static_cast<size_t>(4));
	bool whole = false;
	for (const auto &p : pieces) whole = reader.Add(p, back);
	CHECK(whole && back.ops.size() == kSyncMaxOps && back.opsTotal == kSyncMaxOps + 500);
}

void BadPiecesAreRefused()
{
	SyncDossier back;
	const std::string good = SyncDossierEncode(Dossier(5000, 4), 4096)[0];
	const auto bad = [&](std::string p) {
		SyncDossierReader reader;
		return !reader.Add(p, back);
	};
	CHECK(!bad(good));
	for (size_t n = 0; n < good.size(); ++n) CHECK(bad(good.substr(0, n)));
	CHECK(bad(good + "x"));
	// The turn, the place, how many pieces, snapshots and operations, and a kind that is not a letter.
	for (const size_t at : {15u, 16u, 18u, 20u}) CHECK(bad(std::string(good).replace(at, 1, 1, '\xff')));
	const size_t ops = 24 + 4 * 60;
	for (const size_t at : {ops + 4, ops + 7, ops + 8 + 6}) CHECK(bad(std::string(good).replace(at, 1, 1, '\xf0')));
	// Too much of it.
	SyncDossierReader reader;
	for (unsigned i = 0; i < 200; ++i) {
		std::string p = good.substr(0, 16) + std::string(1, static_cast<char>(i)) + std::string(1, '\0') + std::string("\xc8\0", 2) + std::string(60000, 'x');
		CHECK(!reader.Add(p, back));
	}
}

void TheFirstOperationThatDiffers()
{
	size_t mine = 0, theirs = 0;
	const SyncDossier a = Dossier(100, 20);
	SyncDossier b = a;
	CHECK(!SyncFirstOpDifference(a, b, mine, theirs));
	// What follows a difference has another fingerprint, and a caller of the mod another address.
	b.ops[3].hash = 1;
	b.ops[4].from = 2;
	CHECK(!SyncFirstOpDifference(a, b, mine, theirs));
	b.ops[12].x++;
	CHECK(SyncFirstOpDifference(a, b, mine, theirs));
	CHECK(mine == 12 && theirs == 12);
	b = a;
	b.ops.erase(b.ops.begin() + 7);
	b.opsTotal = 19;
	CHECK(SyncFirstOpDifference(a, b, mine, theirs));
	CHECK(mine == 7 && theirs == 7);
	b = a;
	b.ops.pop_back();
	b.opsTotal = 19;
	CHECK(SyncFirstOpDifference(a, b, mine, theirs));
	CHECK(mine == 19 && theirs == kSyncNoOp);
	// Not sent, so nobody knows.
	b.opsTotal = 20;
	CHECK(!SyncFirstOpDifference(a, b, mine, theirs));
	// Stopped a turn later: only the one both have counts.
	SyncDossier later = Dossier(101, 0);
	for (const SyncOp &op : a.ops) {
		if (op.tick == 100) later.ops.push_back(op);
	}
	later.ops.push_back({101, 1, 'M', 1, 1, 1, 1, 1});
	later.opsTotal = static_cast<uint32_t>(later.ops.size());
	CHECK(!SyncFirstOpDifference(a, later, mine, theirs));
	later.ops[2].y++;
	CHECK(SyncFirstOpDifference(a, later, mine, theirs));
	CHECK(mine == 12 && theirs == 2);
}

void TheFileOfADesync()
{
	std::vector<SyncCasePlayer> players = {{1, "Me", Dossier(100, 20)}, {2, "Ana", Dossier(100, 20)}, {3, "Luis", Dossier(100, 20)}, {4, "Eva", {}}};
	players[1].data.ops[5].y = 999;
	players[1].data.snapshots[2].counters[1]++;
	players[1].data.snapshots[1].seed = 9;
	const std::string text = SyncCaseText("[DESYNC]\n", players);
	const auto has = [&](const std::string &part) { return text.find(part) != std::string::npos; };
	CHECK(text.compare(0, 9, "[DESYNC]\n") == 0);
	CHECK(has("Ana:\n  first fingerprint that differs: tick 99, threads\n  first random seed that differs: tick 98\n  first operation that differs:\n    mine   " +
		SyncOpLine(players[0].data.ops[5]) + "\n    theirs " + SyncOpLine(players[1].data.ops[5]) + "\n"));
	CHECK(has("Luis:\n  the fingerprints are the same"));
	CHECK(has("Eva:\n  not known"));
	for (const auto &p : players) CHECK(has("[PLAYER " + p.name + "]"));
}

void TheSignatureNamesWhatDiffers()
{
	SimInputs in;
	in.turnsForced = true;
	in.minTick = 120;
	in.maxTick = 500;
	in.tickPercent = 70;
	in.lambda = 50;
	in.newPf = 1;
	in.aiEnabled = 1;
	in.crashFixSites = 5;
	in.rejoinHooks = in.dropHooks = true;
	const std::string a = SimSignatureText(in);
	CHECK_EQ(a, std::string("nt=120.500.70.50,pf=1,ai=1,it=0,cf=5,rj=1,nd=1"));
	CHECK_EQ(SimSignatureDiff(a, a), std::string());
	SimInputs other = in;
	other.newPf = 0;
	other.crashFixSites = 0;
	CHECK_EQ(SimSignatureDiff(a, SimSignatureText(other)), std::string("Config.ini NewPF 1 vs 0; crash protection 5 vs 0"));
	other = in;
	other.turnsForced = false;
	CHECK_EQ(SimSignatureDiff(a, SimSignatureText(other)), std::string("network turns 120.500.70.50 vs off"));
	CHECK_EQ(SimSignatureDiff("pf=1", "pf=1,zz=2"), std::string("zz none vs 2"));
}

void TheRulesLevelCarriesTheSignature()
{
	const std::string level = RulesLevelWithSim("gbr/sim4/mfs1/esq2/api3", "nt=off,pf=0");
	CHECK_EQ(level, std::string("gbr/sim4/mfs1/esq2/api3+nt=off,pf=0"));
	std::string rules, sim;
	SplitRulesLevel(level, rules, sim);
	CHECK_EQ(rules, std::string("gbr/sim4/mfs1/esq2/api3"));
	CHECK_EQ(sim, std::string("nt=off,pf=0"));
	SplitRulesLevel("gbr/sim4/esq2/api3", rules, sim);
	CHECK_EQ(rules, std::string("gbr/sim4/esq2/api3"));
	CHECK_EQ(sim, std::string());
	CHECK_EQ(RulesLevelWithSim("gbr/sim4", ""), std::string("gbr/sim4"));
}

}

int main()
{
	TheHashIsTheXorOfTheCounters();
	TheDiffNamesTheCountersThatSplit();
	TheTimeOfTheGameIsComparedButNotTheDelay();
	SnapshotsTravelAndComeBack();
	AnEmptyListAndBadTextAreTold();
	TheFirstDifferenceIsTheEarliestCommonTick();
	TheSeedIsOnlyTold();
	ADossierTravelsInPieces();
	BadPiecesAreRefused();
	TheFirstOperationThatDiffers();
	TheFileOfADesync();
	TheSignatureNamesWhatDiffers();
	TheRulesLevelCarriesTheSignature();
	return test::Summary("syncdiag");
}
