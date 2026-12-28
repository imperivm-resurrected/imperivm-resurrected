// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "game/minimap.h"
#include "game/worldfog.h"

// The living world of the continuous zoom (game/worldzoom.h): every object of the map the local player may see (every object of the
// map's grid of cells, whatever its kind, not only those near the game's view) and the decor, each with the picture the game would draw
// it with now (its animation, its direction, its owner's colours), as instances for the presenter (app/worldgpu.h), taken on the game
// thread with the updates of the match. The objects are read as they are; the entity of a class the game has not loaded yet is loaded
// by the game's own CVXScriptClass::GetEntity, as it would the first time one shows near its view. The frame of an object without a
// visual of its own (one far from the game's view) is found from its own animation fields as its visual would show it
// (CVXMapObj::PlayVisualAnimation 0053f4c0, CVXVisibleEntity::PlayAnimation 0062a0e0 and Draw 00629a50), and so are its ring and its
// health bar. The pictures of every entity are loaded ahead when the first object of it is met; one whose pictures are not all on the card
// yet is drawn with the last ones that were.
// Units the local player does not see are never handed over; what it has not explored is drawn black by the presenter.

// What an instance draws: a picture of the atlas (game/worldsprites.h) through its palette, the ground under it halved (a shadow), black
// over the ground as each texel says, its own RGB555 colours, the clouds' two mixes (adding light, or taking it), a rectangle of `color`
// (a health bar), the ellipse inscribed in it, a projected pixel wide (a ring), or the notches of a bar's stamina, three pixels each.
enum : uint8_t {
	kSpriteIndexed = 0, kSpriteShadow = 1, kSpriteAlpha = 2, kSpriteRgb = 3, kSpriteLighten = 4, kSpriteDarken = 5, kSpriteFill = 6, kSpriteRing = 7,
	kSpriteNotches = 8
};

// An instance of the presenter's pass, 40 bytes as its vertex stream reads them: on the projected rectangle (x, y, w, h), the cell at
// (cellX, cellY) of the page.
struct WorldSprite {
	float x = 0, y = 0, w = 0, h = 0;
	uint16_t cellX = 0, cellY = 0, page = 0, palette = 0;
	// How the texels are (kWorldTexels...), and the one that shows nothing.
	uint8_t kind = kSpriteFill, texels = 0, clear = 0, unused = 0;
	// R, G, B, A bytes.
	uint32_t color = 0xffffffffu;
	float alpha = 1;
	// From here to where it was in the scene before (WorldScene::serial less one), when it moved.
	int16_t backX = 0, backY = 0;
};
static_assert(sizeof(WorldSprite) == 40, "the presenter reads 40 bytes an instance");

// A strip of the land near the camera: where it is (projected) and its slot of the presenter's array.
struct WorldLandStrip {
	float x = 0, y = 0, w = 0, h = 0;
	float slot = 0;
	// How many seconds it had been showing at WorldFrame::landAt (game/worldnear.h).
	float shown = 0;
};

// A unit or building of the local player (or one that shares its sight): what it sees, around (x, y) of the projected space, `radius`
// world units.
struct WorldViewer {
	float x = 0, y = 0, radius = 0, unused = 0;
};

// Where the presenter draws an icon: at its point, over a soldier, or on the minimap alone.
enum WorldIconPlace : uint8_t { kIconAtPoint, kIconOverUnit, kIconMinimapOnly };

// An icon the game puts on its strategic map (units under attack, an army that starves, a settlement taken, a mark of the chat, a note): its
// point of the projected space and its picture, whose rectangle is in logical pixels from that point: as large on screen at any z.
struct WorldIcon {
	float x = 0, y = 0;
	WorldSprite sprite;
	uint8_t place = kIconAtPoint;
	// Over a soldier: the projected point the picture's rectangle is from instead, that of the top of its health bar, and from there to where
	// it was a scene before.
	float overX = 0, overY = 0;
	int16_t backX = 0, backY = 0;
	// It shows at any z, not from afar alone.
	bool always = false;
	// Of two notifications that overlap, only the one with the higher priority shows (a note always does).
	bool note = false;
	uint32_t priority = 0;
	// What the minimap makes of it (kAlertAttack...), and the colour (R, G, B, A bytes) of who put a mark there.
	uint8_t alert = kAlertNone;
	uint32_t color = 0;
};

