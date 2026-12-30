// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game/minimap.h"
#include "game/supplyroutes.h"
#include "game/unitroutes.h"
#include "game/worldcam.h"
#include "game/worldobjects.h"
#include "game/worldwater.h"

// The continuous zoom, in every match. It is of this computer alone: the match's shared state is only read, and what the local player may
// not see is left out by the game's own rules. Through the whole match the mod draws the
// world of the map view with one camera of its own (game/worldcam.h), from z_min (the whole map) to 4: the land as the game draws it
// (game/worldterrain.h), every object and decor the local player may see as the game draws them now (game/worldobjects.h), their rings
// and health bars, and the fog of war. The game no longer draws its own world (game/worldhooks.h); its picture, with its interface and
// whatever else it draws in the map view, goes over the world as it is, so nothing of the interface moves with the camera.
// The game's view (rcView) follows the camera through the game's own CenterOn, so what the game does near the camera (its sounds, its
// selection, its orders) is as it would be there; below z = 1, while the cursor is over the map view, it follows the world point under
// the cursor instead (once the mouse is still, or at once for a button), so every click, box, drag and hover reaches the game at that very point through its own code at any z. A move the
// game makes of its view (the minimap, a key, a script) moves the camera, and a step of its scroll (the edges, the arrows) pans it.
// The wheel zooms on the point under the cursor; the middle button drags the camera; the big map opens no more (the camera goes out to
// the whole map instead). The classic way of playing (ControlsLiveMap) keeps the game's own wheel and middle button: the camera stays at the
// game's own z, Ctrl and the wheel take it from half to twice as near, and the whole map fills the view, stretched as the big map was.

// The supply routes and the respawn timers show below this z, whole a tenth further down.
constexpr float kWorldMarksFromZ = 0.78f;
// A line in its owner's colour goes round each settlement below the first of these, whole at the second, and round each soldier below the
// third, whole at the fourth.
constexpr float kWorldZonesFromZ = 0.38f, kWorldZonesWholeZ = 0.2f, kWorldArmiesFromZ = 0.38f, kWorldArmiesWholeZ = 0.3f;
// The line round the buildings and the soldiers, in logical pixels, and how much of their owner's colour the soldiers wear. The options'
// preview draws them alike.
constexpr float kWorldBuildingLine = 1.25f, kWorldArmyLine = 1.1f, kWorldArmyTint = 0.6f;
// The gaps of a building up to twice this wide (projected pixels) are closed, for the line to go round all of it and not round each of its
// pictures.
constexpr float kWorldCloseGaps = 14;

// The time until a site of the map has its item again (game/respawnsites.h), at its point of the projected space.
struct WorldTimer {
	float x = 0, y = 0;
	std::string text;
};

// What the presenter draws with each picture: the objects of the match (null until one is read) and the strips of land at 1:1 near the
// camera, in the map view (the game's logical pixels, exclusive).
struct WorldFrame {
	uint64_t serial = 0;
	RECT map = {};
	// The whole map, in projected pixels, exclusive: a line goes round it, as the unexplored land is as black as what is past its end. Empty
	// for no line.
	RECT bounds = {};
	std::shared_ptr<const WorldScene> scene;
	// The strips of land at 1:1, as instances of the presenter's array of them.
	std::vector<WorldLandStrip> land;
	int64_t landAt = 0;
	WorldWaterNow water;
	std::vector<SupplyRoute> routes;
	std::vector<WorldTimer> timers;
	// From the cave under the cursor, or selected, to the other one, at any z.
	std::vector<SupplyRoute> caves;
	// The cursor is over the map: what is about to be placed goes under it.
	bool placingFollows = false;
	// Where what is selected is going, at any z.
	std::shared_ptr<const std::vector<UnitRoute>> unitRoutes;
	// The match shades what the local player has not explored (game/worldfog.h): without an explored grid nothing of the world shows.
	bool fogShaded = true;
	// The minimap, on while it shows.
	MinimapPlace minimap;
	// The supply routes of the local player that send something, for it.
	std::vector<SupplyRoute> minimapRoutes;
	// Of the unit routes: only where they end, and whether the minimap has them.
	bool unitRoutesEnds = false, unitRoutesOnMinimap = false;
};

