// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <vector>

// Where what is selected is going: one route for each army (its formation's, or its hero's), and one for each group of other units that
// were sent with the same click or go to the same place, never one for each unit.
struct UnitRoutePoint {
	float x = 0, y = 0;
	// The end of an order.
	bool stop = false;
	// There, where the army was told to look (the right button dragged), one unit long; (0, 0) when it was not.
	float lookX = 0, lookY = 0;
};
typedef std::vector<UnitRoutePoint> UnitRoute;

// What shows of them (Config::unitRoutes): all the way, only where each order ends, or nothing.
enum { kUnitRoutesWhole = 0, kUnitRoutesEnds = 1, kUnitRoutesNone = 2 };

// Notes which units each click sends. Without it they are told apart by where they end.
void InstallUnitRoutes(bool knownExe);

// Game thread. In projected pixels, from where the unit is to the end of its last order. Only of units the local player commands, and
// nothing of the way through land it has not explored. Reads the game's memory unguarded: call it inside a __try.
void ReadUnitRoutes(std::vector<UnitRoute> &routes);
