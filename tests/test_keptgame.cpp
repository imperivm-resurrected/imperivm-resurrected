// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/keptgame.h"
#include "check.h"

static KeptGame Sample()
{
	KeptGame g;
	g.startSec = 1798550000;
	g.endSec = 1798552400;
	g.won = true;
	g.civs = {{0, "ImperialRome"}, {3, "A civ of a mod"}};
	StatSample s;
	s.ms = 10000;
	s.values[kStatScore] = 42;
	g.history.Add(0, s);
	s.ms = 20000;
	g.history.Add(3, s);
	StatsPlayerInfo a, b;
	a.name = "Uno";
	a.local = true;
	b.index = 3;
	b.name = "Dos";
	g.players = {a, b};
	return g;
}

static void ComesBackAsItWas()
{
	KeptGame back;
	CHECK(KeptGameDecode(KeptGameEncode(Sample()), back));
	CHECK(back.startSec == 1798550000);
	CHECK(back.endSec == 1798552400);
	CHECK(back.won);
	CHECK_EQ(back.civs.size(), 2u);
	CHECK_EQ(back.civs[3], std::string("A civ of a mod"));
	CHECK_EQ(back.players.size(), 2u);
	CHECK_EQ(back.history.Samples(0).size(), 1u);
	CHECK_EQ(back.history.Samples(0)[0].values[kStatScore], 42);
}

static void DamagedOnesAreRefused()
{
	const std::string data = KeptGameEncode(Sample());
	KeptGame back;
	CHECK(!KeptGameDecode("", back));
	CHECK(!KeptGameDecode("imperivm-game 2\n", back));
	for (size_t n = 0; n < data.size(); n += 7) CHECK(!KeptGameDecode(data.substr(0, n), back));
	CHECK(!KeptGameDecode("imperivm-game 1\n5 9 1\n99 Gaul\n\n", back));
}

static void OnlyTheLastOnesStay()
{
	std::vector<std::string> files;
	for (int i = 0; i < 7; i++) files.push_back(KeptGameFile(1798550000 + i * 100));
	std::vector<std::string> gone = KeptGamesToDrop({files[3], files[0], files[6], files[1], files[2], files[5], files[4]});
	CHECK_EQ(gone.size(), 2u);
	CHECK(gone[0] == files[1] && gone[1] == files[0]);
	CHECK(KeptGamesToDrop({files[0]}).empty());
}

int main()
{
	ComesBackAsItWas();
	DamagedOnesAreRefused();
	OnlyTheLastOnesStay();
	return test::Summary("keptgame");
}
