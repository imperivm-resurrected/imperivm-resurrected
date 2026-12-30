// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "mods/needplan.h"

namespace {

NeedPack Pack(const char *folder, std::vector<int> civs, std::vector<std::string> requires = {}, const char *keep = "")
{
	NeedPack p;
	p.folder = folder;
	p.civs = std::move(civs);
	p.requires = std::move(requires);
	p.keepWhy = keep;
	return p;
}

std::vector<bool> Loads(const std::vector<NeedPack> &packs, const std::vector<int> &played)
{
	std::vector<bool> out;
	for (const NeedVerdict &v : NeedPlan(packs, played)) out.push_back(v.load);
	return out;
}

void OnlyThePacksOfTheSeatsLoad()
{
	const std::vector<NeedPack> packs = {Pack("asvr", {10, 11}), Pack("caesar", {20, 21}), Pack("greek", {30})};
	CHECK(Loads(packs, {11, 30}) == std::vector<bool>({true, false, true}));
	// The game's own civilizations need no pack.
	CHECK(Loads(packs, {0, 3, 7}) == std::vector<bool>({false, false, false}));
	CHECK(Loads(packs, {}) == std::vector<bool>({false, false, false}));
}

void PacksWithoutCivilizationsAndTheRulesetStay()
{
	const std::vector<NeedPack> packs = {Pack("maps", {}), Pack("rules", {40}, {}, "its ruleset is in use"), Pack("caesar", {20})};
	CHECK(Loads(packs, {}) == std::vector<bool>({true, true, false}));
}

void WhatAKeptPackRequiresStays()
{
	const std::vector<NeedPack> packs = {Pack("a", {10}, {"B"}), Pack("b", {11}, {"c"}), Pack("c", {12}), Pack("d", {13})};
	// a is played: b (case-insensitive) and then c come with it; d does not.
	CHECK(Loads(packs, {10}) == std::vector<bool>({true, true, true, false}));
	CHECK(NeedPlan(packs, {10})[2].why == "required by b");
	// Nothing requires a: left alone it is left out.
	CHECK(Loads(packs, {13}) == std::vector<bool>({false, false, false, true}));
}

void OnlyWhatNobodyElseHasIsHidden()
{
	const std::vector<std::string> left = {"data/classes/dacswordsman.sc.xml", "data/classes/shared.sc.xml", "data/classes/ingame.sc.xml", "data/subai/dac.vs", "gameres/icons/a.bmp"};
	const std::vector<std::string> kept = {"data/classes/shared.sc.xml"};
	const std::set<std::string> hidden = NeedHidden({&left}, {&kept}, [](const std::string &p) { return p == "data/classes/ingame.sc.xml"; });
	// A class a kept pack or the game also has is served as with everything loaded; scripts and pictures are not touched.
	CHECK(hidden == std::set<std::string>({"data/classes/dacswordsman.sc.xml"}));
}

void TheGeneratorIsTheGames()
{
	// CRandomLcg32::GetRandomRange: seed = seed * 0x19660d + 0x3c6ef35f, then the high half of (hi - lo + 1) * seed, plus lo.
	NeedRandom r(1);
	const uint32_t next = 1u * 0x19660du + 0x3c6ef35fu;
	CHECK_EQ(r.Range(0, 7), static_cast<int>((8ull * next) >> 32));
	CHECK_EQ(r.state, next);
	// Always inside the range, and a single value draws nothing.
	NeedRandom s(12345);
	for (int i = 0; i < 1000; i++) {
		const int v = s.Range(3, 9);
		CHECK(v >= 3 && v <= 9);
	}
	const uint32_t before = s.state;
	CHECK_EQ(s.Range(5, 5), 5);
	CHECK_EQ(s.state, before);
}

void TheSameSeedDrawsTheSame()
{
	NeedRandom a(777), b(777);
	for (int i = 0; i < 50; i++) CHECK_EQ(a.Range(0, 111), b.Range(0, 111));
}
}

int main()
{
	OnlyThePacksOfTheSeatsLoad();
	PacksWithoutCivilizationsAndTheRulesetStay();
	WhatAKeptPackRequiresStays();
	OnlyWhatNobodyElseHasIsHidden();
	TheGeneratorIsTheGames();
	TheSameSeedDrawsTheSame();
	return test::Summary("needplan");
}
