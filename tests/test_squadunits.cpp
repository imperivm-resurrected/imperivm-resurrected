// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstring>

#include "hooks/squadunits.h"

namespace {
const char *g_handles[65536];
char g_unit;

// A squad as the game lays it out: `first` may be anywhere in the ring, so the last units can be back in its first block.
struct Squad {
	uint16_t storage[4][kSquadBlockUnits] = {};
	uint16_t *blocks[4] = {storage[0], storage[1], storage[2], storage[3]};
	alignas(4) char raw[0x60] = {};
	Squad(unsigned first, const std::vector<uint16_t> &units)
	{
		Put(kSquadBlocks, static_cast<unsigned>(reinterpret_cast<uintptr_t>(blocks)));
		Put(kSquadBlockCount, 4);
		Put(kSquadFirst, first);
		Put(kSquadCount, static_cast<unsigned>(units.size()));
		for (unsigned i = 0; i < units.size(); i++) storage[(first + i) / kSquadBlockUnits % 4][(first + i) % kSquadBlockUnits] = units[i];
	}
	void Put(unsigned at, unsigned value) { memcpy(raw + at, &value, sizeof(value)); }
};
typedef std::vector<uint16_t> Handles;
}

static void AllThere()
{
	const Squad squad(3, {10, 11, 12});
	SquadRoll roll;
	roll.missing = {7};
	CHECK(!SquadMissingUnits(squad.raw, g_handles, roll));
	CHECK(roll.missing == Handles({7}));
	CHECK(!SquadMissingUnits(Squad(0, {}).raw, g_handles, roll));
}

static void SomeGone()
{
	SquadRoll roll;
	CHECK(SquadMissingUnits(Squad(6, {900, 10, 11, 901, 12}).raw, g_handles, roll));
	CHECK(roll.missing == Handles({900, 901}));
	CHECK(roll.present == Handles({10, 11, 12}));
	CHECK(SquadMissingUnits(Squad(0, {65535}).raw, g_handles, roll));
	CHECK(roll.missing == Handles({65535}));
	CHECK(roll.present.empty());
}

static void AroundTheRing()
{
	SquadRoll roll;
	CHECK(SquadMissingUnits(Squad(30, {10, 11, 12, 900}).raw, g_handles, roll));
	CHECK(roll.missing == Handles({900}));
	CHECK(roll.present == Handles({10, 11, 12}));
}

static void NeverFilled()
{
	const char raw[0x60] = {};
	SquadRoll roll;
	CHECK(!SquadMissingUnits(raw, g_handles, roll));
}

int main()
{
	for (int i = 10; i < 20; i++) g_handles[i] = &g_unit;
	AllThere();
	SomeGone();
	AroundTheRing();
	NeverFilled();
	return test::Summary("squadunits");
}
