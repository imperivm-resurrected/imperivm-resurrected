// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <vector>

#include "core/leaguemaps.h"

// The random map types the active mods add to the game's: their data/RandomMap/*.rm.xml templates, by id (core/leaguemaps.h), with the
// sizes their <limit map-size max-players> open to two and to four players. A mod's template of a type the game has (its own
// CONTINENT.RM.XML) is that type, not a new one.
std::vector<LeagueContentMapType> RandomMapTypesOfContent();
