// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

// A supply route (the mules a village sends to its stronghold): from the settlement that sends to the one supplied, as points of the
// game's projected space, in the colour of the sender's owner (0xRRGGBB). `flows`: mules are leaving (game/supplyflow.h); else it is set and
// nothing is sent.
struct SupplyRoute {
	int ax = 0, ay = 0, bx = 0, by = 0;
	uint32_t rgb = 0;
	bool flows = true;
	// The local player's own.
	bool own = false;
};

// Notes each mule a settlement sends. Without it no route is shown as sending nothing.
void InstallSupplyRoutes(bool knownExe);
// The match is over, or another begins.
void SupplyRoutesForget();
// Alt alone hides the routes on the map and shows them again, as in the original game (CVXZoomMap::OnKey, 0060e3b0): until the match ends.
bool SupplyRoutesHidden();
void SupplyRoutesToggleHidden();
// Whether the settlement whose supply this is (its CVXWarehouse) is sending mules to the one it supplies now. Game thread, as the next one.
bool SupplyIsFlowing(const char *supply);

// The routes the local player may see. Game thread; a fault in the game's memory is the caller's to catch.
void ReadSupplyRoutes(std::vector<SupplyRoute> &routes);
// The caves the local player knows the way of (it has gone through either of the two) that are under the projected point (px, py), when there
// is one, or selected: each as a route to the other, `reach` projected units around it at least. Game thread; a fault is the caller's to catch.
void ReadCaveLinks(std::vector<SupplyRoute> &links, bool pointed, float px, float py, float reach);
// A map object's position in the world. False when the object is not one of the game's own classes.
bool MapObjectPosition(char *object, int &x, int &y);
// A world point in the projected space: y squashed to 0xb5/256, minus the land's height there.
void MapProject(void *map, int wx, int wy, int &x, int &y);
