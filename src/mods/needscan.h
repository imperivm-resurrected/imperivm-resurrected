// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <vector>

#include "core/hpfs.h"
#include "mods/needplan.h"

// What a map file (.bfhp: a scenario, an adventure, a conquest) names, for [Mods] LoadNeeded: the strings of its objects and scripts (needplan.h, NeedFacts) and, for
// a conquest, the civilizations its territories give the player (territories.xml: the `interface` of a territory, 10 and up a mod's civilization index). Reads the
// xml and the scripts of the package, not its sounds, its pictures nor its translations (Local/, conversations). Returns false when it cannot read them all or
// they are more than a map has: the caller then reads every pack.
struct NeedMapFacts {
	NeedFacts facts;
	std::vector<int> civs;
	unsigned files = 0;
};
bool NeedScanMap(const HpfsFile &map, NeedMapFacts &out);
