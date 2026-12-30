// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <string>

#include "core/hpfs.h"
#include "hpfs_builder.h"
#include "mods/needscan.h"

namespace {
std::vector<unsigned char> Adventure(uint32_t pageSize)
{
	HpfsBuilder b;
	b.pageSize = pageSize;
	return b.Build({HpfsBuilder::File("game.xml", "<game><properties name=\"The Siege\" season=\"spring\"/></game>"),
		HpfsBuilder::File("player1.xml", "<playerdata race=\"Gaul\" AllowedRaces=\"All\"/>"),
		HpfsBuilder::File("territories.xml", "<conquestmap interface=\"-1\"><territory id=\"Spain\" interface=\"3\"/><territory id=\"Greece\" interface = \"30\"/>"
			"<territory id=\"Egypt\" interface=\"30\"/><territory id=\"Libya\" interface=\"50\"/></conquestmap>"),
		HpfsBuilder::Dir("Maps", {HpfsBuilder::Dir("5", {HpfsBuilder::File("map.obj.xml", "<mapobject><scriptobj class=\"KWarrior\" num=\"0\" player=\"4\" x=\"4762\"/></mapobject>"),
			HpfsBuilder::Dir("Sequences", {HpfsBuilder::File("seq0.vs", "while (1) {\n\tPlace(\"KHero\" + (rand(3) + 1), p, 4);\n\tSleep(10);\n}\n")})})}),
		// Text for the player and sounds: no class is placed or created from them.
		HpfsBuilder::Dir("Local", {HpfsBuilder::Dir("English", {HpfsBuilder::File("adventure.loc.xml", "<t text=\"LRoPriest\"/>")})}),
		HpfsBuilder::Dir("Conversations", {HpfsBuilder::File("cnv1.conv.xml", "<c who=\"CGRTownhall\"/>")}), HpfsBuilder::File("voice.wav", std::string(5000, '"'))});
}

void ReadsTheObjectsAndTheScripts()
{
	for (uint32_t pageSize : {64u, 512u}) {
		const std::vector<unsigned char> bytes = Adventure(pageSize);
		HpfsFile map;
		CHECK(map.Open(bytes.data(), bytes.size()));
		NeedMapFacts facts;
		CHECK(NeedScanMap(map, facts));
		CHECK(facts.facts.names.count("kwarrior") == 1);
		CHECK(facts.facts.names.count("gaul") == 1);
		CHECK(facts.facts.prefixes == std::set<std::string>({"khero"}));
		CHECK(facts.facts.names.count("lropriest") == 0 && facts.facts.names.count("cgrtownhall") == 0);
		CHECK_EQ(facts.files, 5u);
		// A conquest's territories: a mod's civilizations once each, not the game's, not -1.
		CHECK(facts.civs == std::vector<int>({30, 50}));
	}
}

void ReadsThroughAReaderToo()
{
	const std::vector<unsigned char> bytes = Adventure(64);
	int reads = 0;
	const HpfsReader reader = [&](uint64_t at, void *dst, size_t n) {
		reads++;
		if (at > bytes.size() || n > bytes.size() - at) return false;
		memcpy(dst, bytes.data() + at, n);
		return true;
	};
	HpfsFile map;
	CHECK(map.OpenReader(reader, bytes.size()));
	NeedMapFacts facts;
	CHECK(NeedScanMap(map, facts));
	CHECK(facts.facts.names.count("kwarrior") == 1 && reads > 0);
	// The same package from memory gives the same.
	HpfsFile inMemory;
	NeedMapFacts same;
	CHECK(inMemory.Open(bytes.data(), bytes.size()) && NeedScanMap(inMemory, same));
	CHECK(same.facts.names == facts.facts.names);
	// A reader that fails is a package that cannot be read.
	HpfsFile broken;
	CHECK(!broken.OpenReader([](uint64_t, void *, size_t) { return false; }, bytes.size()));
	CHECK(!broken.OpenReader(reader, 10));
}
}

int main()
{
	ReadsTheObjectsAndTheScripts();
	ReadsThroughAReaderToo();
	return test::Summary("needscan");
}
