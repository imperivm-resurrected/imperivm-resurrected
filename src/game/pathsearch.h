// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The search of a path over the map's tiles with the memory of core/tilesearch.h: the same paths as the game's own, sooner.
void InstallPathSearch(bool knownExe);

// A tick of the match begins: the closed tiles may be others since the last one.
void PathTick();

// How many there have been, and what they took in all: the searches, and the whole ways.
unsigned PathSearches();
double PathSearchMs();
double PathWholeMs();
