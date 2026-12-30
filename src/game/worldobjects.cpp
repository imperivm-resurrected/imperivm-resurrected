// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldobjects.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstring>
#include <new>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/crashlog.h"
#include "core/hull.h"
#include "core/log.h"
#include "core/workers.h"
#include "game/chat.h"
#include "game/gamelayout.h"
#include "game/healthbars.h"
#include "game/noticeunits.h"
#include "game/worldpick.h"
#include "game/worldsprites.h"

namespace {
typedef unsigned char(__fastcall *IsExplored_t)(void *exploration, void *edx, unsigned *point, unsigned player);
typedef unsigned(__fastcall *Height_t)(void *map, void *edx, unsigned *position);
typedef int(__fastcall *IsKindOf_t)(void *self, void *edx, const char *name);
typedef unsigned(__fastcall *VectorToDir_t)(void *table, void *edx, unsigned count, unsigned vector);
typedef void *(__fastcall *GetEntity_t)(void *cls);
typedef int(__fastcall *RingColour_t)(void *obj);
typedef int(__fastcall *StartAnimation_t)(void *obj, void *edx, int anim, int fromX, int fromY, int toX, int toY, int delay, int duration);
typedef int(__cdecl *PickFilter_t)(const char *obj);
typedef int(__fastcall *MapObjIs_t)(const char *obj);
typedef int(__fastcall *RleClear_t)(const void *rle, void *edx, int x, int y);
typedef void(__stdcall *ScreenToMap_t)(unsigned *out, const unsigned *in);
typedef const char *(__fastcall *ImageForSize_t)(void *images, void *edx, int radius, unsigned second);

// CVXGame: its CVXFog (+0xd4 set while units out of sight are hidden, +0xd8 while what is not explored is shaded).
// +0x129c: the scheduler of the visuals, its first dword its ms.
const ptrdiff_t kGameVisualClock = 0x129c;
const ptrdiff_t kGameFog = 0x44d4, kFogVision = 0xd4, kFogExplored = 0xd8;
// CVXMap: its grid of cells (+0x24, 128 cells a row, a row for each 256 units of the world's height), its exploration (+0xb0), the world's bounds
// (+0xb4, inclusive) and its decor (+0x8c a 16-bit value for each square of 64 units, two to a dword, +0x9c dwords a row).
const ptrdiff_t kMapCells = 0x24, kMapExploration = 0xb0, kMapBounds = 0xb4, kMapDecor = 0x8c, kMapDecorStride = 0x9c;
// CVXMapCell (0x1c bytes, 256 x 256 units each): its first object +8.
const ptrdiff_t kCellSize = 0x1c, kCellFirst = 8;
const int kCellsARow = 128, kCellUnits = 256;
// CVXMapObj: the clock (+0x18, a pointer to the match's ms), its position (+0x24), flags (+0x2c), next in its cell (+0x34), class
// (+0x3c), visual (+0x40, null away from the game's view) and its animation: the state (+0x44, an animation below 0x1c, else a still
// state + 0x1c), the direction it faces (+0x48), the animation it plays (+0x50) after the one between (+0x54) from +0x58, the point it
// came from (+0x5c) and the time it takes (+0x64) from +0x68 (CVXMapObj::StartAnimation 0053e6c0, OnAnimThread 0053f6a0).
const ptrdiff_t kObjClock = 0x18, kObjPos = 0x24, kObjFlags = 0x2c, kObjNext = 0x34, kObjClass = 0x3c, kObjVisual = 0x40;
const ptrdiff_t kObjState = 0x44, kObjDir = 0x48, kObjAnim = 0x50, kObjAnimBefore = 0x54, kObjBeforeAt = 0x58, kObjFrom = 0x5c;
const ptrdiff_t kObjDuration = 0x64, kObjAnimAt = 0x68;
// CVXScriptObj: owner (a CVXPlayer), health, stamina and sight; CVXUnit: what holds it (0xffff: nothing) and its level (GetLevel 00511c60).
const ptrdiff_t kObjOwner = 0x70, kObjHealth = 0xc0, kObjStamina = 0xc4, kObjMaxHealth = 0xc8, kObjSight = 0xd0, kUnitHolder = 0x154;
const ptrdiff_t kUnitLevel = 0x184;
// CVXMap: its settlements, a vector of pointers. CVXSettlement: its buildings' handles (a std::deque<ushort> of blocks of 8: the blocks,
// how many there are, the first one's place and their count; CVXSettlement::FindBuildingOfClass 005c2c80), its central one's and its owner.
const ptrdiff_t kMapSettlements = 0x4c, kMapSettlementsEnd = 0x50, kBuildingBlocks = 0x6c, kBuildingBlockCount = 0x70, kBuildingFirst = 0x74;
const ptrdiff_t kBuildingCount = 0x78, kSettlementCentre = 0x8c, kSettlementOwner = 0x90;
// Its slot 52 (+0xd0): the colour of its selection ring, -1 without one (CVXUnit 005d3af0, the others 005a7a60): it only reads.
const int kSlotRingColour = 52;
// Flags: the owner's bit (low 16), invisible, a unit, a building, a hero, a listener of the map's scripts (not seen by the fog).
const unsigned kFlagInvisible = 0x200000, kFlagUnit = 0x400000, kFlagBuilding = 0x800000, kFlagHero = 0x1000000, kFlagScripted = 0x8000000;
// CVXScriptClass: its entity once resolved (+0x224 set, the entity at +0x228; CVXScriptClass::GetEntity 0059a780), the radius of its
// selection ring (+0x2e0), whether its objects can hide (+0x674) and its health bar's row (+0x6c4, a short) and kind (+0x6c8: 0 none, 1 as
// wide as +0x2dc each side, 3 a wide one, else a narrow one).
const ptrdiff_t kClassResolved = 0x224, kClassEntity = 0x228, kClassRingRadius = 0x2e0, kClassBarHalf = 0x2dc, kClassHides = 0x674;
const ptrdiff_t kClassBarY = 0x6c4, kClassBarKind = 0x6c8;
// Its always_visible_on_minimap: the strategic map showed its units wherever the player had explored, also out of sight (00616180).
const ptrdiff_t kClassOnMap = 0x318;
// CVXVisibleObj (the visual): hidden (+0x2c), its projected position (+0x34), entity (+0x7c), opacity in
// percent (+0x88), state (+0x98, as the object's), segment of the animation (+0x9c), direction shown (+0xa0) and the one it turns to
// (+0xa4), each layer's offset (+0xc4, 8 bytes a layer) and the layers that take the object's tint (+0x5c4, a bit each).
const ptrdiff_t kVisHidden = 0x2c, kVisPos = 0x34, kVisEntity = 0x7c, kVisOpacity = 0x88, kVisState = 0x98;
const ptrdiff_t kVisSegment = 0x9c, kVisDir = 0xa0, kVisDirTo = 0xa4, kVisOffsets = 0xc4, kVisTinted = 0x5c4;
// Its tint (+0x3c, a CPaletteShaderKey; game/worldsprites.h): the effect 0 takes the owner's shades (its parameter: the owner + 1), 4
// lightens the greys as the level its parameter is.
const ptrdiff_t kVisTint = 0x3c;
const uint32_t kEffectGreys = 4;
// Its selection ring and health bar (CVXVisibleObj::Draw 0062b5b0, DrawVisibleObjHealthBar 0062ac80): the ring's colour (RGB555, -1
// none), offset from the position and sheet (+0x608, null for a building's), the bar's row (a short, from the position), whether it
// shows and whether it has the badge (+0x5f4: its object carries something); the object it shows (+0x60c). The badge: 5 x 5 pixels.
const ptrdiff_t kVisBarY = 0x5ec, kVisRingColor = 0x5e8, kVisBarShown = 0x5f0, kVisBarBadge = 0x5f4, kVisRingOffset = 0x600, kVisRingImage = 0x608;
const ptrdiff_t kVisOwner = 0x60c;
// Each layer's z and the ring's (CVXZEntry, 0x20 bytes each): below zero in the bins of z that data/zbins.xml leaves unsorted (shadows,
// rings, fires, smoke, shots), where it is the z with its sign changed (CVXVisibleMgr::FindZBin 00625910): EntryZ.
const ptrdiff_t kVisLayerZ = 0x1e0, kVisRingZ = 0x5e4, kZEntrySize = 0x20;
// What UpdateVisual (slot 23) of these classes reads to move a layer, hide the visual or hold it at a frame:
// CVXGate: how far its leaf (layer 2) is up. CVXArrowShot: whether it is drawn and the height it aims at (-1 none).
// CVXCatapultShot: its height, a parabola (a float each: a, b, c and the time). CVXFeedback: the offset of all its layers.
// CVXFireSmoke: how strong it is and what it burns on, whose main smoke (+0x2c) hides while weak. CVXFlyingUnit: flags (0x400000 in the
// air) and the heights it goes between. CVXCatapult: the frame it is built up to. CVXShip: whether it is being built, its direction, frame.
const int kSlotUpdateVisual = 23, kSlotCreateVisual = 10;
const ptrdiff_t kGateUp = 0x20c, kArrowDrawn = 0x84, kArrowAim = 0x8c, kShotCurve = 0x70, kShotTime = 0x80, kFeedbackShift = 0x74, kFeedbackFollows = 0x70;
const ptrdiff_t kSmokeStrength = 0x70, kSmokeOf = 0x7c, kSmokeMain = 0x2c, kUnitState = 0x194, kFlyFrom = 0x1cc, kFlyTo = 0x1d0;
const ptrdiff_t kCatapultFrame = 0x20c, kShipBuilt = 0x1d0, kShipDir = 0x1d4, kShipFrame = 0x230;
const unsigned kFlagFrozen = 0x2000000, kStateInAir = 0x400000;
// A unit the strategic map left out.
const unsigned kStateOffMap = 0x4000000;
const int kGateLeaf = 2, kArrowHighZ = 800, kBirdZ = 1000, kShipAnim = 16;
// The z of a bird's first two layers and of its ring from 11 pixels over the ground on (CVXFlyingUnit::UpdateVisual 0051b300).
const int kAloftZ[2] = {0x41a, 0x3f2}, kAloftRingZ = 0x401, kAloftFrom = 11;
const int kBadgeSide = 5;
// CVXGame +0x12c8: the local player; its diplomacy (+0x24, a dword for each player, bit 0 an ally) decides whose bars show in modes 2
// (allies) and 3 (enemies) of g_healthBarMode. The bit 4 of an owner's towards the local player: it sees what the owner does.
const ptrdiff_t kGameLocalPlayer = 0x12c8, kPlayerDiplomacy = 0x24;
const unsigned kSharesSight = 0x10;
// CSelectionManager: the ghost of what is about to be placed, and the colour the game gives its ring, as wide as a siege engine reaches
// (UpdatePlacementPreview 005e63b0).
const ptrdiff_t kManagerPlacing = 0x68;
const int kPlacingColor = 0x6318;
// CVXEntity: its directions (+0x284), images (+0x2b8, 32 of them), states (+0x640 of them from +0x644, 0x54 bytes each: +0x40 image or
// -1, +0x44 its row, +0x48 offset, +0x50 a short animation or 0xffff and +0x52 its frame), layers (+0x8e4 of them from +0x928, 0x5c
// bytes each: +0 default image, +4 z, +8 offset, +0x10 the offset it is sorted by, +0x18 percent, +0x19 xray, +0x1a not tinted on a
// building) and animations (+0x146c, 28 of them) (CVXEntity::GetAnimImage 005fd920, GetAnimOffset 005fdec0).
const ptrdiff_t kEntityDirs = 0x284, kEntityImages = 0x2b8, kEntityStates = 0x640, kEntityState0 = 0x644, kEntityLayers = 0x8e4;
const ptrdiff_t kEntityLayer0 = 0x928, kEntityAnims = 0x146c;
const ptrdiff_t kStateSize = 0x54, kStateImage = 0x40, kStateRow = 0x44, kStateOffset = 0x48, kStateAnim = 0x50, kStateFrame = 0x52;
const ptrdiff_t kLayerSize = 0x5c, kLayerZ = 4, kLayerOffset = 8, kLayerSort = 0x10, kLayerPercent = 0x18, kLayerXray = 0x19;
const ptrdiff_t kLayerPlain = 0x1a;
// The z of the pad a building stands on, which takes no tint either.
const int kPadZ = 500;
// The z of the selection rings (CVXVisibleObj::CVXVisibleObj 0062b1e0).
const int kRingZ = 0x352;
const int kImageCount = 32, kAnimCount = 28, kStill = 0x1c, kMaxLayers = 32;
// CVXEntityAnim: the states before and after it (+0x40, +0x44), its segments (+0x48), its time (+0x4c), each layer's image (+0x5c, -1
// for its state's) and offset (+0xdc), each segment's time (+0x1dc); with +0x58 set the visual moves a pixel at a time, else once a segment.
const ptrdiff_t kAnimStart = 0x40, kAnimEnd = 0x44, kAnimSegments = 0x48, kAnimTime = 0x4c, kAnimSmooth = 0x58, kAnimImages = 0x5c, kAnimOffsets = 0xdc;
const ptrdiff_t kAnimSegmentTimes = 0x1dc;
const int kMaxSegments = 64;
// CVXRLEImage: mode (+4), cells (+8, 0x14 bytes each: the CRLE and its top left), columns (+0x14), rows (+0x18), palette (+0x2c). Its
// proxies: columns (+0x10), rows (+0x14), the sheet (+0x18). The cell it is at (+0xc its column, +0x10 its row) and that one's bounds
// (+0x1c, inclusive). A CRLE's data (+0x10).
const ptrdiff_t kImageMode = 4, kImageCells = 8, kImageCols = 0x14, kImageRows = 0x18, kImagePalette = 0x2c;
const ptrdiff_t kImageCol = 0xc, kImageRow = 0x10, kImageBounds = 0x1c, kRleData = 0x10;
const ptrdiff_t kProxyCols = 0x10, kProxyRows = 0x14, kProxyImage = 0x18;
const ptrdiff_t kImageCellSize = 0x14;
// The sheet's modes (CVXRLEImage::DrawToDC 0060bd30): 0 RGB555, 1 palette, 2 palette with the owner's shades on indices 0..63 (these two
// with an opacity), 4 a shadow (the ground under it halved), 5 clouds (the ground lit towards white by each pixel, or with the percent's
// top bit set darkened by what it lacks), 6 alpha (each byte takes the ground that far towards a colour). It draws nothing of mode 3 nor of
// those past 6.
const int kModePalette = 1, kModeShades = 2, kModeNotDrawn = 3, kModeShadow = 4, kModeClouds = 5, kModeAlpha = 6, kModeLast = 6;
// A tint's percent for the clouds (+0x18) and its opacity (+0x19), of g_defaultLayerTint for a layer without its owner's tint.
const ptrdiff_t kTintClouds = 0x18, kTintAlpha = 0x19;
// CDirTable: the table for a count of directions that is a multiple of 4 (one dword for each 4), else the circle's (+0x24 + 4n).
const ptrdiff_t kDirCircles = 0x24;

// The classes of the objects whose entity the game has not loaded yet (it does so the first time one animates or gets a visual) are
// loaded through its own CVXScriptClass::GetEntity, for up to this long in each update (one at least).
const double kResolveBudgetMs = 2.0;
// The objects of the whole map are gone through this often for the entities among them, whose pictures are copied for up to kPreloadMs with
// each update.
const DWORD kMeetEveryMs = 1000;
const double kPreloadMs = 2.0;
// What is kept of an object drawn whole is let go after this many scenes without it.
const uint64_t kKeepScenes = 600;
const DWORD kReportEveryMs = 10000;
const DWORD kDecorCheckEveryMs = 2000;
const double kDecorBudgetMs = 1.0;
const int kMaxObjectsInCell = 4096;
const size_t kMostObjects = 100000;
// From afar, the soldiers that are selected and the settlement a selected building is of: white, whoever they are of.
const uint32_t kSelectedColor = 0xffffffffu;
// The line round nobody's troops and the wild beasts: the grey of nobody's (CONST.INI), lighter as the players' colours are (Lighter).
const uint32_t kNobodyColor = 0xffabababu;
// The line round nobody's settlements (forts, altars, ruins, caves): the light grey they had on the strategic map, fainter than a player's.
const uint32_t kNobodyZoneColor = 0xb4b8c8d0u;
// The most the relief lifts an object, in projected pixels (what GetHeightAt takes off its flat y), for the test of whether it is near the
// scene before its frame is found.
const int kMaxRelief = 2048;
// The objects of the scene are drawn up to this far out of it (their pictures reach that far from where they stand).
const float kSceneMargin = 1024;
// The game looks for what is under the mouse among the objects this near it.
const int kPickFrom = 512;
// One scene in this many finds the frame of the objects with a visual from their own fields too, to check that reading.
const uint64_t kCheckEvery = 30;
// A shot's visual is moved some milliseconds apart: its layers may be this far from where they are now.
const int kShiftSlack = 12;

int64_t Now()
{
	LARGE_INTEGER q;
	QueryPerformanceCounter(&q);
	return q.QuadPart;
}

// A read of the game's memory that may fault: the fault is counted by its caller, not written as a crash.
template <class F> auto Quietly(F &&read)
{
	struct Quiet {
		Quiet() { ++g_crashLogQuiet; }
		~Quiet() { --g_crashLogQuiet; }
	} quiet;
	return read();
}

double Ms(int64_t ticks)
{
	static const int64_t f = [] {
		LARGE_INTEGER q;
		QueryPerformanceFrequency(&q);
		return q.QuadPart > 0 ? q.QuadPart : 1;
	}();
	return 1000.0 * static_cast<double>(ticks) / static_cast<double>(f);
}

// The key the game sorts its pictures by (CVXZEntry::Reposition 00623e70): z, then y, then x from right to left.
uint64_t SortKey(int z, int x, int y)
{
	const uint64_t zz = static_cast<uint64_t>(std::clamp(z, -32768, 32767) + 32768);
	const uint64_t yy = static_cast<uint64_t>(std::clamp(y, -0x800000, 0x7fffff) + 0x800000);
	const uint64_t xx = 0xffffffu - static_cast<uint64_t>(std::clamp(x, -0x800000, 0x7fffff) + 0x800000);
	return (zz << 48) | (yy << 24) | xx;
}

// The z of a CVXZEntry, whose z field is at `at`.
int EntryZ(const char *at) { return std::abs(*reinterpret_cast<const int *>(at)); }

uint32_t Rgba(unsigned p555)
{
	const auto five = [](unsigned v) { return (v * 255 + 15) / 31; };
	return five((p555 >> 10) & 31) | (five((p555 >> 5) & 31) << 8) | (five(p555 & 31) << 16) | 0xff000000u;
}

// A player's colour a sixth lighter, as the game put it on its strategic map (ZoomMapGetObjColor 0060fb90): the dark ones show on the land.
uint32_t Lighter(uint32_t rgba)
{
	const unsigned r = rgba & 0xff, g = rgba >> 8 & 0xff, b = rgba >> 16 & 0xff, top = std::max({r, g, b, 1u}), to = std::min(255u, top + 43);
	return r * to / top | (g * to / top) << 8 | (b * to / top) << 16 | 0xff000000u;
}

// ---- The picture of a layer, as the game draws it ----------------------------------------------------------------------------------

// How an object is drawn now: its entity, state, segment, direction, projected position, the offsets of its visual's layers (null
// without one), its opacity, its tint and the layers that take it.
struct Frame {
	const char *entity = nullptr;
	int state = kStill, segment = 0, dir = 0;
	int px = 0, py = 0;
	const int *offsets = nullptr;
	// Its visual's z of each layer (null without one).
	const char *zs = nullptr;
	// Without a visual: the layers its class moves and how far, a bird in the air (its layers sorted over the rest) and whether it hides.
	unsigned shifted = 0;
	int shiftX = 0, shiftY = 0;
	bool aloft = false, hidden = false;
	int opacity = 100;
	unsigned tinted = 0xffffffffu;
	WorldTint tint;
};

struct Pick {
	const char *image = nullptr;
	int col = 0, row = 0, x = 0, y = 0;
};

// A layer's picture in a still state S (GetAnimImage and GetAnimOffset). Reads the game's memory: inside a __try of the caller.
bool StatePick(const char *entity, int s, int layer, int col, int x, int y, Pick &out)
{
	if (s < 0 || s >= Field<int>(entity, kEntityStates)) return false;
	const char *state = entity + kEntityState0 + static_cast<ptrdiff_t>(s) * kStateSize;
	const char *l = entity + kEntityLayer0 + static_cast<ptrdiff_t>(layer) * kLayerSize;
	const unsigned anim = Field<unsigned short>(state, kStateAnim);
	int image = 0, row = 0, ox = 0, oy = 0;
	if (anim != 0xffff) {
		if (anim >= static_cast<unsigned>(kAnimCount)) return false;
		const char *a = Field<const char *>(entity, kEntityAnims + 4 * static_cast<ptrdiff_t>(anim));
		if (!a) return false;
		image = Field<int>(a, kAnimImages + 4 * layer);
		row = Field<unsigned short>(state, kStateFrame);
		if (image < 0) {
			image = Field<int>(l, 0);
			row = 0;
			ox = Field<int>(l, kLayerOffset);
			oy = Field<int>(l, kLayerOffset + 4);
		}
		else {
			ox = Field<int>(a, kAnimOffsets + 8 * layer);
			oy = Field<int>(a, kAnimOffsets + 8 * layer + 4);
		}
	}
	else if (Field<int>(state, kStateImage) == -1) {
		image = Field<int>(l, 0);
		row = s;
		ox = Field<int>(l, kLayerOffset);
		oy = Field<int>(l, kLayerOffset + 4);
	}
	else {
		image = Field<int>(state, kStateImage);
		row = Field<int>(state, kStateRow);
		ox = Field<int>(state, kStateOffset);
		oy = Field<int>(state, kStateOffset + 4);
	}
	if (image < 0 || image >= kImageCount) return false;
	out.image = Field<const char *>(entity, kEntityImages + 4 * static_cast<ptrdiff_t>(image));
	out.col = col;
	out.row = row;
	out.x = x + ox;
	out.y = y + oy;
	return out.image != nullptr;
}

// A layer's picture for the object's state and segment (CVXVisibleEntity::Draw). Inside a __try of the caller.
bool FramePick(const Frame &f, int layer, Pick &out)
{
	int x = f.px, y = f.py;
	if (f.offsets) {
		x += f.offsets[2 * layer];
		y += f.offsets[2 * layer + 1];
	}
	else if ((f.shifted >> layer) & 1) {
		x += f.shiftX;
		y += f.shiftY;
	}
	if (f.state >= kStill) return StatePick(f.entity, f.state - kStill, layer, f.dir, x, y, out);
	if (f.state < 0) return false;
	const char *a = Field<const char *>(f.entity, kEntityAnims + 4 * static_cast<ptrdiff_t>(f.state));
	if (!a) return false;
	if (f.segment == 0) return StatePick(f.entity, Field<int>(a, kAnimStart), layer, f.dir, x, y, out);
	if (f.segment == Field<int>(a, kAnimSegments) - 1) return StatePick(f.entity, Field<int>(a, kAnimEnd), layer, f.dir, x, y, out);
	const int image = Field<int>(a, kAnimImages + 4 * layer);
	if (image == -1) return StatePick(f.entity, Field<int>(a, kAnimStart), layer, f.dir, x, y, out);
	if (image < 0 || image >= kImageCount) return false;
	out.image = Field<const char *>(f.entity, kEntityImages + 4 * static_cast<ptrdiff_t>(image));
	out.col = f.dir;
	out.row = f.segment - 1;
	out.x = x + Field<int>(a, kAnimOffsets + 8 * layer);
	out.y = y + Field<int>(a, kAnimOffsets + 8 * layer + 4);
	return out.image != nullptr;
}

struct CellPick {
	WorldSpriteKey key;
	const void *palette = nullptr;
	const char *sheet = nullptr;
	int x0 = 0, y0 = 0, mode = 0;
};

std::atomic<int> g_unknownImages{0};

// The cell (col, row) of an image, through its proxies, as SetCell would pick it (out of range: 0). Inside a __try of the caller.
bool CellOf(const char *image, int col, int row, CellPick &out)
{
	for (int depth = 0; depth < 3 && image; depth++) {
		const uintptr_t vt = Field<uintptr_t>(image, 0);
		if (vt == addr::kRleImageVtable) {
			const int cols = Field<int>(image, kImageCols), rows = Field<int>(image, kImageRows);
			if (cols <= 0 || rows <= 0) return false;
			if (col < 0 || col >= cols) col = 0;
			if (row < 0 || row >= rows) row = 0;
			const char *cell = Field<const char *>(image, kImageCells) + static_cast<ptrdiff_t>(row * cols + col) * kImageCellSize;
			out.key.rle = Field<const void *>(cell, 0);
			if (!out.key.rle) return false;
			out.key.data = Field<const void *>(out.key.rle, kRleData);
			out.sheet = image;
			out.x0 = Field<int>(cell, 4);
			out.y0 = Field<int>(cell, 8);
			out.mode = Field<int>(image, kImageMode);
			out.palette = Field<const void *>(image, kImagePalette);
			return true;
		}
		if (vt != addr::kPingPongImageVtable && vt != addr::kReverseImageVtable) {
			if (g_unknownImages++ < 4) LogW("game", "far view: an image of a kind not drawn (vtable %08x)", static_cast<unsigned>(vt));
			return false;
		}
		const int cols = Field<int>(image, kProxyCols), rows = Field<int>(image, kProxyRows);
		if (cols <= 0 || rows <= 0) return false;
		if (col < 0 || col >= cols) col = 0;
		if (row < 0 || row >= rows) row = 0;
		// CVXPingPongImage::MirrorColumn 005fd0c0 and CVXReverseImage::FlipRow 005fd170, which remap the row.
		if (vt == addr::kReverseImageVtable || row >= (rows + 1) / 2) row = rows - row - 1;
		image = Field<const char *>(image, kProxyImage);
	}
	return false;
}

struct Layer {
	int index = 0;
	CellPick cell;
	// The cell's top left in the projected space.
	int x = 0, y = 0;
	uint64_t key = 0;
	// Its z and the point it is sorted by, from the object's position.
	int z = 0, sortX = 0, sortY = 0;
	int alpha = 100;
	// The percent of a layer of clouds.
	int clouds = 100;
	WorldTint tint;
};

// What a capture reads of the match first.
struct Context {
	char *game = nullptr, *map = nullptr;
	const char *cells = nullptr;
	int rows = 0;
	int world[4] = {};
	void *exploration = nullptr;
	unsigned viewer = 0, viewerMask = 0;
	bool vision = false, explored = false, xray = false;
	// g_defaultLayerTint.
	WorldTint plain;
	int plainAlpha = 100, plainClouds = 100;
	// The clock of the visuals.
	unsigned clock = 0;
	// g_healthBarMode and the local player's allies (a bit for each player).
	int barMode = 0;
	unsigned allies = 0;
	// What is about to be placed (CSelectionManager +0x68), null with nothing.
	const char *placing = nullptr;
	// Each player's colour for the line round what it owns, 0 for those that are nobody.
	uint32_t ownerColors[layout::kPlayerCount] = {};
	// The units of the whole map are read, for the minimap, not only those near the view.
	bool everywhere = false;
};

// A layer's z without a visual. Inside a __try of the caller.
int OwnZ(const Frame &f, int layer)
{
	return f.aloft && layer < 2 ? kAloftZ[layer] : Field<int>(f.entity, kEntityLayer0 + static_cast<ptrdiff_t>(layer) * kLayerSize + kLayerZ);
}

// The layers of the frame, each with its cell, in `out` (at most kMaxLayers); -1 on a fault. As CVXRLEImage::DrawToDC 0060bd30 draws a
// sheet: mode 3 and those past 6 not at all; only the palette modes (1, 2) with an opacity, which a layer with its owner's tint takes
// from the visual (its percent times the visual's opacity, CVXVisibleEntity::Draw 00629a50) and one without it from kDefaultLayerTint; the
// others opaque. With `undrawn`, those of mode 3 too: the mouse picks them all the same.
int ResolveLayers(const Frame &f, const Context &k, Layer *out, bool undrawn = false)
{
	int n = 0;
	++g_crashLogQuiet;
	__try {
		const int layers = std::min(Field<int>(f.entity, kEntityLayers), kMaxLayers);
		for (int L = 0; L < layers; L++) {
			Pick p;
			CellPick c;
			if (!FramePick(f, L, p) || !CellOf(p.image, p.col, p.row, c)) continue;
			if ((c.mode == kModeNotDrawn && !undrawn) || c.mode < 0 || c.mode > kModeLast) continue;
			const char *l = f.entity + kEntityLayer0 + static_cast<ptrdiff_t>(L) * kLayerSize;
			const int percent = Field<uint8_t>(l, kLayerPercent);
			const int xray = Field<uint8_t>(l, kLayerXray) && k.xray ? 40 : 100;
			Layer &o = out[n++];
			o.index = L;
			o.cell = c;
			o.x = p.x + c.x0;
			o.y = p.y + c.y0;
			o.z = f.zs ? EntryZ(f.zs + kZEntrySize * L) : OwnZ(f, L);
			o.sortX = Field<int>(l, kLayerSort);
			o.sortY = Field<int>(l, kLayerSort + 4);
			o.key = SortKey(o.z, f.px + o.sortX, f.py + o.sortY);
			const bool tinted = ((f.tinted >> L) & 1) != 0;
			o.tint = tinted ? f.tint : k.plain;
			o.clouds = tinted ? percent : k.plainClouds;
			if (c.mode != kModePalette && c.mode != kModeShades) o.alpha = 100;
			else if (tinted) o.alpha = percent * f.opacity * xray / 10000;
			else o.alpha = k.plainAlpha;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		n = -1;
	}
	--g_crashLogQuiet;
	return n;
}

// ---- The objects --------------------------------------------------------------------------------------------------------------------

bool ReadContext(char *game, char *map, Context &c)
{
	__try {
		c.game = game;
		c.map = map;
		c.cells = Field<const char *>(map, kMapCells);
		memcpy(c.world, map + kMapBounds, sizeof(c.world));
		c.exploration = Field<void *>(map, kMapExploration);
		const char *player = layout::LocalPlayer(game);
		const char *fog = Field<const char *>(game, kGameFog);
		if (!c.cells || !player || !fog) return false;
		c.rows = (c.world[3] + 1) / kCellUnits;
		c.viewer = static_cast<unsigned>((player - layout::PlayerAt(game, 0)) / static_cast<ptrdiff_t>(layout::kPlayerSize));
		c.viewerMask = (Field<unsigned>(player, 0x18) | Field<unsigned>(player, 0xc)) & 0xffffu;
		c.vision = Field<int>(fog, kFogVision) != 0;
		c.explored = Field<int>(fog, kFogExplored) != 0 && c.exploration && c.viewer <= 7;
		const unsigned *clock = Field<const unsigned *>(game, kGameVisualClock);
		c.clock = clock ? *clock : 0;
		c.xray = *reinterpret_cast<const int *>(addr::kFlaggedLayersTranslucent) != 0;
		c.plain = *reinterpret_cast<const WorldTint *>(addr::kDefaultLayerTint);
		c.plainClouds = *reinterpret_cast<const uint8_t *>(addr::kDefaultLayerTint + kTintClouds);
		c.plainAlpha = *reinterpret_cast<const uint8_t *>(addr::kDefaultLayerTint + kTintAlpha);
		c.barMode = *reinterpret_cast<const int *>(addr::kHealthBarMode);
		const char *manager = *reinterpret_cast<const char *const *>(addr::kSelectionManager);
		c.placing = manager ? Field<const char *>(manager, kManagerPlacing) : nullptr;
		const char *local = Field<const char *>(game, kGameLocalPlayer);
		for (int i = 0; local && i < 17; i++) {
			if (Field<unsigned>(local, kPlayerDiplomacy + 4 * i) & 1) c.allies |= 1u << i;
		}
		for (int i = 0; i < layout::kPlayerCount; i++) {
			const char *owner = layout::PlayerAt(game, i);
			c.ownerColors[i] = layout::IsNobody(owner, i) ? 0 : Lighter(Rgba(Field<unsigned>(owner, layout::kPlayerColor) & 0x7fff));
		}
		return c.rows > 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// Every object of every cell, whatever its flags (as CVXMap::maybe_RefreshObjectsInRect 00624990 with its mask 0xffffffff): walls,
// gates, shots, fires and the dead too. False on a fault.
bool WalkCells(const Context &c, std::vector<char *> &out, size_t most)
{
	__try {
		for (int r = 0; r < c.rows; r++) {
			for (int col = 0; col < kCellsARow; col++) {
				const char *cell = c.cells + (static_cast<ptrdiff_t>(r) * kCellsARow + col) * kCellSize;
				int guard = 0;
				for (char *o = Field<char *>(cell, kCellFirst); o && guard < kMaxObjectsInCell && out.size() < most; o = Field<char *>(o, kObjNext), guard++)
					out.push_back(o);
			}
		}
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// What the game asks of an object's class by name (CVXScriptClass::IsKindOfName), once a class.
struct ClassKind {
	bool animal = false, military = false, waterSteps = false;
	// Whose it is shows from afar: what fights, the priests (BaseMage, which the game has among the peaceful), the mules with what they
	// carry and the beasts a player summons. Not the sentries on the walls: they are the settlement's, which has its own line.
	bool army = false;
	// Of those, the beasts: nobody's are the wild ones, which only have a line when they are `onMap` (kClassOnMap: not the hens nor the fish)
	// and no crows nor eagles, which fly over the whole map and are not hunted.
	bool beast = false, onMap = false;
	// What the settlement it is the centre of shows as on the minimap.
	uint8_t place = kDotPlace;
};
std::unordered_map<const char *, ClassKind> g_classKinds;

// Whether objects of this vtable are CVXScriptObj (with an owner, health and sight) and whether they are shots, once a vtable.
struct ObjectKind {
	bool script = false, shot = false;
	// Its visual plays the first animation of its entity over and over (CVXDecorObj: the smoke of the chimneys, the fires of the forges and
	// the temples, the wrecks), and nothing of it is in the object.
	bool ambient = false;
	// Its UpdateVisual (slot 23), which tells the classes that move their layers.
	uintptr_t update = 0;
};
std::unordered_map<uintptr_t, ObjectKind> g_objectKinds;
// The last ones asked for, each at the place its vtable gives: thousands of objects a scene are of a few classes.
struct KnownKind {
	uintptr_t vtable = 0;
	ObjectKind kind;
};
KnownKind g_knownKinds[64];

// 1 it is a `className`, 0 not, -1 on a fault.
int IsA(char *obj, uintptr_t className)
{
	int r = -1;
	++g_crashLogQuiet;
	__try {
		char *base = obj + 4 + *reinterpret_cast<int *>(*reinterpret_cast<char **>(obj + 4) + 4);
		const char *name = *reinterpret_cast<const char *const *>(className);
		r = reinterpret_cast<IsKindOf_t>((*reinterpret_cast<void ***>(base))[1])(base, nullptr, name) != 0 ? 1 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		r = -1;
	}
	--g_crashLogQuiet;
	return r;
}

// The first dword of `obj` (an object's vtable), or 0 on a fault.
uintptr_t VtableOf(const char *obj)
{
	uintptr_t vt = 0;
	++g_crashLogQuiet;
	__try {
		vt = Field<uintptr_t>(obj, 0);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		vt = 0;
	}
	--g_crashLogQuiet;
	return vt;
}

KnownKind &KnownAt(uintptr_t vt) { return g_knownKinds[(vt >> 2) * 0x9e3779b1u >> 26]; }

// The kind of an object when it has been asked for, or null: from any thread while no other asks for more.
const ObjectKind *KnownKindOf(const char *obj)
{
	const uintptr_t vt = VtableOf(obj);
	const KnownKind &known = KnownAt(vt);
	if (vt && known.vtable == vt) return &known.kind;
	const auto it = g_objectKinds.find(vt);
	return it != g_objectKinds.end() ? &it->second : nullptr;
}

ObjectKind KindOf(char *obj)
{
	const uintptr_t vt = VtableOf(obj);
	if (!vt) return ObjectKind();
	KnownKind &known = KnownAt(vt);
	if (known.vtable == vt) return known.kind;
	const auto it = g_objectKinds.find(vt);
	if (it != g_objectKinds.end()) {
		known = {vt, it->second};
		return it->second;
	}
	const int script = IsA(obj, addr::kScriptObjClassName), shot = IsA(obj, addr::kArrowShotClassName);
	ObjectKind k;
	k.script = script > 0;
	k.shot = shot > 0;
	k.update = VtableOf(reinterpret_cast<const char *>(vt) + kSlotUpdateVisual * sizeof(uintptr_t));
	k.ambient = VtableOf(reinterpret_cast<const char *>(vt) + kSlotCreateVisual * sizeof(uintptr_t)) == addr::kDecorObjCreateVisual;
	if (script >= 0 && shot >= 0) g_objectKinds.emplace(vt, k);
	return k;
}

bool AskClass(const char *cls, ClassKind &k)
{
	bool ok = true;
	++g_crashLogQuiet;
	__try {
		const IsKindOf_t is = reinterpret_cast<IsKindOf_t>(addr::kIsKindOfName);
		k.animal = is(const_cast<char *>(cls), nullptr, "Animal") != 0;
		k.military = is(const_cast<char *>(cls), nullptr, "Military") != 0;
		const auto isA = [&](const char *name) { return is(const_cast<char *>(cls), nullptr, name) != 0; };
		k.beast = isA("BaseAnimal");
		k.onMap = Field<int>(cls, kClassOnMap) != 0 && !isA("Crow") && !isA("Eagle");
		k.place = isA("BaseTownhall") ? kDotCity : isA("BaseVillage") ? kDotVillage : isA("Outpost") ? kDotFort : kDotPlace;
		k.army = (k.military && !isA("Sentry")) || isA("BaseMage") || isA("Wagon") || k.beast;
		k.waterSteps = is(const_cast<char *>(cls), nullptr, "Watersteps") != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

const ClassKind &ClassOf(const char *cls)
{
	const auto it = g_classKinds.find(cls);
	if (it != g_classKinds.end()) return it->second;
	ClassKind k;
	if (cls) AskClass(cls, k);
	return g_classKinds.emplace(cls, k).first->second;
}

struct Obj {
	char *ptr = nullptr;
	const char *cls = nullptr, *entity = nullptr;
	unsigned flags = 0;
	int wx = 0, wy = 0;
	int health = 0, maxHealth = 0, stamina = 0, sight = 0;
	bool script = false, shot = false, held = false, ambient = false;
	// A unit the strategic map left out; and one out of sight, of which only the line is drawn.
	bool offMap = false, onlyLine = false;
	uintptr_t update = 0;
	// Its owner shares its sight with the local player.
	bool shared = false;
	// An effect over another object, which hides with it: that object.
	const char *follows = nullptr;
	bool visual = false, visualHidden = false;
	// Near enough to the scene to be drawn; else only its sight is used.
	bool nearby = false;
	Frame frame;
	// With a visual: the frame the object's own fields give, and the direction its visual turns to (the check of the reading without one).
	bool checked = false, shiftDiffers = false, zDiffers = false;
	Frame own;
	int dirTo = 0;
	// Its selection ring: its colour (-1 none), its centre's offset, its sheet (null for a building: an ellipse of the radius).
	int ringColor = -1, ringX = 0, ringY = 0, ringRadius = 0, ringZ = kRingZ;
	const char *ringImage = nullptr;
	// Its health bar: its row from the position, its kind and half width, and the badge of what it carries.
	bool bar = false, badge = false;
	int barY = 0, barKind = 0, barHalf = 0;
	// The colour of the player a live unit is of (Context::ownerColors), kNobodyColor for nobody's, 0 for the rest.
	uint32_t ownerColor = 0;
};

// The classes met whose entity is not loaded yet, to load (WorldObjectsStep).
std::vector<char *> g_unresolved;

// The direction the object faces as its visual would take it (CVXMapObj::InitVisualAnimPhase 0053db00), when the game's table for that
// count of directions is built; else its current one (0).
int DirOf(int count, int dx, int dy)
{
	if (count <= 1 || count > 64) return 0;
	const char *table = reinterpret_cast<const char *>(addr::kDirTable);
	const bool built = (count & 3) ? Field<int>(table, kDirCircles + 4 * count) != 0 : Field<int>(table, (count >> 2) * 4) != 0;
	if (!built) return 0;
	const unsigned vector = static_cast<unsigned>(static_cast<uint16_t>(dx)) | (static_cast<unsigned>(static_cast<uint16_t>(-dy)) << 16);
	const unsigned dir = reinterpret_cast<VectorToDir_t>(addr::kVectorToDir)(const_cast<char *>(table), nullptr, static_cast<unsigned>(count), vector);
	return static_cast<int>((static_cast<unsigned>(count) / 2 + dir) % static_cast<unsigned>(count));
}

// The classes whose visual stands where the object is (CVXMapObj::MoveVisualTo 0053f210: CVXCatapultShot::UpdateVisual 004e4320 and
// CVXFeedback::SetPosition 00518350), not between the point its animation started at and that one.
bool StandsExact(uintptr_t update) { return update == addr::kCatapultShotUpdateVisual || update == addr::kFeedbackUpdateVisual; }

int Projected(char *map, int x, int y)
{
	unsigned pt[2] = {static_cast<unsigned>(x), static_cast<unsigned>(y)};
	return ((y * 0xb5) >> 8) - static_cast<int>(reinterpret_cast<Height_t>(addr::kGetHeightAt)(map, nullptr, pt));
}

// What the class of the object does to its visual besides (its UpdateVisual): the layers it moves, the frame it holds or that it hides it.
// Inside a __try of the caller.
void OwnShift(char *map, char *obj, uintptr_t update, int wx, int wy, Frame &f)
{
	const auto height = [&] { return ((wy * 0xb5) >> 8) - Projected(map, wx, wy); };
	const auto layers = [&](auto &&moves) {
		const int n = std::min(Field<int>(f.entity, kEntityLayers), kMaxLayers);
		for (int L = 0; L < n; L++) {
			if (moves(Field<int>(f.entity, kEntityLayer0 + static_cast<ptrdiff_t>(L) * kLayerSize + kLayerZ))) f.shifted |= 1u << L;
		}
	};
	const unsigned now = *Field<const unsigned *>(obj, kObjClock), at = Field<unsigned>(obj, kObjAnimAt);
	const int duration = Field<int>(obj, kObjDuration);
	const bool animated = Field<int>(obj, kObjAnim) >= 0 && at != 0xffffffffu && duration > 0;
	switch (update) {
	case addr::kGateUpdateVisual:
		f.shifted = 1u << kGateLeaf;
		f.shiftY = -Field<int>(obj, kGateUp);
		break;
	case addr::kArrowShotUpdateVisual:
		f.hidden = Field<int>(obj, kArrowDrawn) == 0;
		if (Field<int>(obj, kArrowAim) == -1 || !animated) break;
		f.shiftY = height() - static_cast<int>(now - at) * Field<int>(obj, kArrowAim) / duration;
		layers([](int z) { return std::abs(z) > kArrowHighZ; });
		break;
	case addr::kCatapultShotUpdateVisual: {
		const float t = Field<float>(obj, kShotTime);
		const float up = (Field<float>(obj, kShotCurve) * t + Field<float>(obj, kShotCurve + 4)) * t + Field<float>(obj, kShotCurve + 8);
		f.shifted = 1;
		f.shiftY = height() - static_cast<int>(up);
		break;
	}
	case addr::kFeedbackUpdateVisual:
		f.shifted = 0xffffffffu;
		f.shiftX = Field<int>(obj, kFeedbackShift);
		f.shiftY = Field<int>(obj, kFeedbackShift + 4);
		break;
	case addr::kFireSmokeUpdateVisual: {
		const char *of = Field<const char *>(obj, kSmokeOf);
		f.hidden = of && Field<const char *>(of, kSmokeMain) == obj && Field<int>(obj, kSmokeStrength) < 7;
		break;
	}
	case addr::kFlyingUnitUpdateVisual: {
		if (!(Field<unsigned>(obj, kUnitState) & kStateInAir)) break;
		int up = Field<int>(obj, kFlyFrom);
		if (animated && at <= now && now <= at + static_cast<unsigned>(duration)) up += (Field<int>(obj, kFlyTo) - up) * static_cast<int>(now - at) / duration;
		const int over = up - height();
		f.shiftY = std::min(-over, 0);
		f.aloft = over >= kAloftFrom;
		layers([](int z) { return z == kAloftZ[0] || z == kBirdZ; });
		break;
	}
	case addr::kCatapultUpdateVisual:
		if (!(Field<unsigned>(obj, kObjFlags) & kFlagFrozen)) break;
		f.state = 0;
		f.segment = Field<int>(obj, kCatapultFrame);
		break;
	case addr::kShipUpdateVisual:
		if (!Field<int>(obj, kShipBuilt)) break;
		f.state = Field<const char *>(f.entity, kEntityAnims + 4 * kShipAnim) ? kShipAnim : 0;
		f.segment = Field<int>(obj, kShipFrame);
		f.dir = Field<int>(obj, kShipDir);
		break;
	default:
		break;
	}
}

// The segment an animation is at `local` ms into it, its number of segments once it is over, and when that one started
// (CVXVisibleEntity::PlayAnimation 0062a0e0). Inside a __try of the caller.
int SegmentAt(const char *anim, unsigned local, unsigned &start)
{
	const int segments = Field<int>(anim, kAnimSegments);
	int seg = 0;
	start = 0;
	while (seg < kMaxSegments) {
		const unsigned d = Field<unsigned>(anim, kAnimSegmentTimes + 4 * static_cast<ptrdiff_t>(seg));
		if ((local < d + start && d != 0) || segments < seg) break;
		start += d;
		seg++;
	}
	return std::min(seg, segments);
}

// The frame of an ambient object (ObjectKind): its visual starts when the game's view comes to it and goes on without a rest
// (CVXVisibleDecorObj::OnAmbientTimer 00628b60). Here it is by the clock, each at its own point of it. Inside a __try of the caller.
void AmbientFrame(unsigned clock, int wx, int wy, Frame &f)
{
	const char *a = Field<const char *>(f.entity, kEntityAnims);
	const unsigned time = a ? Field<unsigned>(a, kAnimTime) : 0;
	if (!time) return;
	unsigned start = 0;
	const int seg = SegmentAt(a, (clock + (static_cast<unsigned>(wx) * 31 + static_cast<unsigned>(wy) * 17) % time) % time, start);
	if (seg >= Field<int>(a, kAnimSegments)) return;
	f.state = 0;
	f.segment = seg;
}

// The frame of an object from its own fields, as its visual would show it (CVXMapObj::PlayVisualAnimation 0053f4c0 and
// CVXVisibleEntity::PlayAnimation 0062a0e0 / AdvanceAnimation 00629580): the segment from the time into the animation, and the position
// between the two ends projected with their own heights, in whole pixels as the visual divides; an animation that does not move by pixels
// (+0x58 0) moves only when its segment changes. Inside a __try of the caller.
void OwnFrame(char *map, char *obj, uintptr_t update, const char *entity, int wx, int wy, Frame &f)
{
	f.entity = entity;
	const unsigned now = *Field<const unsigned *>(obj, kObjClock);
	const int state = Field<int>(obj, kObjState), anim = Field<int>(obj, kObjAnim), before = Field<int>(obj, kObjAnimBefore);
	const unsigned beforeAt = Field<unsigned>(obj, kObjBeforeAt), at = Field<unsigned>(obj, kObjAnimAt), duration = Field<unsigned>(obj, kObjDuration);
	// +0x58 is -1 without an animation before this one (CVXMapObj::RecalcAnimTimes 0053cf30).
	const bool hasBefore = beforeAt != 0xffffffffu;
	int playing = -1;
	unsigned start = 0, length = 0;
	if (hasBefore && now < beforeAt) {
		if (state < kStill) {
			playing = state;
			start = at;
			length = duration;
		}
	}
	else if (now < at) {
		if (hasBefore) {
			playing = before;
			start = beforeAt;
		}
	}
	else if (now <= at + duration) {
		playing = anim;
		start = at;
		length = duration;
	}
	else if (state < kStill) {
		playing = state;
		start = at;
		length = duration;
	}
	f.state = state >= kStill ? state : kStill;
	f.segment = 0;
	f.px = wx;
	f.py = Projected(map, wx, wy);
	// The time the position is taken at: now, or the start of the segment for an animation that moves by segments.
	unsigned posAt = now;
	bool moving = false;
	if (playing >= 0 && playing < kAnimCount) {
		const char *a = Field<const char *>(entity, kEntityAnims + 4 * static_cast<ptrdiff_t>(playing));
		if (a) {
			const unsigned total = Field<unsigned>(a, kAnimTime);
			if (!length) length = total;
			const int segments = Field<int>(a, kAnimSegments);
			const unsigned local = length ? static_cast<unsigned>(static_cast<uint64_t>(now - start) * total / length) : 0;
			unsigned sum = 0;
			const int seg = SegmentAt(a, local, sum);
			if (seg >= segments) {
				f.state = Field<int>(a, kAnimEnd) + kStill;
			}
			else {
				f.state = playing;
				f.segment = seg;
				moving = playing == anim && start == at;
				if (moving && !Field<int>(a, kAnimSmooth) && seg > 0 && total) posAt = start + static_cast<unsigned>(static_cast<uint64_t>(sum) * length / total);
			}
		}
	}
	if (moving && duration > 0 && !StandsExact(update)) {
		const int fx = Field<int>(obj, kObjFrom), fy = Field<int>(obj, kObjFrom + 4);
		const int tx = Field<int>(obj, kObjPos), ty = Field<int>(obj, kObjPos + 4);
		const int fpy = Projected(map, fx, fy), tpy = Projected(map, tx, ty);
		const int t = static_cast<int>(std::min(posAt - at, duration));
		f.px = fx + (tx - fx) * t / static_cast<int>(duration);
		f.py = fpy + (tpy - fpy) * t / static_cast<int>(duration);
	}
	f.dir = DirOf(Field<int>(entity, kEntityDirs), Field<int>(obj, kObjDir), Field<int>(obj, kObjDir + 4));
	OwnShift(map, obj, update, wx, wy, f);
}

// An effect (CVXFeedback: the trail and the blast of a shot, a spell's) plays, and is gone when it ends (maybe_Refresh 005182a0), only once
// it is animated, and the game animates it only when it gets a visual (SetPosition 00518350): one born far from its view would stand there
// still until the view comes near. It is started here as that SetPosition would. 1 started, 0 not needed, -1 on a fault.
int StartEffect(char *obj)
{
	int r = 0;
	++g_crashLogQuiet;
	__try {
		const char *cls = Field<const char *>(obj, kObjClass);
		const char *entity = cls && Field<int>(cls, kClassResolved) ? Field<const char *>(cls, kClassEntity) : nullptr;
		const bool placed = Field<int>(obj, kObjPos) != -1 || Field<int>(obj, kObjPos + 4) != -1;
		if (entity && placed && !Field<const char *>(obj, kObjVisual) && Field<int>(obj, kObjAnim) < 0 && Field<int>(obj, kObjState) >= kStill &&
			Field<const char *>(entity, kEntityAnims)) {
			reinterpret_cast<StartAnimation_t>(addr::kStartAnimation)(obj, nullptr, 0, -1, -1, -1, -1, 0, 0);
			r = 1;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		r = -1;
	}
	--g_crashLogQuiet;
	return r;
}

// Its health bar's place, when its class has one and the options show it (CVXScriptObj::UpdateVisual 005a8210). Inside a __try.
void ReadBar(const Context &c, Obj &o, bool shown, int row)
{
	o.barKind = Field<int>(o.cls, kClassBarKind);
	o.barHalf = Field<int>(o.cls, kClassBarHalf);
	// A visual has its row only while the game shows bars; it is always its class's.
	o.barY = shown ? row : Field<short>(o.cls, kClassBarY);
	o.bar = shown && c.barMode != 0 && o.barKind != 0 && o.health > 0 && o.maxHealth > 0;
	if (o.bar && c.barMode != 1) {
		const char *owner = Field<const char *>(o.ptr, kObjOwner);
		const int id = owner ? Field<int>(owner, layout::kPlayerId) : -1;
		const bool ally = id >= 0 && id < 17 && ((c.allies >> id) & 1);
		o.bar = ally ? c.barMode != 3 : c.barMode != 2;
	}
	if (o.bar) o.bar = HealthBarsShow(o.ptr);
}

// The colour of a player, 0 for nobody's. Inside a __try.
uint32_t ColorOfOwner(const Context &c, const char *owner)
{
	const int id = owner ? Field<int>(owner, layout::kPlayerId) : -1;
	return id >= 0 && id < layout::kPlayerCount ? c.ownerColors[id] : 0;
}

// The object's fields: 1, 0 when it is not drawn at all, -1 on a fault. Without a visual its frame is left for OwnLook, for those that the
// local player sees; `nearby` (projected, the relief taken as at most kMaxRelief) tells which may be drawn. One of the local player's that
// is not near is read for its sight alone. The frame of one with a visual is found from its own fields too with `check`.
int ReadObject(const Context &c, char *obj, const ObjectKind &kind, const float nearby[4], bool check, Obj &o)
{
	int r = 0;
	++g_crashLogQuiet;
	__try {
		o.ptr = obj;
		o.flags = Field<unsigned>(obj, kObjFlags);
		o.cls = Field<const char *>(obj, kObjClass);
		o.entity = o.cls && Field<int>(o.cls, kClassResolved) ? Field<const char *>(o.cls, kClassEntity) : nullptr;
		o.script = kind.script;
		o.shot = kind.shot;
		o.ambient = kind.ambient;
		o.update = kind.update;
		int wx = Field<int>(obj, kObjPos), wy = Field<int>(obj, kObjPos + 4);
		const char *vis = Field<const char *>(obj, kObjVisual);
		o.visual = vis && Field<uintptr_t>(vis, 0) == addr::kVisibleObjVtable;
		// What gives sight to the local player counts without a picture too: the watch points of the maps' scripts (WatchEye) have none.
		const bool eyes = o.script && (o.flags & c.viewerMask) && Field<int>(obj, kObjSight) > 0;
		if ((wx != -1 || wy != -1) && o.cls && (o.visual || o.entity || eyes)) {
			// The position between where it came from and where it goes (CVXMapObj::GetInterpolatedPosition 0053d830).
			if (Field<int>(obj, kObjState) < kStill && !StandsExact(kind.update)) {
				const unsigned now = *Field<const unsigned *>(obj, kObjClock), at = Field<unsigned>(obj, kObjAnimAt);
				const int duration = Field<int>(obj, kObjDuration);
				if (at <= now && now <= at + static_cast<unsigned>(duration) && duration > 0) {
					const int fx = Field<int>(obj, kObjFrom), fy = Field<int>(obj, kObjFrom + 4);
					const int t = static_cast<int>(now - at);
					wx = fx + (wx - fx) * t / duration;
					wy = fy + (wy - fy) * t / duration;
				}
			}
			o.wx = wx;
			o.wy = wy;
			if (kind.update == addr::kFeedbackUpdateVisual) {
				const unsigned handle = Field<uint16_t>(obj, kFeedbackFollows);
				if (handle != 0xffff) o.follows = reinterpret_cast<const char *const *>(addr::kHandleTable)[handle];
			}
			if (o.script) {
				const char *owner = Field<const char *>(obj, kObjOwner);
				o.health = Field<int>(obj, kObjHealth);
				o.maxHealth = Field<int>(obj, kObjMaxHealth);
				o.stamina = Field<int>(obj, kObjStamina);
				o.sight = Field<int>(obj, kObjSight);
				if (o.health > 0 && (o.flags & kFlagUnit)) {
					o.ownerColor = ColorOfOwner(c, Field<const char *>(obj, kObjOwner));
					if (!o.ownerColor) o.ownerColor = kNobodyColor;
				}
				o.held = (o.flags & kFlagUnit) && Field<uint16_t>(obj, kUnitHolder) != 0xffff;
				o.offMap = (o.flags & kFlagUnit) && (Field<unsigned>(obj, kUnitState) & kStateOffMap) != 0;
				o.shared = (o.flags & c.viewerMask) != 0 || (owner && (Field<unsigned>(owner, kPlayerDiplomacy + 4 * static_cast<ptrdiff_t>(c.viewer)) & kSharesSight));
			}
			const int flatY = (wy * 0xb5) >> 8;
			if (o.visual) {
				o.nearby = true;
				o.visualHidden = Field<int>(vis, kVisHidden) != 0;
				Frame &f = o.frame;
				f.entity = Field<const char *>(vis, kVisEntity);
				f.state = Field<int>(vis, kVisState);
				f.segment = Field<int>(vis, kVisSegment);
				f.dir = Field<int>(vis, kVisDir);
				f.px = Field<int>(vis, kVisPos);
				f.py = Field<int>(vis, kVisPos + 4);
				f.offsets = reinterpret_cast<const int *>(vis + kVisOffsets);
				f.zs = vis + kVisLayerZ;
				o.ringZ = EntryZ(vis + kVisRingZ);
				f.opacity = Field<int>(vis, kVisOpacity);
				f.tinted = Field<unsigned>(vis, kVisTinted);
				f.tint = Field<WorldTint>(vis, kVisTint);
				const bool shows = Field<const char *>(vis, kVisOwner) == obj;
				if (shows) {
					o.ringColor = Field<int>(vis, kVisRingColor);
					o.ringX = Field<int>(vis, kVisRingOffset);
					o.ringY = Field<int>(vis, kVisRingOffset + 4);
					o.ringImage = Field<const char *>(vis, kVisRingImage);
					o.ringRadius = Field<int>(o.cls, kClassRingRadius);
				}
				if (shows && o.script) {
					o.badge = Field<int>(vis, kVisBarBadge) != 0;
					ReadBar(c, o, Field<int>(vis, kVisBarShown) != 0, Field<short>(vis, kVisBarY));
				}
				if (check && o.entity && o.entity == f.entity) {
					o.checked = true;
					o.dirTo = Field<int>(vis, kVisDirTo);
					OwnFrame(c.map, obj, o.update, o.entity, wx, wy, o.own);
					const int layers = std::min(Field<int>(o.entity, kEntityLayers), kMaxLayers);
					for (int L = 0; L < layers; L++) {
						const bool own = ((o.own.shifted >> L) & 1) != 0;
						o.shiftDiffers = o.shiftDiffers || std::abs((own ? o.own.shiftX : 0) - f.offsets[2 * L]) > kShiftSlack ||
							std::abs((own ? o.own.shiftY : 0) - f.offsets[2 * L + 1]) > kShiftSlack;
						o.zDiffers = o.zDiffers || EntryZ(f.zs + kZEntrySize * L) != OwnZ(o.own, L);
					}
				}
				r = f.entity != nullptr ? 1 : 0;
			}
			else {
				o.frame.entity = o.entity;
				o.nearby = o.entity && wx >= nearby[0] && wx <= nearby[2] && flatY >= nearby[1] && flatY <= nearby[3] + kMaxRelief;
				const bool dot = c.everywhere && o.script && (o.flags & kFlagUnit) && o.health > 0 && !o.held && !o.offMap;
				if (eyes || dot) {
					o.frame.px = wx;
					o.frame.py = Projected(c.map, wx, wy);
				}
				r = o.nearby || eyes || dot ? 1 : 0;
			}
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		r = -1;
	}
	--g_crashLogQuiet;
	return r;
}

// How an object without a visual looks: its frame, and the tint, the ring and the health bar its visual would be given
// (CVXScriptObj::UpdateVisual 005a8210, CVXBuilding::UpdateVisual 004db2f0). False on a fault.
bool OwnLook(const Context &c, const ClassKind &kind, Obj &o)
{
	bool ok = true;
	++g_crashLogQuiet;
	__try {
		OwnFrame(c.map, o.ptr, o.update, o.entity, o.wx, o.wy, o.frame);
		if (o.ambient) AmbientFrame(c.clock, o.wx, o.wy, o.frame);
		if (o.update == addr::kFlyingUnitUpdateVisual) {
			o.ringY = o.frame.shiftY;
			if (o.frame.aloft) o.ringZ = kAloftRingZ;
		}
		if (o.ptr == c.placing) {
			o.ringColor = kPlacingColor;
			o.ringRadius = Field<int>(o.cls, kClassRingRadius);
		}
		if (o.script) {
			Frame &f = o.frame;
			const char *owner = Field<const char *>(o.ptr, kObjOwner);
			f.tint.params[0] = owner ? Field<int>(owner, layout::kPlayerId) + 1 : 0;
			f.tint.count = 1;
			// A soldier's greys shine with its level.
			if ((o.flags & kFlagUnit) && !(o.flags & kFlagHero) && kind.military && o.health > 0) {
				f.tint.kinds |= kEffectGreys << 8;
				f.tint.params[1] = Field<int>(o.ptr, kUnitLevel);
				f.tint.count = 2;
			}
			// What can hide is drawn half there while hidden.
			if (Field<int>(o.cls, kClassHides) && (o.flags & kFlagInvisible)) f.opacity = 50;
			if (o.flags & kFlagBuilding) {
				const int layers = std::min(Field<int>(o.entity, kEntityLayers), kMaxLayers);
				bool pad = false;
				for (int L = 0; L < layers; L++) {
					const char *l = o.entity + kEntityLayer0 + static_cast<ptrdiff_t>(L) * kLayerSize;
					const bool first = !pad && Field<int>(l, kLayerZ) == kPadZ;
					pad = pad || first;
					if (Field<uint8_t>(l, kLayerPlain) || first) f.tinted &= ~(1u << L);
				}
			}
			o.ringColor = reinterpret_cast<RingColour_t>((*reinterpret_cast<void ***>(o.ptr))[kSlotRingColour])(o.ptr);
			o.ringRadius = Field<int>(o.cls, kClassRingRadius);
			void *rings = *reinterpret_cast<void **>(addr::kSelectionImages);
			if (o.ringColor != -1 && !(o.flags & kFlagBuilding) && rings && Field<char *>(rings, 8) > Field<char *>(rings, 4))
				o.ringImage = reinterpret_cast<ImageForSize_t>(addr::kSelectionImageForSize)(rings, nullptr, o.ringRadius, 0);
			ReadBar(c, o, true, Field<short>(o.cls, kClassBarY));
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

// 1 explored, 0 not, -1 on a fault.
int Explored(const Context &c, int x, int y)
{
	if (!c.explored) return 1;
	__try {
		unsigned pt[2] = {static_cast<unsigned>(std::clamp(x, c.world[0], c.world[2])), static_cast<unsigned>(std::clamp(y, c.world[1], c.world[3]))};
		return reinterpret_cast<IsExplored_t>(addr::kIsExplored)(c.exploration, nullptr, pt, c.viewer) ? 1 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return -1;
	}
}

// The local player's eyes in buckets of 512 units.
struct Eyes {
	int cols = 0, rows = 0, reach = 0;
	std::vector<int> first, next;
	std::vector<const Obj *> who;

	void Build(const std::vector<const Obj *> &viewers, const int world[4])
	{
		cols = (world[2] >> 9) + 1;
		rows = (world[3] >> 9) + 1;
		first.assign(static_cast<size_t>(cols) * rows, -1);
		next.assign(viewers.size(), -1);
		who = viewers;
		int most = 0;
		for (size_t i = 0; i < viewers.size(); i++) {
			const Obj *v = viewers[i];
			const int b = std::clamp(v->wy >> 9, 0, rows - 1) * cols + std::clamp(v->wx >> 9, 0, cols - 1);
			next[i] = first[b];
			first[b] = static_cast<int>(i);
			most = std::max(most, v->sight);
		}
		reach = (most + 511) >> 9;
	}

	// The fog's rule (CVXFog::ApplyVisionCircles 006056d0): in sight within sight - 16 of a viewer.
	bool See(int x, int y) const
	{
		if (first.empty()) return false;
		const int bx = x >> 9, by = y >> 9;
		for (int j = std::max(0, by - reach); j <= std::min(rows - 1, by + reach); j++) {
			for (int i = std::max(0, bx - reach); i <= std::min(cols - 1, bx + reach); i++) {
				for (int k = first[static_cast<size_t>(j) * cols + i]; k >= 0; k = next[k]) {
					const Obj *v = who[k];
					const int r = v->sight - 16;
					const int64_t dx = x - v->wx, dy = y - v->wy;
					if (r > 0 && dx * dx + dy * dy <= static_cast<int64_t>(r) * r) return true;
				}
			}
		}
		return false;
	}
};

// ---- The decor ----------------------------------------------------------------------------------------------------------------------

// A layer of a decor: its sort key, where it stands (projected) and its kind (its entity in g_decorEntities) and layer.
struct DecorItem {
	uint64_t key = 0;
	int px = 0, py = 0;
	uint8_t kind = 0, layer = 0;
	// The ms it rests between two turns of its animation, and the point of them it is at from the start.
	uint16_t rest = 0, seed = 0;
};
static_assert(sizeof(DecorItem) == 24, "a map has hundreds of thousands of them");

struct DecorBuild {
	void *map = nullptr;
	int cols = 0, rows = 0, next = 0;
	std::vector<DecorItem> items;
	uint32_t hash = 0;
	bool done = false;
	DWORD checkedAt = 0, startedAt = 0;
	int64_t ticks = 0;
};
DecorBuild g_decorBuild;
// The decor in the game's order, and where each z starts in it.
struct DecorList {
	std::vector<DecorItem> items;
	std::vector<size_t> groups;
};
std::shared_ptr<const DecorList> g_decor;
std::vector<std::pair<size_t, size_t>> g_decorRanges;

// The decor grid's place and size; false on a fault or without one.
bool DecorGrid(char *map, const uint32_t *&data, int &stride, int world[4])
{
	__try {
		data = Field<const uint32_t *>(map, kMapDecor);
		stride = Field<int>(map, kMapDecorStride);
		memcpy(world, map + kMapBounds, 4 * sizeof(int));
		return data && stride > 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// A hash of the grid's values, to see it change (a tree felled by a script, the editor).
bool DecorHash(const uint32_t *data, int stride, int rows, uint32_t &hash)
{
	__try {
		uint32_t h = 2166136261u;
		const size_t n = static_cast<size_t>(stride) * rows;
		for (size_t i = 0; i < n; i++) h = (h ^ data[i]) * 16777619u;
		hash = h;
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The layers of the decor of row `r` (squares of 64 units), as CVXVisibleDecorObj's ctor 00628ca0 places them: the square, its sub-square
// of 4 units (16 a side) and the relief. Into `out` (at most `room`); -1 on a fault.
int DecorRow(char *map, const uint32_t *data, int stride, int cols, int r, DecorItem *out, int room)
{
	__try {
		int n = 0;
		void *const *kinds = reinterpret_cast<void *const *>(addr::kDecorEntities);
		for (int c = 0; c < cols && n < room; c++) {
			const unsigned v = (data[static_cast<size_t>(r) * stride + (c >> 1)] >> ((c & 1) * 16)) & 0xffff;
			if (!v) continue;
			const char *entity = static_cast<const char *>(kinds[v & 0xff]);
			if (!entity) continue;
			const unsigned sub = v >> 8;
			unsigned pt[2] = {static_cast<unsigned>(c * 64 + (sub & 15) * 4), static_cast<unsigned>(r * 64 + (sub >> 4) * 4)};
			const int h = static_cast<int>(reinterpret_cast<Height_t>(addr::kGetHeightAt)(map, nullptr, pt));
			const int px = static_cast<int>(pt[0]), py = ((static_cast<int>(pt[1]) * 0xb5) >> 8) - h;
			const int layers = std::min(Field<int>(entity, kEntityLayers), kMaxLayers);
			const int rest = reinterpret_cast<const int *>(addr::kDecorRests)[(v & 0xff) * 64 + (((sub >> 4) * 32 + (sub & 15) * 4) & 0x3f)];
			for (int L = 0; L < layers && n < room; L++) {
				const char *l = entity + kEntityLayer0 + static_cast<ptrdiff_t>(L) * kLayerSize;
				DecorItem &d = out[n++];
				d.key = SortKey(Field<int>(l, kLayerZ), px + Field<int>(l, kLayerSort), py + Field<int>(l, kLayerSort + 4));
				d.px = px;
				d.py = py;
				d.kind = static_cast<uint8_t>(v & 0xff);
				d.layer = static_cast<uint8_t>(L);
				d.rest = static_cast<uint16_t>(std::clamp(rest, 0, 0xffff));
				d.seed = static_cast<uint16_t>((pt[0] * 0x9e3779b1u ^ pt[1] * 0x85ebca6bu) >> 16);
			}
		}
		return n;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return -1;
	}
}

void StartDecor(void *map, int cols, int rows)
{
	g_decorBuild = DecorBuild();
	g_decorBuild.map = map;
	g_decorBuild.cols = cols;
	g_decorBuild.rows = rows;
	g_decorBuild.startedAt = GetTickCount();
}

// ---- The pictures -------------------------------------------------------------------------------------------------------------------

// The entities whose sheets were asked for, and the sheets.
std::unordered_set<const char *> g_entities, g_sheets;
// Those asked for again before the rest, as an object is drawn with them now.
std::unordered_set<const char *> g_sheetsFirst;
std::vector<WorldSpriteKey> g_keys;

// The sheets of an entity (at most kImageCount), through their proxies. Guarded.
int SheetsOf(const char *entity, const char **out)
{
	int n = 0;
	++g_crashLogQuiet;
	__try {
		for (int i = 0; i < kImageCount; i++) {
			const char *image = Field<const char *>(entity, kEntityImages + 4 * static_cast<ptrdiff_t>(i));
			for (int depth = 0; depth < 3 && image; depth++) {
				const uintptr_t vt = Field<uintptr_t>(image, 0);
				if (vt == addr::kRleImageVtable) {
					out[n++] = image;
					break;
				}
				if (vt != addr::kPingPongImageVtable && vt != addr::kReverseImageVtable) break;
				image = Field<const char *>(image, kProxyImage);
			}
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
	}
	--g_crashLogQuiet;
	return n;
}

// How many cells a sheet has; 0 when it is not one that is drawn.
int CellsOf(const char *sheet)
{
	int n = 0;
	++g_crashLogQuiet;
	__try {
		const int cols = Field<int>(sheet, kImageCols), rows = Field<int>(sheet, kImageRows), mode = Field<int>(sheet, kImageMode);
		if (cols > 0 && rows > 0 && cols <= 4096 && rows <= 4096 && mode >= 0 && mode <= kModeLast && mode != kModeNotDrawn) n = cols * rows;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		n = 0;
	}
	--g_crashLogQuiet;
	return n <= 65536 ? n : 0;
}

// The sheet's cells into `out` (room for `n`); how many were read.
int KeysOf(const char *sheet, int n, WorldSpriteKey *out)
{
	int got = 0;
	++g_crashLogQuiet;
	__try {
		const char *cells = Field<const char *>(sheet, kImageCells);
		for (int i = 0; cells && i < n; i++) {
			const void *rle = Field<const void *>(cells + static_cast<ptrdiff_t>(i) * kImageCellSize, 0);
			if (!rle) continue;
			out[got].rle = rle;
			out[got].data = Field<const void *>(rle, kRleData);
			got++;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
	}
	--g_crashLogQuiet;
	return got;
}

void AskSheet(const char *sheet, bool first)
{
	const int n = CellsOf(sheet);
	if (!n) return;
	g_keys.resize(static_cast<size_t>(n));
	g_keys.resize(static_cast<size_t>(KeysOf(sheet, n, g_keys.data())));
	WorldSpritesPreload(g_keys, first);
}

// Every picture of an entity is loaded from the first time one of its objects is met, whatever it does now.
void AskEntity(const char *entity)
{
	if (!entity || !g_entities.insert(entity).second) return;
	const char *sheets[kImageCount];
	const int n = SheetsOf(entity, sheets);
	for (int i = 0; i < n; i++) {
		if (g_sheets.insert(sheets[i]).second) AskSheet(sheets[i], false);
	}
}

// The layer as an instance, with (x, y) the cell's top left: 1 placed (w 0: it shows nothing), 0 its picture is not on the card yet (with
// `want` it is asked for, and the rest of its sheet with it), -1 it is never drawn.
int PlaceLayer(const Layer &l, int x, int y, bool want, WorldSprite &s)
{
	WorldAtlasCell cell;
	const int r = WorldSpritesCell(l.cell.key, want, cell);
	if (r <= 0) {
		if (r == 0 && want && l.cell.sheet && g_sheetsFirst.insert(l.cell.sheet).second) {
			g_sheets.insert(l.cell.sheet);
			AskSheet(l.cell.sheet, true);
		}
		return r;
	}
	s.x = static_cast<float>(x + cell.dx);
	s.y = static_cast<float>(y + cell.dy);
	s.w = static_cast<float>(cell.w);
	s.h = static_cast<float>(cell.h);
	s.cellX = cell.x;
	s.cellY = cell.y;
	s.page = cell.page;
	s.palette = 0;
	s.texels = cell.texels;
	s.clear = cell.clear;
	s.color = 0xff000000u;
	s.alpha = static_cast<float>(std::clamp(l.alpha, 0, 100)) / 100.0f;
	if (cell.texels == kWorldTexelsMask || l.cell.mode == kModeShadow) {
		s.kind = kSpriteShadow;
		s.alpha = 1;
	}
	else if (cell.texels == kWorldTexelsRgb) {
		s.kind = l.cell.mode != kModeClouds ? kSpriteRgb : (l.clouds & 0x80) ? kSpriteDarken : kSpriteLighten;
		if (l.cell.mode == kModeClouds) s.alpha = static_cast<float>(std::min(l.clouds & 0x7f, 100)) / 100.0f;
	}
	else if (l.cell.mode == kModeAlpha) {
		s.kind = kSpriteAlpha;
	}
	else {
		const int row = WorldSpritesPalette(l.cell.palette, l.tint, l.cell.mode == kModeShades);
		if (row < 0) return row == kWorldPaletteUnreadable ? -1 : 0;
		s.kind = kSpriteIndexed;
		s.palette = static_cast<uint16_t>(row);
	}
	return 1;
}

// The pictures of each decor kind's layers, relative to where the decor stands, as its visual starts them
// (maybe_CVXVisibleDecorObj::Start 00628a10: still state 0, direction 0).
struct DecorLook {
	bool there = false;
	WorldSprite sprite;
};
DecorLook g_decorLooks[256][kMaxLayers];
uint64_t g_decorLooked[256] = {};

// The animation of a kind of decor: how long it takes, when each of its segments ends and the pictures of those asked for.
struct DecorMove {
	bool read = false;
	unsigned time = 0;
	std::vector<unsigned> ends;
	struct Segment {
		uint64_t looked = 0;
		bool whole = false;
		std::vector<DecorLook> looks;
	};
	std::vector<Segment> segments;
};
DecorMove g_decorMoves[256];
// The game moves at most twelve decors of its view at once (CVXVisibleDecorObj::OnAmbientTimer 00628b60). Here each has its own turn by the
// clock, wherever the camera is, and stands still this many times as long as it moves besides its own rest: some two in nine move.
const unsigned kDecorStill = 3;

// ---- The scene ----------------------------------------------------------------------------------------------------------------------

struct Report {
	int captures = 0, faults = 0;
	// Of all the ticks, those of reading the objects and of finding their pictures; the rest are of the order and the decor.
	int64_t ticks = 0, worst = 0, reading = 0, placing = 0;
	size_t objects = 0, drawn = 0, sprites = 0, decor = 0, kept = 0, missing = 0, decorMissing = 0;
	int checked = 0, stateOff = 0, segmentOff = 0, dirOff = 0, posOff = 0, shiftOff = 0, zOff = 0, effectsStarted = 0;
	// Of the units with a visual, what the game's fog says against what Visible says: hidden by the game and shown here, and the reverse.
	int fogChecked = 0, fogShown = 0, fogHidden = 0;
	DWORD since = 0;
};
Report g_report;
// How many mismatches of each UpdateVisual were said in full, and counted since the last report.
struct Mismatches {
	int said = 0, counted = 0;
};
std::unordered_map<uintptr_t, Mismatches> g_mismatches;
uint64_t g_serial = 0;
std::vector<char *> g_walk;
// The objects walked are gone through in parts, at once in several threads: the game's is this one, stopped, and the rest only read.
const int kObjectsAPart = 256, kHelpers = 3;
// Never let go: when the game closes its threads are gone before the mod is.
Workers &g_workers = *new Workers(kHelpers);
// What an object looks like now: nothing to draw, its layers (in its part's list), a fault, or that it is left for the game's thread, which
// alone asks the game for what is not known yet.
enum class Look { kNothing, kDrawn, kFault, kLater };
struct Looked {
	Look look = Look::kNothing;
	int part = 0, first = 0, layers = 0;
};
struct Part {
	std::vector<Obj> objs;
	std::vector<char *> later;
	std::vector<Layer> layers;
	int faults = 0;
};
std::vector<Part> g_parts;
// Those read, in the order walked.
std::vector<Obj *> g_objs;
std::vector<Looked> g_looked;
std::vector<const Obj *> g_viewers;
std::vector<WorldSprite> g_items;
std::vector<std::pair<uint64_t, uint32_t>> g_order;
Eyes g_eyes;

// The layers of an object the last time all of them were on the card, from its position: drawn while one of its new ones is not there
// yet, so an object is never drawn in part nor left out.
struct Stored {
	std::vector<Layer> layers;
	uint64_t seen = 0;
	// Where it was then, its health bar's row from there, and the way to where it was a scene before.
	int px = 0, py = 0, barY = 0;
	int16_t backX = 0, backY = 0;
};
std::unordered_map<const char *, Stored> g_stored;

// An object further than this from where it was a scene before did not walk there: it is drawn at its new place at once.
const int kMostMove = 200;
// CVXGame: the match's clock, in ticks.
const ptrdiff_t kGameTick = 0x1258;

bool Touches(const WorldSprite &s, const float view[4])
{
	return s.w > 0 && s.x < view[2] && s.x + s.w > view[0] && s.y < view[3] && s.y + s.h > view[1];
}

// The pictures of the layers of a kind of decor in a frame, into `looks` (kMaxLayers of them): false while one is not on the card yet.
bool LookDecorFrame(const Context &c, const Frame &f, DecorLook *looks)
{
	Layer layers[kMaxLayers];
	const int n = ResolveLayers(f, c, layers);
	bool whole = true;
	for (int i = 0; i < n; i++) {
		DecorLook &look = looks[layers[i].index];
		look.sprite = WorldSprite();
		const int r = PlaceLayer(layers[i], layers[i].x, layers[i].y, true, look.sprite);
		look.there = r > 0;
		if (r == 0) whole = false;
	}
	return whole;
}

void KeepDecorMove(DecorMove &m, const unsigned *ends, int n, unsigned time)
{
	m.read = true;
	m.time = n > 0 ? time : 0;
	m.ends.assign(ends, ends + n);
	m.segments.assign(static_cast<size_t>(n), DecorMove::Segment());
}

// The animation of a kind of decor, read once a match; without one its time is 0.
void ReadDecorMove(const char *entity, DecorMove &m)
{
	unsigned ends[kMaxSegments] = {};
	unsigned time = 0;
	int n = 0;
	++g_crashLogQuiet;
	__try {
		const char *a = Field<const char *>(entity, kEntityAnims);
		if (a) {
			time = Field<unsigned>(a, kAnimTime);
			n = std::clamp(Field<int>(a, kAnimSegments), 0, kMaxSegments);
			for (int i = 0; i < n; i++) ends[i] = (i ? ends[i - 1] : 0) + Field<unsigned>(a, kAnimSegmentTimes + 4 * static_cast<ptrdiff_t>(i));
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		time = 0;
	}
	--g_crashLogQuiet;
	KeepDecorMove(m, ends, n, time);
}

// What a decor shows now: its layers in the segment its animation is at, or still.
const DecorLook *DecorNow(const Context &c, const DecorItem &d, uint64_t serial)
{
	const DecorLook *still = g_decorLooks[d.kind];
	DecorMove &m = g_decorMoves[d.kind];
	const char *entity = static_cast<const char *>(reinterpret_cast<void *const *>(addr::kDecorEntities)[d.kind]);
	if (!entity) return still;
	if (!m.read) ReadDecorMove(entity, m);
	if (!m.time) return still;
	const unsigned turn = m.time * (1 + kDecorStill) + d.rest;
	const unsigned at = (c.clock % turn + static_cast<unsigned>(static_cast<uint64_t>(d.seed) * turn >> 16)) % turn;
	if (at >= m.time) return still;
	const size_t seg = static_cast<size_t>(std::upper_bound(m.ends.begin(), m.ends.end(), at) - m.ends.begin());
	if (seg >= m.segments.size()) return still;
	DecorMove::Segment &s = m.segments[seg];
	if (s.looked != serial) {
		s.looked = serial;
		s.looks.assign(kMaxLayers, DecorLook());
		Frame f;
		f.entity = entity;
		f.state = 0;
		f.segment = static_cast<int>(seg);
		s.whole = LookDecorFrame(c, f, s.looks.data());
	}
	return s.whole ? s.looks.data() : still;
}

void LookDecor(const Context &c, int kind, uint64_t serial)
{
	if (g_decorLooked[kind] == serial) return;
	g_decorLooked[kind] = serial;
	for (DecorLook &l : g_decorLooks[kind]) l.there = false;
	const char *entity = static_cast<const char *>(reinterpret_cast<void *const *>(addr::kDecorEntities)[kind]);
	if (!entity) return;
	Frame f;
	f.entity = entity;
	// A decor is drawn whole or not at all.
	if (!LookDecorFrame(c, f, g_decorLooks[kind])) {
		g_report.decorMissing++;
		for (DecorLook &l : g_decorLooks[kind]) l.there = false;
	}
}

// Whether the local player would see an object, as the game hides the visuals (CVXFog::ApplyToVisibleObj 00605ff0 and
// IsObjectHiddenByFog 00605e10): never the listeners of the map's scripts nor what hides from it; a unit while the fog hides units only in
// sight (or of an owner that shares its own), an animal also wherever explored; shots and the steps in the water in sight; the rest
// always (what is not explored is black over it).
bool Visible(const Context &c, const ClassKind &kind, const Obj &o)
{
	if (o.flags & kFlagScripted) return false;
	if ((o.flags & kFlagInvisible) && !o.shared && !(o.flags & c.viewerMask)) return false;
	if (!c.vision) return true;
	if (o.flags & kFlagUnit) return o.shared || (kind.animal && Quietly([&] { return Explored(c, o.wx, o.wy); }) > 0) || g_eyes.See(o.wx, o.wy);
	if (o.shot || kind.waterSteps) return g_eyes.See(o.wx, o.wy);
	// As CVXFeedback::OnTimer 005181b0 hides it with the visual of what it is over.
	if (o.follows) {
		const auto it = std::find_if(g_objs.begin(), g_objs.end(), [&](const Obj *x) { return x->ptr == o.follows; });
		if (it == g_objs.end() || (*it)->held || (*it)->follows) return false;
		return !(*it)->visualHidden && Visible(c, ClassOf((*it)->cls), **it);
	}
	return true;
}

// Whether the line of a unit shows from afar where it is in sight: not that of the wild beasts the strategic map left out.
bool HasLine(const ClassKind &kind, const Obj &o)
{
	return o.ownerColor && kind.army && (o.ownerColor != kNobodyColor || !kind.beast || (kind.onMap && !o.offMap));
}

// The wild beasts show from afar wherever the local player has explored, as they did on the strategic map: they are what is hunted.
bool LineOutOfSight(const Context &c, const ClassKind &kind, const Obj &o)
{
	if (o.ownerColor != kNobodyColor || !kind.beast || !HasLine(kind, o) || (o.flags & (kFlagScripted | kFlagInvisible))) return false;
	return Quietly([&] { return Explored(c, o.wx, o.wy); }) > 0;
}

void Check(const Obj &o)
{
	g_report.checked++;
	const bool state = o.own.state == o.frame.state, segment = o.own.segment == o.frame.segment, dir = o.own.dir == o.dirTo;
	const bool pos = std::abs(o.own.px - o.frame.px) <= 2 && std::abs(o.own.py - o.frame.py) <= 2;
	if (!state) g_report.stateOff++;
	if (!segment) g_report.segmentOff++;
	if (!dir) g_report.dirOff++;
	if (!pos) g_report.posOff++;
	if (o.shiftDiffers) g_report.shiftOff++;
	if (o.zDiffers) g_report.zOff++;
	if (state && segment && dir && pos && !o.shiftDiffers && !o.zDiffers) return;
	Mismatches &m = g_mismatches[o.update];
	m.counted++;
	if (m.said >= 3) return;
	m.said++;
	LogD("game", "far view: an object read without its visual differs: state %d/%d, segment %d/%d, direction %d/%d, at %d,%d/%d,%d (own/visual), its "
		"layers moved by %d,%d%s%s (UpdateVisual %08x)",
		o.own.state, o.frame.state, o.own.segment, o.frame.segment, o.own.dir, o.dirTo, o.own.px, o.own.py, o.frame.px, o.frame.py,
		o.own.shiftX, o.own.shiftY, o.shiftDiffers ? ", unlike the visual's" : "", o.zDiffers ? ", at another z" : "", static_cast<unsigned>(o.update));
}

void Note(int64_t ticks, const WorldScene &scene)
{
	Report &r = g_report;
	const DWORD now = GetTickCount();
	if (!r.since) r.since = now;
	r.captures++;
	r.ticks += ticks;
	r.worst = std::max(r.worst, ticks);
	r.objects += g_walk.size();
	r.sprites += scene.sprites.size();
	if (now - r.since < kReportEveryMs) return;
	const WorldSpritesStats s = WorldSpritesTakeStats();
	const int n = std::max(1, r.captures);
	LogD("game",
		"far view: %d scenes in %.1f s, %.3f ms on average (%.3f the objects, %.3f their pictures) and %.3f ms at most to read each; %zu objects walked, %zu drawn, %zu decor and %zu "
		"instances a scene on average; in all of them %zu objects missing a picture, %zu drawn with their last ones, %zu kinds of decor missing; %d faults",
		r.captures, (now - r.since) / 1000.0, Ms(r.ticks) / n, Ms(r.reading) / n, Ms(r.placing) / n, Ms(r.worst), r.objects / n, r.drawn / n, r.decor / n, r.sprites / n, r.missing, r.kept,
		r.decorMissing, r.faults);
	LogD("game",
		"far view: pictures: %d asked for (%.1f ms copying them), %d loaded, %d not drawable, %d without room, %d pages emptied; %zu to load ahead, %zu KB "
		"on their way; %d known in %d pages, %d palettes, %zu entities",
		s.asked, Ms(s.copyTicks), s.loaded, s.unsupported, s.noRoom, s.pagesFreed, s.toPreload, s.waitingBytes >> 10, s.cells, s.pages, s.palettes,
		g_entities.size());
	if (r.checked) {
		LogD("game", "far view: %d objects with a visual read both ways: state off in %d, segment in %d, direction in %d, position in %d, layers "
			"moved in %d, z in %d", r.checked, r.stateOff, r.segmentOff, r.dirOff, r.posOff, r.shiftOff, r.zOff);
		for (auto &m : g_mismatches) {
			if (m.second.counted) LogD("game", "far view: %d of them with UpdateVisual %08x", m.second.counted, static_cast<unsigned>(m.first));
			m.second.counted = 0;
		}
	}
	if (r.fogChecked) {
		LogD("game", "far view: %d units with a visual seen through the fog both ways: hidden by the game and not here %d, the reverse %d", r.fogChecked,
			r.fogShown, r.fogHidden);
	}
	if (r.effectsStarted) LogD("game", "far view: %d effects started far from the game's view", r.effectsStarted);
	r = Report();
	r.since = now;
}

// ---- The marks of an object ---------------------------------------------------------------------------------------------------------

// A ring's sheet: the cell it shows and the middle of its bounds (CVXVisibleObj::Draw 0062b5b0 puts that over the object). False on a fault.
bool RingCell(const char *image, Layer &l, int &cx, int &cy)
{
	bool ok = false;
	++g_crashLogQuiet;
	__try {
		ok = CellOf(image, Field<int>(image, kImageCol), Field<int>(image, kImageRow), l.cell);
		cx = (Field<int>(image, kImageBounds) + Field<int>(image, kImageBounds + 8)) / 2;
		cy = (Field<int>(image, kImageBounds + 4) + Field<int>(image, kImageBounds + 12)) / 2;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

// The selection ring: its sheet in its colour, or the iso circle of the class's radius.
bool PlaceRing(const Obj &o, WorldSprite &s)
{
	const uint32_t color = Rgba(static_cast<unsigned>(o.ringColor) & 0x7fff);
	const int x = o.frame.px + o.ringX, y = o.frame.py + o.ringY;
	if (o.ringImage) {
		Layer l;
		int cx = 0, cy = 0;
		if (RingCell(o.ringImage, l, cx, cy) && PlaceLayer(l, x - cx + l.cell.x0, y - cy + l.cell.y0, true, s) > 0) {
			s.color = color;
			return true;
		}
	}
	if (o.ringRadius <= 0) return false;
	const float rx = static_cast<float>(o.ringRadius), ry = rx * 181.0f / 256.0f;
	s = WorldSprite();
	s.kind = kSpriteRing;
	s.x = static_cast<float>(x) - rx;
	s.y = static_cast<float>(y) - ry;
	s.w = 2 * rx;
	s.h = 2 * ry;
	s.color = color;
	return true;
}

// A bar's parts, pixel by pixel as DrawVisibleObjHealthBar 0062ac80 draws them: white ends, black, the health in green, yellow under a half
// or red under a quarter, and under it a notch of two rows for each point of stamina. `add` takes each one, in order.
template <class F> void DrawBar(const Obj &o, F &&add)
{
	const int x = o.frame.px, y = o.frame.py + o.barY;
	int l = x - 17, r = x + 16;
	if (o.barKind == 1) {
		l = x - o.barHalf;
		r = x - 1 + o.barHalf;
	}
	else if (o.barKind == 3) {
		l = x - 31;
		r = x + 30;
	}
	const auto fill = [&](int x0, int y0, int x1, int y1, uint32_t color) {
		if (x1 < x0 || y1 < y0) return;
		WorldSprite s;
		s.x = static_cast<float>(x0);
		s.y = static_cast<float>(y0);
		s.w = static_cast<float>(x1 - x0 + 1);
		s.h = static_cast<float>(y1 - y0 + 1);
		s.color = color;
		add(s);
	};
	const uint32_t white = 0xffffffffu, black = 0xff000000u;
	const bool badge = o.badge && o.barKind != 1;
	const int bottom = badge ? y + 4 : y + 1;
	fill(l, y, l, y + 1, white);
	fill(l + 1, y, r - 1, y + 1, black);
	fill(l + 2, y + 2, r - 2, y + 2, black);
	fill(r, y, r, bottom, white);
	if (badge) {
		fill(r - 1, y, r - 1, bottom, black);
		fill(r + 1, y, r + 1, bottom, black);
		const uint16_t *pixels = reinterpret_cast<const uint16_t *>(addr::kBarBadgePixels);
		for (int i = 0; i < kBadgeSide * kBadgeSide; i++) {
			const int bx = r + 2 + i % kBadgeSide, by = y + i / kBadgeSide;
			if (pixels[i]) fill(bx, by, bx, by, Rgba(pixels[i] & 0x7fff));
		}
	}
	const int health = std::min(o.health, o.maxHealth);
	const int end = static_cast<int>(static_cast<int64_t>(r - l - 4) * health / o.maxHealth) + 2 + l;
	const uint32_t color = health * 4 < o.maxHealth ? Rgba(0x7c00) : health * 2 < o.maxHealth ? Rgba(0x7fe0) : Rgba(0x03e0);
	fill(l + 2, y, end >= r - 2 ? r - 2 : end - 1, y + 1, color);
	if (o.barKind != 1 && o.stamina > 0) {
		WorldSprite s;
		s.kind = kSpriteNotches;
		s.x = static_cast<float>(l + 2);
		s.y = static_cast<float>(y + 3);
		s.w = static_cast<float>(3 * std::min(o.stamina, 1000));
		s.h = 2;
		add(s);
	}
}
}

namespace {
// 1 loaded, 0 still without an entity, -1 on a fault.
int Resolve(char *cls)
{
	__try {
		if (Field<int>(cls, kClassResolved)) return 1;
		reinterpret_cast<GetEntity_t>(addr::kScriptClassGetEntity)(cls);
		return Field<const char *>(cls, kClassEntity) ? 1 : 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return -1;
	}
}

// The entities of the classes met that the game has not loaded yet, as it would load each one the first time one of its objects shows
// near its view: what is far from the game's view is drawn with them too.
void ResolveClasses()
{
	if (g_unresolved.empty()) return;
	std::sort(g_unresolved.begin(), g_unresolved.end());
	g_unresolved.erase(std::unique(g_unresolved.begin(), g_unresolved.end()), g_unresolved.end());
	static int loaded = 0, empty = 0, faults = 0;
	static DWORD saidAt = 0;
	const int64_t t0 = Now();
	size_t i = 0;
	for (; i < g_unresolved.size() && (i == 0 || Ms(Now() - t0) < kResolveBudgetMs); i++) {
		const int r = Resolve(g_unresolved[i]);
		if (r > 0) loaded++;
		else if (r == 0) empty++;
		else faults++;
	}
	g_unresolved.erase(g_unresolved.begin(), g_unresolved.begin() + static_cast<ptrdiff_t>(i));
	if (GetTickCount() - saidAt >= kReportEveryMs) {
		saidAt = GetTickCount();
		LogD("game", "far view: entities loaded for %d classes far from the game's view (%d without one, %d faults), %zu waiting", loaded, empty, faults,
			g_unresolved.size());
		loaded = empty = faults = 0;
	}
}

// The object's class, and its entity when the game has it (1), or not yet (0); -1 on a fault.
int EntityOf(char *obj, char *&cls, const char *&entity)
{
	int r = 0;
	++g_crashLogQuiet;
	__try {
		cls = Field<char *>(obj, kObjClass);
		if (cls && Field<int>(cls, kClassResolved)) {
			entity = Field<const char *>(cls, kClassEntity);
			r = 1;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		r = -1;
	}
	--g_crashLogQuiet;
	return r;
}

// The entities of every object of the map, wherever it is, whether or not it is seen: their pictures are loaded ahead.
void MeetEntities()
{
	static DWORD metAt = 0;
	static std::vector<char *> walk;
	if (GetTickCount() - metAt < kMeetEveryMs) return;
	metAt = GetTickCount();
	char *game = *reinterpret_cast<char **>(addr::kGame), *map = *reinterpret_cast<char **>(addr::kMap);
	Context c;
	if (!game || !map || !Quietly([&] { return ReadContext(game, map, c); })) return;
	walk.clear();
	if (!Quietly([&] { return WalkCells(c, walk, kMostObjects); })) return;
	for (char *obj : walk) {
		char *cls = nullptr;
		const char *entity = nullptr;
		const int r = EntityOf(obj, cls, entity);
		if (r > 0) AskEntity(entity);
		else if (r == 0 && cls && g_unresolved.size() < 4096) g_unresolved.push_back(cls);
	}
}
}

void WorldObjectsStep()
{
	MeetEntities();
	ResolveClasses();
	WorldSpritesPreloadStep(kPreloadMs);
	char *map = *reinterpret_cast<char **>(addr::kMap);
	if (!map) return;
	const uint32_t *data = nullptr;
	int stride = 0, world[4] = {};
	if (!Quietly([&] { return DecorGrid(map, data, stride, world); })) return;
	const int cols = std::min((world[2] + 64) / 64, stride * 2), rows = (world[3] + 64) / 64;
	if (cols <= 0 || rows <= 0) return;
	DecorBuild &b = g_decorBuild;
	if (map != b.map || cols != b.cols || rows != b.rows) {
		g_decor.reset();
		StartDecor(map, cols, rows);
	}
	if (b.done) {
		if (GetTickCount() - b.checkedAt < kDecorCheckEveryMs) return;
		b.checkedAt = GetTickCount();
		uint32_t hash = 0;
		if (Quietly([&] { return DecorHash(data, stride, rows, hash); }) && hash != b.hash) {
			LogD("game", "far view: the decor changed; read again");
			StartDecor(map, cols, rows);
		}
		return;
	}
	const int64_t t0 = Now();
	static std::vector<DecorItem> row;
	row.resize(static_cast<size_t>(cols) * 4);
	while (b.next < b.rows && Ms(Now() - t0) < kDecorBudgetMs) {
		const int n = Quietly([&] { return DecorRow(map, data, stride, cols, b.next, row.data(), static_cast<int>(row.size())); });
		if (n < 0) {
			LogW("game", "far view: the decor could not be read (row %d of %d)", b.next, b.rows);
			b.done = true;
			b.checkedAt = GetTickCount();
			return;
		}
		try {
			b.items.insert(b.items.end(), row.begin(), row.begin() + n);
		}
		catch (const std::bad_alloc &) {
			LogE("game", "far view: no memory for the decor");
			b.done = true;
			return;
		}
		b.next++;
	}
	b.ticks += Now() - t0;
	if (b.next < b.rows) return;
	std::sort(b.items.begin(), b.items.end(), [](const DecorItem &x, const DecorItem &y) { return x.key < y.key; });
	Quietly([&] { return DecorHash(data, stride, rows, b.hash); });
	b.done = true;
	b.checkedAt = GetTickCount();
	LogD("game", "far view: %zu layers of decor read (%d x %d squares) in %.1f s, %.1f ms of work", b.items.size(), cols, rows,
		(GetTickCount() - b.startedAt) / 1000.0, Ms(b.ticks));
	auto list = std::make_shared<DecorList>();
	list->items = std::move(b.items);
	b.items = std::vector<DecorItem>();
	bool kinds[256] = {};
	for (size_t k = 0; k < list->items.size(); k++) {
		if (!k || (list->items[k].key >> 48) != (list->items[k - 1].key >> 48)) list->groups.push_back(k);
		kinds[list->items[k].kind] = true;
	}
	for (int k = 0; k < 256; k++) {
		if (kinds[k]) AskEntity(static_cast<const char *>(reinterpret_cast<void *const *>(addr::kDecorEntities)[k]));
	}
	g_decor = std::move(list);
}

namespace {
// CUIMapIcon (0060f480, the base of both): its point of the map (+0x58), image (+0x60) and the cell shown (+0x64 column, +0x68 row).
// CUINotificationIcon: its state (+0x6c) and priority (+0x74). NotifState: where its units are (+0), or its fixed point (+0x18).
// CWindow: its next sibling (+0x18) and its first child, the one on top (+0x20).
const ptrdiff_t kIconPoint = 0x58, kIconImage = 0x60, kIconCol = 0x64, kIconRow = 0x68, kIconState = 0x6c, kIconPriority = 0x74;
// Its CNotificationDef (+0x20) lies in the node of a map, right after the std::string with the notice's name.
const ptrdiff_t kStateDef = 0x20;
const ptrdiff_t kStatePoint = 0, kStateFixed = 0x18, kWindowNext = 0x18, kWindowChild = 0x20;
const int kMostIcons = 64, kMostChildren = 4096;

// NotifState: its units (+0xc), a std::list of their handles (+8), each with the tick it is no longer in the notice (+0x10).
const ptrdiff_t kStateUnits = 0xc, kStateUnitHandle = 8, kStateUnitEnd = 0x10;
// CVXUnit: the hero it follows (+0x170) and the food it has left (+0x16c): it starves with none (CVXUnit::OnFoodSearchTick 005dbba0).
const ptrdiff_t kUnitHero = 0x170, kUnitFood = 0x16c;
const int kMostNoticeUnits = 512;
// From the top of the health bar to the picture over it.
const float kIconOverBar = 3;

struct MapIcon {
	int px = 0, py = 0;
	bool note = false;
	uint8_t alert = kAlertNone;
	uint32_t priority = 0;
	const char *state = nullptr;
	CellPick cell;
	// What all the frames of its picture take, from the point: the middle column and the row under them.
	int middle = 0, under = 0;
};

// Who carried the icon of a notice in the scene before: it goes on with it once the game drops the unit from the notice, a while before
// the notice ends.
struct Carrier {
	const char *state;
	uint16_t leader, handle;
};
std::vector<Carrier> g_carriers;

// What the minimap makes of a notification, by its state.
uint8_t AlertOf(const char *state)
{
	const char *def = Field<const char *>(state, kStateDef);
	if (!def) return kAlertNone;
	const layout::GameString *type = reinterpret_cast<const layout::GameString *>(def) - 1;
	char name[32] = {};
	if (type->size >= sizeof(name)) return kAlertNone;
	memcpy(name, type->capacity < sizeof(type->buf) ? type->buf : type->ptr, type->size);
	return MinimapAlertOf(name);
}

// Each frame of a sheet is cut to what it has: placed by its own size the picture would shake. Inside a __try.
void FramesBox(const CellPick &cell, MapIcon &o)
{
	const int cells = Field<int>(cell.sheet, kImageCols) * Field<int>(cell.sheet, kImageRows);
	const char *at = Field<const char *>(cell.sheet, kImageCells);
	int left = INT_MAX, right = INT_MIN, under = INT_MIN;
	for (int i = 0; i < cells; i++, at += kImageCellSize) {
		if (!Field<const void *>(at, 0)) continue;
		left = std::min(left, Field<int>(at, 4));
		right = std::max(right, Field<int>(at, 0xc) + 1);
		under = std::max(under, Field<int>(at, 0x10) + 1);
	}
	if (left > right) return;
	o.middle = (left + right) / 2;
	o.under = under;
}

// The icons, the one on top first; -1 on a fault. Their own clock moves them and takes them away, whether that map is open or not.
int ReadIcons(char *map, MapIcon *out)
{
	int n = 0;
	++g_crashLogQuiet;
	__try {
		const char *dialog = *reinterpret_cast<const char *const *>(addr::kZoomMapDialog);
		const char *window = dialog ? dialog + Field<int>(Field<const void *>(dialog, 0), 8) : nullptr;
		const char *icon = window ? Field<const char *>(window, kWindowChild) : nullptr;
		for (int i = 0; icon && i < kMostChildren && n < kMostIcons; i++, icon = Field<const char *>(icon, kWindowNext)) {
			const uintptr_t vt = Field<uintptr_t>(icon, 0);
			const bool note = vt == addr::kNoteIconVtable;
			if (!note && vt != addr::kNotificationIconVtable) continue;
			MapIcon &o = out[n];
			int x = Field<int>(icon, kIconPoint), y = Field<int>(icon, kIconPoint + 4);
			o.note = note;
			o.state = nullptr;
			if (!note) {
				o.priority = Field<uint32_t>(icon, kIconPriority);
				const char *state = Field<const char *>(icon, kIconState);
				const ptrdiff_t at = state && Field<int>(state, kStateFixed) != -1 && Field<int>(state, kStateFixed + 4) != -1 ? kStateFixed : kStatePoint;
				if (state && Field<int>(state, at) != -1 && Field<int>(state, at + 4) != -1) {
					x = Field<int>(state, at);
					y = Field<int>(state, at + 4);
				}
				if (state) o.alert = AlertOf(state);
				if (at == kStatePoint) o.state = state;
			}
			if (!CellOf(Field<const char *>(icon, kIconImage), Field<int>(icon, kIconCol), Field<int>(icon, kIconRow), o.cell)) continue;
			if (o.cell.mode == kModeNotDrawn || o.cell.mode < 0 || o.cell.mode > kModeLast) continue;
			const int *bounds = reinterpret_cast<const int *>(map + kMapBounds);
			if (x < bounds[0] || x > bounds[2] || y < bounds[1] || y > bounds[3]) continue;
			o.px = x;
			o.py = Projected(map, x, y);
			FramesBox(o.cell, o);
			n++;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		n = -1;
	}
	--g_crashLogQuiet;
	return n;
}

struct NoticeHandle {
	const char *unit;
	uint16_t handle, leader;
};

// A live unit, without food when the notice is of hunger. Inside a __try.
bool NoticeUnitOf(uint16_t handle, bool hunger, NoticeHandle &out)
{
	const char *unit = handle == kNoUnit ? nullptr : reinterpret_cast<const char *const *>(addr::kHandleTable)[handle];
	if (!unit) return false;
	const unsigned flags = Field<unsigned>(unit, kObjFlags);
	if (!(flags & kFlagUnit) || Field<int>(unit, kObjHealth) <= 0 || (hunger && Field<int>(unit, kUnitFood) != 0)) return false;
	out = {unit, handle, (flags & kFlagHero) ? handle : Field<uint16_t>(unit, kUnitHero)};
	return true;
}

// The units a notice is of now, and those of `kept`; none on a fault.
int ReadNoticeUnits(const char *state, bool hunger, unsigned tick, const uint16_t *kept, int keptCount, NoticeHandle *out)
{
	int n = 0;
	++g_crashLogQuiet;
	__try {
		const char *head = Field<const char *>(state, kStateUnits);
		const char *node = head ? Field<const char *>(head, 0) : nullptr;
		for (int i = 0; node && node != head && i < kMostChildren && n < kMostNoticeUnits; i++, node = Field<const char *>(node, 0)) {
			if (Field<unsigned>(node, kStateUnitEnd) >= tick && NoticeUnitOf(Field<uint16_t>(node, kStateUnitHandle), hunger, out[n])) n++;
		}
		const int listed = n;
		for (int k = 0; k < keptCount && n < kMostNoticeUnits; k++) {
			bool there = false;
			for (int i = 0; i < listed && !there; i++) there = out[i].handle == kept[k];
			if (!there && NoticeUnitOf(kept[k], hunger, out[n])) n++;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		n = 0;
		g_report.faults++;
	}
	--g_crashLogQuiet;
	return n;
}

// Puts the icon of a notice of units over one of them that is in the scene: with hunger over one of each army, at any z, as soldiers without
// food look like any other; under attack over one of them all, from afar alone. With none in the scene it stays at the game's point.
void PutOverUnits(const MapIcon &read, WorldIcon icon, const WorldScene &scene, std::vector<Carrier> &carriers, std::vector<uint16_t> &told,
	std::vector<WorldIcon> &icons)
{
	const bool hunger = read.alert == kAlertHunger;
	std::vector<uint16_t> kept;
	for (const Carrier &c : g_carriers) {
		if (c.state == read.state) kept.push_back(c.handle);
	}
	static NoticeHandle handles[kMostNoticeUnits];
	const int n = ReadNoticeUnits(read.state, hunger, scene.tick, kept.data(), static_cast<int>(kept.size()), handles);
	std::vector<NoticeUnit> units;
	for (int i = 0; i < n; i++) {
		const auto it = g_stored.find(handles[i].unit);
		if (it == g_stored.end() || it->second.seen != scene.serial) continue;
		const Stored &s = it->second;
		NoticeUnit u;
		u.handle = handles[i].handle;
		u.leader = hunger ? handles[i].leader : kNoUnit;
		u.x = s.px;
		u.y = s.py;
		u.barY = s.barY;
		u.backX = s.backX;
		u.backY = s.backY;
		units.push_back(u);
	}
	if (units.empty()) {
		icons.push_back(icon);
		return;
	}
	icon.sprite.x -= static_cast<float>(read.middle);
	icon.sprite.y -= static_cast<float>(read.under) + kIconOverBar;
	icon.always = hunger;
	bool placed = false;
	for (const std::vector<NoticeUnit> &army : NoticeArmies(units)) {
		const uint16_t leader = army.front().leader;
		uint16_t before = kNoUnit;
		for (const Carrier &c : g_carriers) {
			if (leader != kNoUnit ? c.leader == leader : c.leader == kNoUnit && c.state == read.state) before = c.handle;
		}
		const NoticeUnit *u = NoticeCarrier(army, before);
		carriers.push_back({read.state, leader, u->handle});
		// An army may have several notices at once: one icon says it.
		if (leader != kNoUnit) {
			if (std::find(told.begin(), told.end(), leader) != told.end()) continue;
			told.push_back(leader);
		}
		icon.place = kIconOverUnit;
		icon.overX = static_cast<float>(u->x);
		icon.overY = static_cast<float>(u->y + u->barY);
		icon.backX = u->backX;
		icon.backY = u->backY;
		// On the minimap the notice is one, at its point.
		if (placed) icon.alert = kAlertNone;
		icons.push_back(icon);
		placed = true;
	}
	if (placed) return;
	icon.place = kIconMinimapOnly;
	icons.push_back(icon);
}

// In the order they are drawn: the one on top last.
void PlaceIcons(char *map, const WorldScene &scene, std::vector<WorldIcon> &icons)
{
	std::vector<Carrier> carriers;
	// The heroes whose army has its icon of hunger already.
	std::vector<uint16_t> told;
	MapIcon read[kMostIcons];
	const int n = ReadIcons(map, read);
	if (n < 0) g_report.faults++;
	for (int i = n - 1; i >= 0; i--) {
		Layer l;
		l.cell = read[i].cell;
		WorldIcon icon;
		if (PlaceLayer(l, l.cell.x0, l.cell.y0, true, icon.sprite) <= 0) continue;
		icon.x = static_cast<float>(read[i].px);
		icon.y = static_cast<float>(read[i].py);
		icon.note = read[i].note;
		icon.priority = read[i].priority;
		icon.alert = read[i].alert;
		uint32_t rgb = 0xffffff;
		if (icon.alert == kAlertPing) ChatMarkColor(read[i].px, read[i].py, rgb);
		icon.color = 0xff000000u | (rgb & 255) << 16 | (rgb & 0xff00) | (rgb >> 16 & 255);
		if (read[i].state && (icon.alert == kAlertHunger || icon.alert == kAlertAttack)) PutOverUnits(read[i], icon, scene, carriers, told, icons);
		else icons.push_back(icon);
	}
	g_carriers = std::move(carriers);
}
}

namespace {
// The manager's selection: its list, and the handle in each node.
const ptrdiff_t kSelectedList = 0xf0 + 0x18, kSelectedHandle = 8;
// The settlements are gone over this often while their zones show.
const DWORD kZonesEveryMs = 500;
const int kMostSettlements = 1024, kMostBuildings = 256;
// A building further than this from its settlement's central one (projected) is not in its zone.
const int kZoneReach = 1500;

// Where the picture of a building stands, as the corners of its rectangle less kZoneRound, which the zone grows by: found once, so what
// moves in it (its flags) does not move the zone.
const float kZoneRound = 80;
struct Footprint {
	const char *cls = nullptr;
	int wx = 0, wy = 0;
	std::vector<HullPoint> points;
};
std::unordered_map<const char *, Footprint> g_footprints;
// The zone of every settlement, with what is in it. A siege engine of nobody's has no colour: it only shows while it is selected.
struct Zone {
	WorldZone shape;
	std::vector<const char *> buildings;
	// Those with the line round them: the settlement's central building (a town's forum), or all without one.
	std::vector<const char *> lined;
};
std::vector<Zone> g_zones;
// The colour of the line round each building of a settlement (WorldScene::outlines).
std::unordered_map<const char *, uint32_t> g_buildingColors;
DWORD g_zonesAt = 0;

struct Settlement {
	uint32_t color = 0;
	const char *owner = nullptr;
	int count = 0;
	char *centre = nullptr;
	char *buildings[kMostBuildings] = {};
};

// The settlement at `index` of the map's: 1, 0 past the last one, -1 on a fault. One of nobody's has no colour.
int ReadSettlement(const Context &c, int index, Settlement &s)
{
	int r = 0;
	++g_crashLogQuiet;
	__try {
		char *const *list = Field<char *const *>(c.map, kMapSettlements), *const *end = Field<char *const *>(c.map, kMapSettlementsEnd);
		if (list && index < end - list) {
			r = 1;
			const char *from = list[index];
			s.owner = from ? Field<const char *>(from, kSettlementOwner) : nullptr;
			s.color = from ? ColorOfOwner(c, s.owner) : 0;
			if (from) {
				char *const *table = reinterpret_cast<char *const *>(addr::kHandleTable);
				const uint16_t *const *blocks = Field<const uint16_t *const *>(from, kBuildingBlocks);
				const unsigned blockCount = Field<unsigned>(from, kBuildingBlockCount), first = Field<unsigned>(from, kBuildingFirst);
				const unsigned count = std::min<unsigned>(Field<unsigned>(from, kBuildingCount), kMostBuildings);
				s.centre = table[Field<uint16_t>(from, kSettlementCentre)];
				for (unsigned i = first; blocks && i != first + count; i++) {
					const unsigned block = i >> 3;
					char *building = table[blocks[block >= blockCount ? block - blockCount : block][i & 7]];
					if (building) s.buildings[s.count++] = building;
				}
			}
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		r = -1;
	}
	--g_crashLogQuiet;
	return r;
}

// The building's, or null while its pictures are not on the card.
const Footprint *FootprintOf(const Context &c, char *building)
{
	const float everywhere[4] = {-1e9f, -1e9f, 1e9f, 1e9f};
	Obj o;
	if (ReadObject(c, building, KindOf(building), everywhere, false, o) <= 0) return nullptr;
	Footprint &f = g_footprints[building];
	if (!f.points.empty() && f.cls == o.cls && f.wx == o.wx && f.wy == o.wy) return &f;
	if (!o.visual && !OwnLook(c, ClassOf(o.cls), o)) return nullptr;
	f.cls = o.cls;
	f.wx = o.wx;
	f.wy = o.wy;
	f.points.clear();
	Layer layers[kMaxLayers];
	const int n = ResolveLayers(o.frame, c, layers);
	for (int i = 0; i < n; i++) {
		WorldSprite s;
		const int r = PlaceLayer(layers[i], layers[i].x, layers[i].y, true, s);
		if (r == 0) {
			f.points.clear();
			return nullptr;
		}
		if (r < 0 || s.w <= 0 || s.kind != kSpriteIndexed || layers[i].z == kPadZ) continue;
		// Its rectangle less what the zone grows by; a smaller one is its middle.
		const float x = s.x + s.w / 2, y = s.y + s.h / 2, w = std::max(0.0f, s.w / 2 - kZoneRound), h = std::max(0.0f, s.h / 2 - kZoneRound * kZoneFlat);
		const HullPoint round[] = {{x - w, y - h}, {x + w, y - h}, {x + w, y + h}, {x - w, y + h}};
		f.points.insert(f.points.end(), std::begin(round), std::end(round));
	}
	return f.points.empty() ? nullptr : &f;
}

bool IsEngine(char *building) { return KindOf(building).update == addr::kCatapultUpdateVisual; }

// A siege engine is a settlement of its own. In the fog the game still shows its picture, as any building's, but a line in its owner's
// colour would give it away from afar.
bool EngineOutOfSight(const Context &c, const Settlement &s)
{
	if (!c.vision) return false;
	const float everywhere[4] = {-1e9f, -1e9f, 1e9f, 1e9f};
	for (int i = 0; i < s.count; i++) {
		const ObjectKind kind = KindOf(s.buildings[i]);
		if (kind.update != addr::kCatapultUpdateVisual) continue;
		Obj o;
		return ReadObject(c, s.buildings[i], kind, everywhere, false, o) <= 0 || !(o.shared || g_eyes.See(o.wx, o.wy));
	}
	return false;
}

void RefreshZones(const Context &c)
{
	const DWORD now = GetTickCount();
	if (g_zonesAt && now - g_zonesAt < kZonesEveryMs) return;
	g_zonesAt = now;
	g_zones.clear();
	static Settlement s;
	std::vector<HullPoint> points;
	for (int i = 0; i < kMostSettlements; i++) {
		s = Settlement();
		const int r = ReadSettlement(c, i, s);
		if (r == 0) break;
		if (r < 0) g_report.faults++;
		if (r < 0 || !s.count || EngineOutOfSight(c, s)) continue;
		const Footprint *centre = s.centre ? FootprintOf(c, s.centre) : nullptr;
		points.clear();
		for (int k = 0; k < s.count; k++) {
			const Footprint *f = FootprintOf(c, s.buildings[k]);
			if (!f || (centre && (std::abs(f->points[0].x - centre->points[0].x) > kZoneReach || std::abs(f->points[0].y - centre->points[0].y) > kZoneReach))) continue;
			points.insert(points.end(), f->points.begin(), f->points.end());
		}
		// Rounded on the ground, not on the screen.
		for (HullPoint &p : points) p.y /= kZoneFlat;
		std::vector<HullPoint> hull = ConvexHull(points, kZoneCorners);
		if (hull.size() < 3) continue;
		Zone with;
		with.buildings.assign(s.buildings, s.buildings + s.count);
		if (s.centre) with.buildings.push_back(s.centre);
		if (centre) with.lined.push_back(s.centre);
		else with.lined = with.buildings;
		WorldZone &zone = with.shape;
		zone.color = s.color || std::any_of(s.buildings, s.buildings + s.count, IsEngine) ? s.color : kNobodyZoneColor;
		zone.grow = kZoneRound + RoundHull(hull);
		zone.count = static_cast<uint32_t>(hull.size());
		for (size_t k = 0; k < hull.size(); k++) {
			zone.corners[k][0] = hull[k].x;
			zone.corners[k][1] = hull[k].y * kZoneFlat;
		}
		g_zones.push_back(std::move(with));
	}
}

// The first objects selected, enough for the building that is.
int ReadSelected(const char **out, int most)
{
	int n = 0;
	++g_crashLogQuiet;
	__try {
		const char *manager = *reinterpret_cast<const char *const *>(addr::kSelectionManager);
		const char *list = manager ? Field<const char *>(manager, kSelectedList) : nullptr;
		for (const char *node = list ? Field<const char *>(list, 0) : nullptr; node && node != list && n < most; node = Field<const char *>(node, 0)) {
			const uint16_t handle = Field<uint16_t>(node, kSelectedHandle);
			if (handle != 0xffff) out[n++] = reinterpret_cast<const char *const *>(addr::kHandleTable)[handle];
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		n = 0;
	}
	--g_crashLogQuiet;
	return n;
}

// The colour of each settlement's buildings: its owner's, grey for nobody's, white while one of them is selected.
void ColorBuildings()
{
	g_buildingColors.clear();
	const char *selected[16];
	const int count = ReadSelected(selected, static_cast<int>(std::size(selected)));
	for (const Zone &z : g_zones) {
		const bool white = std::any_of(z.buildings.begin(), z.buildings.end(),
			[&](const char *b) { return std::find(selected, selected + count, b) != selected + count; });
		if (!white && !z.shape.color) continue;
		for (const char *b : z.lined) g_buildingColors[b] = white ? kSelectedColor : z.shape.color;
	}
}

// What the minimap shows is read this often.
const DWORD kDotsEveryMs = 250;
const int kMostSelected = 1024;
std::shared_ptr<const std::vector<WorldDot>> g_dots;
DWORD g_dotsAt = 0;

// Whose each settlement was, by its central building, and when the player took or lost it. Not read for this long (without the minimap), what changed
// meanwhile is no news.
const DWORD kOwnersStaleMs = 3000;
struct Owned {
	const char *owner = nullptr;
	int64_t takenAt = 0;
};
std::unordered_map<const char *, Owned> g_owned;
DWORD g_ownedAt = 0;

bool DotsDue()
{
	const DWORD now = GetTickCount();
	if (g_dots && now - g_dotsAt < kDotsEveryMs) return false;
	g_dotsAt = now;
	return true;
}

// Where a settlement stands and what kind it is. False on a fault, or where the local player has not explored.
bool DotOf(const Context &c, char *building, WorldDot &dot)
{
	int x = 0, y = 0, py = 0;
	char *cls = nullptr;
	const bool read = Quietly([&] {
		__try {
			x = Field<int>(building, kObjPos);
			y = Field<int>(building, kObjPos + 4);
			cls = Field<char *>(building, kObjClass);
			if (x < 0 || y < 0 || !cls) return false;
			py = Projected(c.map, x, y);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	});
	if (!read || Quietly([&] { return Explored(c, x, y); }) <= 0) return false;
	dot.x = static_cast<float>(x);
	dot.y = static_cast<float>(py);
	dot.kind = ClassOf(cls).place;
	return true;
}

// The dots of the minimap: the settlements the local player has explored and the soldiers, heroes and priests it sees, of the players. The
// peasants, the wagons and what is nobody's are left out, for what matters to be told apart; a siege engine is a settlement of its own.
void ReadDots(const Context &c)
{
	std::vector<WorldDot> dots, heroes;
	static const char *selected[kMostSelected];
	const int count = ReadSelected(selected, kMostSelected);
	std::sort(selected, selected + count);
	const auto chosen = [&](const char *object) { return std::binary_search(selected, selected + count, object); };
	static Settlement s;
	const char *const viewer = c.viewer < static_cast<unsigned>(layout::kPlayerCount) ? layout::PlayerAt(c.game, static_cast<int>(c.viewer)) : nullptr;
	const DWORD now = GetTickCount();
	if (now - g_ownedAt > kOwnersStaleMs) g_owned.clear();
	g_ownedAt = now;
	for (int i = 0; i < kMostSettlements; i++) {
		s = Settlement();
		const int r = ReadSettlement(c, i, s);
		if (r == 0) break;
		if (r < 0) g_report.faults++;
		if (r < 0 || !s.count || std::any_of(s.buildings, s.buildings + s.count, IsEngine)) continue;
		Owned &owned = g_owned.try_emplace(s.centre ? s.centre : s.buildings[0], Owned{s.owner, 0}).first->second;
		// Only one the player gains or loses is news: others take each other's all the time, and its mark already shows whose it is.
		if (owned.owner != s.owner) owned = {s.owner, viewer && (s.owner == viewer || owned.owner == viewer) ? Now() : 0};
		WorldDot dot;
		dot.takenAt = owned.takenAt;
		dot.nobody = !s.color;
		dot.color = std::any_of(s.buildings, s.buildings + s.count, chosen) ? kSelectedColor : s.color ? s.color : kNobodyZoneColor;
		if (!DotOf(c, s.centre ? s.centre : s.buildings[0], dot)) continue;
		dots.push_back(dot);
	}
	// What is worth more over the rest, and nobody's under all.
	const auto worth = [](const WorldDot &d) { return d.nobody ? 0 : d.kind == kDotCity ? 2 : 1; };
	std::stable_sort(dots.begin(), dots.end(), [&](const WorldDot &a, const WorldDot &b) { return worth(a) < worth(b); });
	for (const Obj *o : g_objs) {
		if (!o->ownerColor || o->held || o->offMap) continue;
		const ClassKind &kind = ClassOf(o->cls);
		if (!HasLine(kind, *o) || o->ownerColor == kNobodyColor || !Visible(c, kind, *o)) continue;
		if (!o->shared && Quietly([&] { return Explored(c, o->wx, o->wy); }) <= 0) continue;
		WorldDot dot;
		dot.x = static_cast<float>(o->frame.px);
		dot.y = static_cast<float>(o->frame.py);
		dot.color = chosen(o->ptr) ? kSelectedColor : o->ownerColor;
		dot.kind = (o->flags & kFlagHero) ? kDotHero : kDotUnit;
		(dot.kind == kDotHero ? heroes : dots).push_back(dot);
	}
	dots.insert(dots.end(), heroes.begin(), heroes.end());
	g_dots = std::make_shared<const std::vector<WorldDot>>(std::move(dots));
}
}

namespace {
// What the last scene was read with.
Context g_seen;

// The objects the mouse may pick near the point; each one's place in g_objs and its layers, from `first` on in g_pickLayers.
struct Picked {
	int object = 0, first = 0, layers = 0;
};
std::vector<WorldPickable> g_pickable;
std::vector<Picked> g_picked;
std::vector<Layer> g_pickLayers;

// CRLE's test of a pixel: its slot, and its measures.
const int kSlotRleClear = 0x14 / 4;
const ptrdiff_t kRleW = 4, kRleH = 8;
const ptrdiff_t kObjHandle = 8;

// Whether an object of the last scene is still there and the mouse may pick it; its frame, without what was of a visual that is gone.
bool Pickable(const Obj &o, Frame &f)
{
	bool ok = false;
	++g_crashLogQuiet;
	__try {
		if (reinterpret_cast<const char *const *>(addr::kHandleTable)[Field<uint16_t>(o.ptr, kObjHandle)] == o.ptr &&
			reinterpret_cast<PickFilter_t>(addr::kPickFilterSelectable)(o.ptr)) {
			const char *vis = Field<const char *>(o.ptr, kObjVisual);
			f = o.frame;
			if (f.offsets && (!vis || f.offsets != reinterpret_cast<const int *>(vis + kVisOffsets))) {
				f.offsets = nullptr;
				f.zs = nullptr;
			}
			ok = true;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

// Its rectangle and its place, with its pictures in `n` layers; its shadows do not count.
bool ReadPickable(const Obj &o, const Layer *layers, int n, WorldPickable &out)
{
	bool ok = false;
	++g_crashLogQuiet;
	__try {
		for (int i = 0; i < n; i++) {
			if (layers[i].cell.mode == kModeShadow) continue;
			const int x = layers[i].x, y = layers[i].y, right = x + Field<int>(layers[i].cell.key.rle, kRleW), bottom = y + Field<int>(layers[i].cell.key.rle, kRleH);
			out.left = ok ? std::min(out.left, x) : x;
			out.top = ok ? std::min(out.top, y) : y;
			out.right = ok ? std::max(out.right, right) : right;
			out.bottom = ok ? std::max(out.bottom, bottom) : bottom;
			ok = true;
		}
		out.x = o.wx;
		out.y = o.wy;
		out.radius = (o.flags & kFlagUnit) ? Field<int>(o.cls, kClassBarHalf) : 0;
		out.sentry = reinterpret_cast<MapObjIs_t>(addr::kIsSentry)(o.ptr) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	--g_crashLogQuiet;
	return ok;
}

// The z of the topmost picture that covers the point.
int HitLayers(const Layer *layers, int n, int x, int y)
{
	int z = kNoPick;
	++g_crashLogQuiet;
	__try {
		for (int i = 0; i < n; i++) {
			const Layer &l = layers[i];
			if (l.cell.mode == kModeShadow || l.z <= z || x < l.x || y < l.y || x >= l.x + Field<int>(l.cell.key.rle, kRleW) ||
				y >= l.y + Field<int>(l.cell.key.rle, kRleH))
				continue;
			const RleClear_t clear = (*reinterpret_cast<const RleClear_t *const *>(l.cell.key.rle))[kSlotRleClear];
			if (!(clear(l.cell.key.rle, nullptr, x - l.x, y - l.y) & 0xff)) z = l.z;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		z = kNoPick;
	}
	--g_crashLogQuiet;
	return z;
}
}

char *WorldObjectsPick(float x, float y, float z)
{
	if (g_objs.empty() || g_looked.size() != g_objs.size()) return nullptr;
	const int px = static_cast<int>(std::floor(x)), py = static_cast<int>(std::floor(y));
	unsigned at[2] = {static_cast<unsigned>(std::max(px, 0)), static_cast<unsigned>(std::max(py, 0))}, map[2] = {};
	reinterpret_cast<ScreenToMap_t>(addr::kScreenToMap)(map, at);
	const int mx = static_cast<int>(map[0]), my = static_cast<int>(map[1]);
	if (Explored(g_seen, mx, my) <= 0) return nullptr;
	const int reach = static_cast<int>(std::ceil(WorldPickReach(z)));
	g_pickable.clear();
	g_picked.clear();
	g_pickLayers.clear();
	Layer room[kMaxLayers];
	for (int k = 0; k < static_cast<int>(g_objs.size()); k++) {
		const Obj &o = *g_objs[k];
		if (g_looked[k].look != Look::kDrawn || !o.script || o.onlyLine || o.ptr == g_seen.placing) continue;
		if (std::abs(o.frame.px - px) > kPickFrom + reach || std::abs(o.frame.py - py) > kPickFrom + reach) continue;
		Frame f;
		WorldPickable p;
		if (!Pickable(o, f)) continue;
		const int layers = ResolveLayers(f, g_seen, room, true);
		if (layers <= 0 || !ReadPickable(o, room, layers, p)) continue;
		if (!p.radius && (px < p.left - reach || px > p.right + reach || py < p.top - reach || py > p.bottom + reach)) continue;
		g_pickable.push_back(p);
		g_picked.push_back({k, static_cast<int>(g_pickLayers.size()), layers});
		g_pickLayers.insert(g_pickLayers.end(), room, room + layers);
	}
	const int i = WorldPickAmong(g_pickable, px, py, mx, my, z, [&](int index, int hx, int hy) {
		return HitLayers(g_pickLayers.data() + g_picked[index].first, g_picked[index].layers, hx, hy);
	});
	return i < 0 ? nullptr : g_objs[g_picked[i].object]->ptr;
}

std::shared_ptr<const WorldScene> WorldObjectsCapture(const float view[4], bool owned, bool minimap)
{
	const int64_t t0 = Now();
	char *game = *reinterpret_cast<char **>(addr::kGame);
	char *map = *reinterpret_cast<char **>(addr::kMap);
	Context c;
	unsigned clock = 0;
	const auto read = [&] {
		clock = Field<unsigned>(game, kGameTick);
		return ReadContext(game, map, c);
	};
	if (!game || !map || !Quietly(read)) return nullptr;
	c.everywhere = minimap && DotsDue();
	g_seen = c;
	const uint64_t serial = ++g_serial;
	WorldSpritesBeginFrame(game);
	g_walk.clear();
	if (!Quietly([&] { return WalkCells(c, g_walk, kMostObjects); })) {
		g_report.faults++;
		return nullptr;
	}
	const float margin = kSceneMargin;
	const float around[4] = {view[0] - margin, view[1] - margin, view[2] + margin, view[3] + margin};
	const bool check = serial % kCheckEvery == 0;
	const int walked = static_cast<int>(g_walk.size()), parts = (walked + kObjectsAPart - 1) / kObjectsAPart;
	// The last one is for those left for this thread.
	if (g_parts.size() < static_cast<size_t>(parts) + 1) g_parts.resize(static_cast<size_t>(parts) + 1);
	const auto take = [&](Part &part, char *obj, const ObjectKind &kind) {
		const int r = ReadObject(c, obj, kind, around, check, part.objs.emplace_back());
		if (r <= 0) part.objs.pop_back();
		if (r < 0) part.faults++;
	};
	g_objs.clear();
	g_looked.clear();
	for (Part &part : g_parts) {
		part.objs.clear();
		part.later.clear();
		part.layers.clear();
		part.faults = 0;
	}
	g_workers.Run(parts, [&](int i) {
		Part &part = g_parts[i];
		for (int k = i * kObjectsAPart, end = std::min(walked, k + kObjectsAPart); k < end; k++) {
			const ObjectKind *kind = KnownKindOf(g_walk[k]);
			if (kind && kind->update != addr::kFeedbackUpdateVisual) take(part, g_walk[k], *kind);
			else part.later.push_back(g_walk[k]);
		}
	});
	for (int i = 0; i < parts; i++) {
		for (char *obj : g_parts[i].later) {
			const ObjectKind kind = KindOf(obj);
			if (kind.update == addr::kFeedbackUpdateVisual) {
				const int started = StartEffect(obj);
				if (started > 0) g_report.effectsStarted++;
				else if (started < 0) g_report.faults++;
			}
			take(g_parts[parts], obj, kind);
		}
	}
	for (Part &part : g_parts) {
		g_report.faults += part.faults;
		for (Obj &o : part.objs) g_objs.push_back(&o);
	}
	const int64_t readAt = Now();
	g_viewers.clear();
	for (const Obj *o : g_objs) {
		if ((o->flags & c.viewerMask) && !(o->flags & kFlagScripted) && o->health > 0 && o->sight > 0 && !o->held) g_viewers.push_back(o);
	}
	g_eyes.Build(g_viewers, c.world);
	if (check && c.vision) {
		for (const Obj *o : g_objs) {
			if (!o->visual || o->held || !(o->flags & kFlagUnit) || (o->flags & kFlagScripted)) continue;
			const bool here = Visible(c, ClassOf(o->cls), *o);
			g_report.fogChecked++;
			if (o->visualHidden && here) g_report.fogShown++;
			else if (!o->visualHidden && !here) g_report.fogHidden++;
		}
	}

	std::shared_ptr<WorldScene> scene = std::make_shared<WorldScene>();
	scene->serial = serial;
	scene->epoch = WorldSpritesEpoch();
	scene->tick = clock;
	scene->at = t0;
	std::copy(view, view + 4, scene->view);
	scene->vision = c.vision;
	scene->explored = c.explored ? WorldFogExplored() : nullptr;
	if (c.vision) {
		scene->viewers.reserve(g_viewers.size());
		for (const Obj *v : g_viewers) {
			WorldViewer w;
			w.x = static_cast<float>(v->frame.px);
			w.y = static_cast<float>(v->frame.py);
			w.radius = static_cast<float>(v->sight - 16);
			scene->viewers.push_back(w);
		}
	}

	if (owned) {
		RefreshZones(c);
		ColorBuildings();
	}
	if (!minimap) g_dots.reset();
	else if (c.everywhere) ReadDots(c);
	scene->dots = g_dots;

	g_items.clear();
	g_order.clear();
	size_t drawn = 0;
	// `alone`: in the game's thread, which may look for the object an effect follows.
	const auto look = [&](Obj &o, const ClassKind *kind, Layer *room, std::vector<Layer> &out, Looked &l, bool alone) {
		l.look = Look::kNothing;
		if (o.held || !o.nearby) return;
		// The game hides the visual of a unit out of sight.
		if (o.visualHidden && !(owned && o.script && (o.flags & kFlagUnit))) return;
		if (!kind || (o.follows && !alone)) {
			l.look = Look::kLater;
			return;
		}
		// Also with a visual: the game says what the fog hides of its own view only every few ticks, and what came into it since is shown.
		o.onlyLine = o.visualHidden || !Visible(c, *kind, o);
		if (o.onlyLine && !(owned && LineOutOfSight(c, *kind, o))) return;
		if (!o.visual && !OwnLook(c, *kind, o)) {
			l.look = Look::kFault;
			return;
		}
		const Frame &f = o.frame;
		if (f.hidden || f.px < around[0] || f.px > around[2] || f.py < around[1] || f.py > around[3]) return;
		l.first = static_cast<int>(out.size());
		l.layers = ResolveLayers(f, c, room);
		if (l.layers > 0) out.insert(out.end(), room, room + l.layers);
		l.look = l.layers < 0 ? Look::kFault : Look::kDrawn;
	};
	const int count = static_cast<int>(g_objs.size()), lookParts = (count + kObjectsAPart - 1) / kObjectsAPart;
	g_looked.resize(static_cast<size_t>(count));
	g_workers.Run(lookParts, [&](int i) {
		Layer room[kMaxLayers];
		for (int k = i * kObjectsAPart, end = std::min(count, k + kObjectsAPart); k < end; k++) {
			const auto known = g_classKinds.find(g_objs[k]->cls);
			g_looked[k].part = i;
			look(*g_objs[k], known != g_classKinds.end() ? &known->second : nullptr, room, g_parts[i].layers, g_looked[k], false);
		}
	});
	Layer laterRoom[kMaxLayers];
	std::vector<Layer> &laterLayers = g_parts[parts].layers;
	const auto push = [&](uint64_t key, const WorldSprite &s) {
		if (!Touches(s, view)) return;
		g_order.emplace_back(key, static_cast<uint32_t>(g_items.size()));
		g_items.push_back(s);
	};
	for (int k = 0; k < count; k++) {
		Looked &l = g_looked[k];
		Obj &o = *g_objs[k];
		const Layer *layers = nullptr;
		if (l.look == Look::kLater) {
			laterLayers.clear();
			look(o, &ClassOf(o.cls), laterRoom, laterLayers, l, true);
			layers = laterLayers.data() + l.first;
		}
		const Frame &f = o.frame;
		if (l.look == Look::kFault) g_report.faults++;
		if (l.look != Look::kDrawn) continue;
		if (!layers) layers = g_parts[l.part].layers.data() + l.first;
		const int n = l.layers;
		if (o.checked) Check(o);
		AskEntity(f.entity);
		// The layers now; when one is not on the card yet, those of the last time all were.
		const size_t first = g_items.size();
		bool whole = true;
		for (int i = 0; i < n; i++) {
			WorldSprite s;
			const int r = PlaceLayer(layers[i], layers[i].x, layers[i].y, true, s);
			if (r == 0) whole = false;
			if (r > 0 && whole) push(layers[i].key, s);
		}
		Stored &stored = g_stored[o.ptr];
		int backX = stored.px - f.px, backY = stored.py - f.py;
		if (stored.seen + 1 != serial || std::abs(backX) > kMostMove || std::abs(backY) > kMostMove) backX = backY = 0;
		stored.seen = serial;
		stored.px = f.px;
		stored.py = f.py;
		stored.barY = o.barY;
		stored.backX = static_cast<int16_t>(backX);
		stored.backY = static_cast<int16_t>(backY);
		if (whole) {
			stored.layers.assign(layers, layers + n);
			for (Layer &l : stored.layers) {
				l.x -= f.px;
				l.y -= f.py;
			}
		}
		else {
			const auto undo = [&] {
				g_order.resize(g_order.size() - (g_items.size() - first));
				g_items.resize(first);
			};
			undo();
			bool last = !stored.layers.empty();
			for (const Layer &l : stored.layers) {
				WorldSprite s;
				const int r = PlaceLayer(l, f.px + l.x, f.py + l.y, true, s);
				if (r == 0) last = false;
				if (r > 0 && last) push(SortKey(l.z, f.px + l.sortX, f.py + l.sortY), s);
			}
			if (last) {
				g_report.kept++;
			}
			else {
				undo();
				if (f.px >= view[0] && f.px < view[2] && f.py >= view[1] && f.py < view[3]) scene->missing++;
			}
		}
		const size_t shapes = g_items.size();
		// Its selection ring among the rest as the game sorts it, its health bar over everything.
		if (o.ringColor != -1 && !o.onlyLine) {
			WorldSprite ring;
			if (PlaceRing(o, ring)) push(SortKey(o.ringZ, f.px, f.py), ring);
		}
		if (o.bar && !o.onlyLine) {
			uint64_t key = SortKey(32767, f.px, f.py);
			DrawBar(o, [&](const WorldSprite &s) { push(key, s); });
		}
		if (o.ptr == c.placing) {
			const auto from = g_order.end() - static_cast<ptrdiff_t>(g_items.size() - first);
			std::sort(from, g_order.end());
			for (auto it = from; it != g_order.end(); ++it) scene->placing.push_back(g_items[it->second]);
			g_order.erase(from, g_order.end());
			g_items.resize(first);
			scene->placingX = static_cast<float>(f.px);
			scene->placingY = static_cast<float>(f.py);
			continue;
		}
		if (backX || backY) {
			for (size_t i = first; i < g_items.size(); i++) {
				g_items[i].backX = static_cast<int16_t>(backX);
				g_items[i].backY = static_cast<int16_t>(backY);
			}
		}
		if (owned && HasLine(ClassOf(o.cls), o)) {
			for (size_t i = first; i < shapes; i++) {
				if (g_items[i].kind != kSpriteIndexed) continue;
				WorldSprite s = g_items[i];
				s.color = o.ringColor != -1 ? kSelectedColor : o.ownerColor;
				scene->armies.push_back(s);
			}
		}
		// A building of a settlement: its pictures but the pad it stands on, for the line round them.
		if (owned && (o.flags & kFlagBuilding)) {
			const auto colored = g_buildingColors.find(o.ptr);
			const size_t back = g_items.size() - first;
			for (size_t i = first; colored != g_buildingColors.end() && i < shapes; i++) {
				const uint64_t z = g_order[g_order.size() - back + (i - first)].first >> 48;
				if (g_items[i].kind != kSpriteIndexed || z == static_cast<uint64_t>(kPadZ + 32768)) continue;
				WorldSprite s = g_items[i];
				s.color = colored->second;
				scene->outlines.push_back(s);
			}
		}
		if (o.onlyLine) {
			g_order.resize(g_order.size() - (g_items.size() - first));
			g_items.resize(first);
			continue;
		}
		drawn++;
	}
	if (serial % 64 == 0) {
		for (auto it = g_stored.begin(); it != g_stored.end();) {
			if (it->second.seen + kKeepScenes < serial) it = g_stored.erase(it);
			else ++it;
		}
	}
	g_report.missing += static_cast<size_t>(scene->missing);
	const size_t decorMissingBefore = g_report.decorMissing;
	const int64_t placedAt = Now();
	// Of equal keys (the parts of a bar) the first handed over goes first: the index settles it.
	std::sort(g_order.begin(), g_order.end());

	// The objects and the decor, both in the game's order, merged.
	// The decor of each z whose y is near the view: in the game's order too, since the ranges follow one another.
	const float decorMargin = 768;
	const DecorList *decor = g_decor.get();
	g_decorRanges.clear();
	size_t decorCount = 0;
	if (decor) {
		const auto low = static_cast<int>(std::floor(view[1] - 2 * decorMargin)), high = static_cast<int>(std::ceil(view[3] + 2 * decorMargin));
		const auto less = [](const DecorItem &d, uint64_t key) { return d.key < key; };
		for (size_t k = 0; k < decor->groups.size(); k++) {
			const auto first = decor->items.begin() + static_cast<ptrdiff_t>(decor->groups[k]);
			const auto last = k + 1 < decor->groups.size() ? decor->items.begin() + static_cast<ptrdiff_t>(decor->groups[k + 1]) : decor->items.end();
			const uint64_t z = first->key >> 48;
			const uint64_t yLow = static_cast<uint64_t>(std::clamp(low, -0x800000, 0x7fffff) + 0x800000);
			const uint64_t yHigh = static_cast<uint64_t>(std::clamp(high, -0x800000, 0x7fffff) + 0x800000);
			const auto from = std::lower_bound(first, last, (z << 48) | (yLow << 24), less);
			const auto to = std::lower_bound(from, last, (z << 48) | ((yHigh + 1) << 24), less);
			if (from == to) continue;
			g_decorRanges.emplace_back(static_cast<size_t>(from - decor->items.begin()), static_cast<size_t>(to - decor->items.begin()));
			decorCount += static_cast<size_t>(to - from);
		}
	}
	try {
		scene->sprites.reserve(g_order.size() + decorCount);
	}
	catch (const std::bad_alloc &) {
		return nullptr;
	}
	size_t i = 0, r = 0, j = g_decorRanges.empty() ? 0 : g_decorRanges[0].first, decorDrawn = 0;
	while (i < g_order.size() || r < g_decorRanges.size()) {
		if (r >= g_decorRanges.size() || (i < g_order.size() && g_order[i].first <= decor->items[j].key)) {
			scene->sprites.push_back(g_items[g_order[i].second]);
			i++;
			continue;
		}
		const DecorItem &d = decor->items[j++];
		if (j >= g_decorRanges[r].second && ++r < g_decorRanges.size()) j = g_decorRanges[r].first;
		if (d.px < view[0] - decorMargin || d.px > view[2] + decorMargin || d.py < view[1] - decorMargin || d.py > view[3] + decorMargin) continue;
		LookDecor(c, d.kind, serial);
		const DecorLook &look = DecorNow(c, d, serial)[d.layer];
		if (!look.there) continue;
		WorldSprite s = look.sprite;
		s.x += d.px;
		s.y += d.py;
		if (!Touches(s, view)) continue;
		scene->sprites.push_back(s);
		decorDrawn++;
	}
	g_report.drawn += drawn;
	g_report.decor += decorDrawn;
	PlaceIcons(map, *scene, scene->icons);
	scene->missing += static_cast<int>(g_report.decorMissing - decorMissingBefore) + (decor ? 0 : 1);
	g_report.reading += readAt - t0;
	g_report.placing += placedAt - readAt;
	Note(Now() - t0, *scene);
	return scene;
}

void WorldObjectsForget()
{
	g_decor.reset();
	g_decorBuild = DecorBuild();
	g_objectKinds.clear();
	std::fill(std::begin(g_knownKinds), std::end(g_knownKinds), KnownKind());
	g_classKinds.clear();
	memset(g_decorLooked, 0, sizeof(g_decorLooked));
	for (DecorMove &m : g_decorMoves) m = DecorMove();
	g_parts.clear();
	g_objs.clear();
	g_looked.clear();
	g_seen = Context();
	g_viewers.clear();
	g_eyes = Eyes();
	g_stored.clear();
	g_carriers.clear();
	g_footprints.clear();
	g_zones.clear();
	g_zonesAt = 0;
	g_dots.reset();
	g_owned.clear();
	g_unresolved.clear();
	g_entities.clear();
	g_sheets.clear();
	g_sheetsFirst.clear();
	WorldSpritesForget();
}
