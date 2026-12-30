// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "core/leaguemaps.h"
#include "core/mapshape.h"

// The random map types the active mods add to the game's: their data/RandomMap/*.rm.xml templates, by id (core/leaguemaps.h), with the
// sizes their <limit map-size max-players> open to two and to four players. A mod's template of a type the game has (its own
// CONTINENT.RM.XML) is that type, not a new one.
std::vector<LeagueContentMapType> RandomMapTypesOfContent();

// What a type's maps look like, from the pictures its template gives the generator, the game's or a mod's: one of them, four different ones
// for the plain random map, or none when they cannot be read. It reads files: for a thread of its own.
std::vector<MapShape> RandomMapShapes(const std::string &type);