// A settlement: the corners of one shape (projected, in order) and its owner's colour, grey for nobody's, or white while it is selected.
// That shape grown by `grow`, as a circle on the ground looks (kZoneFlat as tall as it is wide), holds the pictures of all its buildings.
constexpr int kZoneCorners = 16;
constexpr float kZoneFlat = 181.0f / 256.0f;
struct WorldZone {
	float corners[kZoneCorners][2] = {};
	// R, G, B, A bytes; A is how strong it is drawn.
	uint32_t color = 0;
	uint32_t count = 0;
	float grow = 0;
};

// Something on the minimap, at its point of the projected space.
struct WorldDot {
	float x = 0, y = 0;
	// R, G, B, A bytes: its owner's colour, white while it is selected.
	uint32_t color = 0;
	uint8_t kind = kDotUnit;
	// A settlement of nobody.
	bool nobody = false;
	// When the player took or lost a settlement while the minimap was there to see it (WorldCamNow), else 0.
	int64_t takenAt = 0;
};

struct WorldScene {
	uint64_t serial = 0;
	// The pictures it draws with (WorldSpritesEpoch).
	uint64_t epoch = 0;
	// The match's clock and when it was read (WorldCamNow), and the projected rectangle it has the objects of.
	unsigned tick = 0;
	int64_t at = 0;
	float view[4] = {};
	// The objects it leaves out for want of any picture of them.
	int missing = 0;
	// In the order they are drawn.
	std::vector<WorldSprite> sprites;
	// Only when asked for: the settlements, and the pictures of the soldiers and priests that are, again, with `color`
	// their owner's, or white while they are selected (the presenter draws a line of it round their shapes).
	std::vector<WorldZone> zones;
	std::vector<WorldSprite> armies;
	// Only when asked for too: the pictures of the settlements' buildings (forts, altars, caves, ruins, towns), with `color` their owner's,
	// grey for nobody's, or white while one of the settlement's is selected: a line of it goes round them, with nothing inside.
	std::vector<WorldSprite> outlines;
	std::vector<WorldViewer> viewers;
	std::vector<WorldIcon> icons;
	// Only when asked for: what the minimap shows of the whole map: the settlements first, nobody's and then the rest with the cities after, and the
	// heroes last. What the local player may not see, or has not explored, is not there.
	std::shared_ptr<const std::vector<WorldDot>> dots;
	// The siege engine (or the mist) about to be placed, with the circle of its reach, and the projected point it was read at: the
	// presenter puts it under the cursor.
	std::vector<WorldSprite> placing;
	float placingX = 0, placingY = 0;
	// What no viewer sees is darkened.
	bool vision = false;
	// What is not explored is black; null: all is explored.
	std::shared_ptr<const WorldFogGrid> explored;
};

// Game thread, with each update of a match in which the world may be drawn: reads the map's decor (once per map, a slice at a time) and
// loads the entities of the classes met.
void WorldObjectsStep();
// Game thread, with the updates of the match while the world is drawn: the scene of the objects in `view` (the projected rectangle the
// camera may show before the next scene: left, top, right, bottom), or null when it cannot be read. `owned`: with its zones and its
// armies. `minimap`: with the dots of the whole map, which are read again a few times a second.
std::shared_ptr<const WorldScene> WorldObjectsCapture(const float view[4], bool owned, bool minimap);
// Game thread: the object of the last scene the mouse picks at the projected point (x, y) with the camera at `z`, or null: as the game picks
// (game/worldpick.h), but from what is drawn, wherever the game's own view is, so the object may have no visual yet.
char *WorldObjectsPick(float x, float y, float z);
// Game thread: the match is over.
void WorldObjectsForget();
