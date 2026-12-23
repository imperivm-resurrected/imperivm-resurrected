// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

#include "core/keypixel.h"

// The game's side of the continuous zoom's world (game/worldzoom.h).
//
// Silence: while the presenter draws the world, the game no longer draws its own in the map view. Its land is a fill of the key colour
// (CVXTerrain::DrawCache, first in CVXVisibleMgr::RenderToDC), and the visuals of the map's objects, the decor, the selection rings, the
// health bars, the fog and the selection box are not drawn (the presenter draws the box with the camera); whatever else the game draws
// there (its interface, the markers) is drawn as it was. The presenter makes the key transparent and draws the game's picture over the
// world. Only in the map view's own painting: the minimap's picture (RenderMapToBitmapFile) is drawn whole.
//
// The mouse over the map view (CVXMapView::OnMouse): its icons and notices get the point as it is; the selection manager gets the point of
// the game's view that shows the world point under the cursor (WorldZoomMousePoint). A double click selects what is like the object in what
// the camera shows (CSelectionManager::BoxSelect from SelectSimilarOrArmy, with the camera's footprint). An item dragged from a hero's bag
// goes to what the camera shows under the cursor (CVXWorldDropTarget). Over the minimap the mouse has left the map for the game, and a right
// click there is one on the land it shows. The big map does not open while the camera is on (CVXZoomMap::Show): the camera goes out to the whole map instead.

void InstallWorldHooks(bool knownExe);
// All of them are in: the continuous zoom may draw the world.
bool WorldHooksReady();
// Game thread: the game's world is silenced or drawn again (its view is invalidated whenever this changes).
void WorldSilenceSet(bool on);
// Game thread: the match is over. The game frees its view without clearing the pointer to it, so nothing of it is touched here.
void WorldSilenceDrop();
bool WorldSilenceOn();
// Game thread: the map view is being painted with the silence on (the fog's own hook asks).
bool WorldSilencePainting();
// The key colour in the game's 16-bit pixels (RGB555 or RGB565: the presenter tells from the blits).
// With RGB555 the key has the top bit, which no pixel of the game has, and where the game darkens its picture over the key (the ground of
// its tooltips) the pixels are left as kWorldKeyShade: half a shade over the world. The rest of what it draws see-through: core/keypixel.h.
// The game's own picture of the land in view brought up to date, before it is read: while the world is silenced the game does not draw it.
void WorldSilenceRefreshLand(void *terrain);
void WorldSilenceSetKey(uint16_t raw);
uint16_t WorldSilenceKey();
// The game's selection box, which it no longer draws in the map view while the world is silenced: read on the game thread (after each
// mouse message of the map and each update), and its projected rectangle (inclusive) for the presenter, from any thread.
void WorldSelectionBoxRead();
bool WorldSelectionBox(float out[4]);
// Ends the box with what it has, as the game does when it opens its strategic map; and each tick of the game.
void WorldSelectionBoxFinish();
void WorldSelectionBoxTick();
// Game thread: the scoreboard of F4 in its place again: over the minimap while there is one (WorldZoomCornerTaken).
void WorldScoreboardPlace();
// Game thread: inside the drop of an item on the map, its point in the map view, which the game gives its icons there as one of the
// screen; else null.
const short *WorldItemDropPoint();