// On the window's thread, before the game: true when the message was taken (the wheel and the middle button over the map view).
bool WorldZoomHandleMouse(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
// Every message before anyone takes it: whether Alt is pressed alone.
void WorldZoomNoteAlt(UINT msg, WPARAM wp, LPARAM lp);
// As WorldZoomHandleMouse with a key: the minimap's size, and Alt, which hides the supply routes or shows them.
bool WorldZoomHandleKey(UINT msg, WPARAM wp, LPARAM lp);
// A key zooms as `steps` of the wheel, in when positive: on the point under the cursor, or on the middle of the map view when it is elsewhere.
void WorldZoomStep(int steps);
// The cursor is over the map of a match, with nothing of the interface under it.
bool WorldZoomOverMap();
// The window lost the mouse: a drag of the middle button ends.
void WorldZoomButtonsLost();
// On the game thread with each update of the match: starts and ends the camera, keeps the game's view behind it, silences the game's
// world and reads the scene. The background work runs only on the `outermost` update (not on one the game runs from inside another).
void WorldZoomGameTick(bool outermost);
// Game thread: the match is painted under the loading curtain, which lifts after this.
void WorldZoomMatchLoaded();
// Game thread: the match is over. Its camera goes at once: left on while the next match loads, the mouse would take the view the game has
// just centred on the player's town to where that camera pointed.
void WorldZoomMatchOver();
// Game thread: the game makes its view of the same match again. The camera stops until it is there and then goes on where it was; nothing
// of the match is dropped.
void WorldZoomViewAgain();
// Game thread: with `on`, the match is about to be loaded again at another moment (a jump in a replay): its land, where the camera is and its
// zoom stay for it. Without, the next match is another one.
void WorldZoomKeepOver(bool on);
// Game thread: the game is about to destroy a map. What was kept of it goes.
void WorldZoomMapGone(const void *map);
// Game thread: the camera is on.
bool WorldZoomCameraOn();
// Game thread, from the map view's mouse: (sx, sy) is the cursor in the game's logical pixels; `local` gets the point of the game's map
// view that shows the world point under it. Below z = 1 the game's view goes to that point while the cursor is over the map view (at once
// for a press, a release or a button held out of it; for the hover once the mouse is still, as moving the view costs the game some
// milliseconds), so the game takes every click, box and drag at the very
// world point under the cursor; past z = 1 it lies in the game's view anyway. After the camera moves under a still cursor the game is
// given a move of the mouse where it is (through the window), so its hover, box, cursor and building's ghost follow.
void WorldZoomMousePoint(int msg, int sx, int sy, short local[2]);
// Game thread: the point of the map (projected) the game was last given the mouse at, whether its view has come there or not. False while the
// camera is off or without one.
bool WorldZoomPointer(int point[2]);
// Game thread: what is drawn under the mouse, as the game picks it, in `object` (null: nothing). An object without a visual, which the game
// cannot take, is none. False while the camera is off or the world is not drawn in place of the game's: the game's own pick stays.
bool WorldZoomPick(char **object);
// Game thread: a projected point where the camera shows it, in the game's logical pixels. False while the camera is off.
bool WorldZoomToScreen(float px, float py, float &sx, float &sy);
// Game thread: the projected point the minimap has at (x, y) of the game's logical pixels. False while it does not show there.
bool WorldZoomMinimapPoint(int x, int y, float &wx, float &wy);
// Game thread: a mouse message of the map view at (x, y) is the minimap's, not the land's under it.
bool WorldZoomOverMinimap(int x, int y);
// Game thread: the troops are sent to the point (x, y) of the minimap: `local` gets the point of the game's view that shows it, which comes
// there. Until the mouse is on the map again no object is under it. False when it cannot be shown.
bool WorldZoomMinimapOrder(int x, int y, short local[2]);
// Game thread: how far up something of w x h in the bottom right corner of the map view goes not to be under the minimap; 0 when it is not there.
int WorldZoomCornerTaken(int w, int h);
// Game thread: what is about to be placed changed, or the mouse moved over the map: the scene is read again if what it marks is another.
void WorldZoomMarksMoved(bool placing);
// Game thread: what the camera shows of the map, in projected pixels (inclusive, within the map's bounds). False while it is off.
bool WorldZoomFootprint(int rect[4]);
// Game thread: the camera at once on the projected point (x, y), at `zoom` thousandths (0: as it is), for a spectator who follows a
// player's view. False while it is off.
bool WorldZoomFollowView(int x, int y, int zoom);
// Game thread: the big map was asked for; true when the camera took it (it goes out to the whole map).
bool WorldZoomTakeBigMap();
// Game thread: the big map's key was let go after being held. False while the camera is off (it is the game's); in the classic way of playing
// the whole map closes with it.
bool WorldZoomMapKeyLetGo();
// Game thread: the camera is far enough for a double click to bring it near (below the z where the lines round the settlements begin, or
// on the whole of a small map).
bool WorldZoomFar();
// Game thread: the camera goes at once to z = 1 on the point the mouse was last at.
void WorldZoomComeNear();
// Game thread: a step of the game's scroll is running; SetViewRect asks whether to take its rectangle (true: the camera pans by it and
// the game's view stays).
void WorldZoomScrollBegin();
void WorldZoomScrollEnd();
bool WorldZoomTakeViewRect(const int *rect);
// Game thread: the game centred its view on the projected point `pos` (a hero, a group, the minimap, a script, an object followed): the
// camera goes there. The camera's own calls are left out.
void WorldZoomNoteCenterOn(const int *pos);
// Render thread: the world was drawn (the game's world stays silenced while this keeps coming).
void WorldZoomNoteWorldDrawn();
// Any thread: what to draw now, or null while the camera is off.
std::shared_ptr<const WorldFrame> WorldZoomLatest();

// What is shown of the scenes read: one, with what moved in it `back` of the way to where it was in the one before.
struct WorldShown {
	std::shared_ptr<const WorldScene> scene;
	float back = 0;
};
// Render thread: what to show of them at `now` for `cam`, a little behind the match (core/playout.h), so units move evenly although the
// scenes come unevenly.
WorldShown WorldZoomShown(const WorldCamSample &cam, int64_t now);
// Any thread: changes each time what was known of a match is dropped (it ended, or another one loads).
uint64_t WorldZoomMatchSerial();
// Any thread: the graphics card lost all it was given; the land and the objects' pictures are read again with the next update.
void WorldZoomCardLost();
// A draw from the match's shared random generator (net/rejoin_trace.cpp): counted when it comes from the code of the continuous zoom,
// which must never draw.
void WorldZoomNoteRandomDraw(const void *caller);
