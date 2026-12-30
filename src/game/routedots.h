// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "game/unitroutes.h"

// The dots of the routes of what is selected (game/unitroutes.h), as both ways of playing show them: gold, as far apart on screen at any
// zoom, with a dark rim, a larger one where each order ends and an arrow to where the army was told to look.

// How far the arrow reaches and half its width, for a dot of radius 1 (shaders/dot.hlsl).
const float kRouteArrowTip = 3.9f, kRouteArrowHalf = 1.15f;
const uint32_t kRouteDotRgb = 0xffc846;

struct RouteDot {
	float x = 0, y = 0, r = 0;
	// The arrow that comes out of it, and its angle.
	bool arrow = false;
	float angle = 0;
};
// A projected point is at (x * scaleX + left, y * scaleY + top) of the picture; dots out of its w x h are left out, unless w is 0.
struct RouteDotView {
	float scaleX = 1, scaleY = 1, left = 0, top = 0;
	float w = 0, h = 0;
	// The pixels of the picture a pixel of the design takes.
	float px = 1;
	// Only where the orders end, without the way there.
	bool endsOnly = false;
	// With the arrows of where the armies will look.
	bool looks = true;
};
inline float RouteDotRim(const RouteDotView &view) { return view.px; }
// How far a dot reaches from its centre, its rim included.
float RouteDotReach(const RouteDot &dot, float rim);
std::vector<RouteDot> LayRouteDots(const std::vector<UnitRoute> &routes, const RouteDotView &view);
// How much of the dot's colour, and of the black of its rim, is at a point (x, y) from its centre (as shaders/dot.hlsl).
void RouteDotCover(const RouteDot &dot, float rim, float x, float y, float &body, float &dark);

// The classic way of playing has no camera of ours: its dots go on the game's own picture of the map view. All on the game's thread.

// The routes to show from now on, null for none: what changes of them is painted again by the game.
void ClassicRoutesSet(std::shared_ptr<const std::vector<UnitRoute>> routes);
// The match is over: nothing is painted again.
void ClassicRoutesForget();
std::shared_ptr<const std::vector<UnitRoute>> ClassicRoutes();
bool ClassicRoutesShown();
// Paints the dots on a part of the map view the game has just painted. rows[i] is row y0 + i of the picture (15 bits a pixel), x0 to x1 and
// y0 to y1 the part, inclusive, and (originX, originY) where the projected point (0, 0) is in the picture.
void ClassicRoutesPaint(const std::vector<uint16_t *> &rows, int x0, int y0, int x1, int y1, int originX, int originY);
// Whether any dot is in that part, in projected pixels.
bool ClassicRoutesIn(int x0, int y0, int x1, int y1);
