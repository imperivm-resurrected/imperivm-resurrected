// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

// Where the minimap goes: the whole map, small, in the bottom right corner of the map view, with its frame. Nothing here touches the game.
// What it shows is read by game/worldobjects.h, drawn by app/worldgpu.h and answers to the mouse in game/worldzoom.h, all three with the one
// place found here.

// A rectangle in the game's logical pixels, exclusive.
struct MinimapBox {
	int left = 0, top = 0, right = 0, bottom = 0;
	bool Has(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
	int W() const { return right - left; }
	int H() const { return bottom - top; }
};

struct MinimapPlace {
	bool on = false;
	// With its frame, and the map alone.
	MinimapBox outer, inner;
	// The map's bounds, in projected pixels, and how many logical pixels one of them takes.
	float bounds[4] = {};
	float z = 0;

	// The projected point under (x, y), kept in the map.
	void ToWorld(int x, int y, float &wx, float &wy) const
	{
		const float px = (static_cast<float>(x - inner.left) + 0.5f) / static_cast<float>((std::max)(1, inner.W()));
		const float py = (static_cast<float>(y - inner.top) + 0.5f) / static_cast<float>((std::max)(1, inner.H()));
		wx = bounds[0] + std::clamp(px, 0.0f, 1.0f) * (bounds[2] - bounds[0]);
		wy = bounds[1] + std::clamp(py, 0.0f, 1.0f) * (bounds[3] - bounds[1]);
	}
};

// How wide it is in the game's design size, a map view of 1920 x 946; larger views keep its share of them. A smaller view, or a tall map,
// gets no more than these parts of it. All of it times the size the player has it at.
constexpr float kMinimapWide = 300, kMinimapViewW = 1920, kMinimapViewH = 946, kMinimapMostW = 0.18f, kMinimapMostH = 0.27f;
constexpr float kMinimapSizes[] = {1.0f, 1.25f, 1.5f};
constexpr int kMinimapSizeCount = 3;
// The frame, and what is left free round it: the edge of the screen scrolls the map.
constexpr float kMinimapFrame = 4, kMinimapGap = 8;
// Its place, as so many parts of the way it may go across the view and down it: the bottom right corner until the player moves it.
constexpr int kMinimapSpotParts = 10000;
// Left this near an edge it goes to it.
constexpr float kMinimapSnap = 14;
// How large the dots of the route of what is selected are on it, for those over the land.
constexpr float kMinimapRoutePx = 0.75f;

struct MinimapSpot {
	int x = kMinimapSpotParts, y = kMinimapSpotParts;
};

inline float MinimapScale(const MinimapBox &view)
{
	return (std::max)(1.0f, (std::min)(static_cast<float>(view.W()) / kMinimapViewW, static_cast<float>(view.H()) / kMinimapViewH));
}

// In the map view `view`, for a map of these bounds (projected, exclusive).
inline MinimapPlace PlaceMinimap(const MinimapBox &view, const MinimapBox &bounds, int size = 0, MinimapSpot spot = {})
{
	MinimapPlace m;
	if (view.W() < 320 || view.H() < 240 || bounds.W() <= 0 || bounds.H() <= 0) return m;
	const float vw = static_cast<float>(view.W()), vh = static_cast<float>(view.H()), bw = static_cast<float>(bounds.W()), bh = static_cast<float>(bounds.H());
	const float large = MinimapScale(view), times = kMinimapSizes[std::clamp(size, 0, kMinimapSizeCount - 1)];
	const float w = times * (std::min)({kMinimapWide * large, kMinimapMostW * vw, kMinimapMostH * vh * bw / bh});
	const int iw = (std::max)(1, static_cast<int>(std::lround(w))), ih = (std::max)(1, static_cast<int>(std::lround(w * bh / bw)));
	const int frame = static_cast<int>(std::lround(kMinimapFrame * large)), gap = static_cast<int>(std::lround(kMinimapGap * large));
	const int ow = iw + 2 * frame, oh = ih + 2 * frame;
	const auto along = [](int from, int to, int part) {
		return from + static_cast<int>(std::lround(static_cast<double>((std::max)(0, to - from)) * std::clamp(part, 0, kMinimapSpotParts) / kMinimapSpotParts));
	};
	m.on = true;
	m.outer.left = along(view.left + gap, view.right - gap - ow, spot.x);
	m.outer.top = along(view.top + gap, view.bottom - gap - oh, spot.y);
	m.outer.right = m.outer.left + ow;
	m.outer.bottom = m.outer.top + oh;
	m.inner = {m.outer.left + frame, m.outer.top + frame, m.outer.right - frame, m.outer.bottom - frame};
	m.bounds[0] = static_cast<float>(bounds.left);
	m.bounds[1] = static_cast<float>(bounds.top);
	m.bounds[2] = static_cast<float>(bounds.right);
	m.bounds[3] = static_cast<float>(bounds.bottom);
	m.z = static_cast<float>(iw) / bw;
	return m;
}

// The spot that puts the corner of one of this size (its frame counted) at (left, top), or on the edge it is near.
inline MinimapSpot MinimapSpotAt(const MinimapBox &view, const MinimapBox &outer, int left, int top)
{
	const float large = MinimapScale(view);
	const int gap = static_cast<int>(std::lround(kMinimapGap * large)), snap = static_cast<int>(std::lround(kMinimapSnap * large));
	const auto part = [snap](int from, int to, int at) {
		if (to <= from || at >= to - snap) return kMinimapSpotParts;
		if (at <= from + snap) return 0;
		return static_cast<int>(std::lround(static_cast<double>(at - from) * kMinimapSpotParts / (to - from)));
	};
	return {part(view.left + gap, view.right - gap - outer.W(), left), part(view.top + gap, view.bottom - gap - outer.H(), top)};
}

// How far up something of w x h in the bottom right corner of the view goes not to be under the minimap: 0 when it is not there, or when
// there is no room over it.
inline int MinimapClears(const MinimapBox &view, const MinimapBox &outer, int w, int h, int gap)
{
	if (outer.right <= view.right - w || outer.bottom <= view.bottom - h || outer.top - gap - h < view.top) return 0;
	return view.bottom - outer.top + gap;
}

// What it marks, in its owner's colour: soldiers as dots, and heroes and settlements as shapes of their own (a triangle; a castle, a tower, a
// house, and a lozenge for the rest: caves, altars, ruins).
enum : uint8_t { kDotUnit = 0, kDotHero = 1, kDotPlace = 2, kDotVillage = 3, kDotFort = 4, kDotCity = 5 };

// The notices of the game it tells apart. The rest (a hero that goes up a level, soldiers ready) are no reason to look at it.
enum : uint8_t { kAlertNone = 0, kAlertAttack = 1, kAlertHunger = 2, kAlertPing = 3 };
// By the notice's name in data/vxnotifications.xml. What is taken is told by its mark.
uint8_t MinimapAlertOf(const char *notice);

// These two paint over `px` (0xAARRGGBB with its colour premultiplied, `pw` x `ph`), `unit` pixels for each one of the design size.
// The mark of a settlement or of a hero, with its middle at (cx, cy), and how far from there it reaches with its rim. Nobody's are smaller and
// let the land through.
void PutMinimapMark(std::vector<uint32_t> &px, int pw, int ph, float cx, float cy, uint8_t kind, float unit, uint32_t rgb, bool nobody = false);
int MinimapMarkReach(float unit);
// A supply route: a thin line.
void PutMinimapRoute(std::vector<uint32_t> &px, int pw, int ph, float ax, float ay, float bx, float by, float unit, uint32_t rgb);
