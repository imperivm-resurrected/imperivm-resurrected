// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/minimap.h"

#include <cstring>

namespace {
// Outlines in pixels of the design size, in order, y down.
const float kCastle[][2] = {{-7, 5}, {-7, -3}, {-6, -3}, {-6, -2}, {-5, -2}, {-5, -3}, {-4, -3}, {-4, -1}, {-3, -1}, {-3, -6}, {-2, -6}, {-2, -5}, {-1, -5}, {-1, -6},
	{1, -6}, {1, -5}, {2, -5}, {2, -6}, {3, -6}, {3, -1}, {4, -1}, {4, -3}, {5, -3}, {5, -2}, {6, -2}, {6, -3}, {7, -3}, {7, 5}};
const float kTower[][2] = {{-3, 5}, {-3, -1}, {-4, -2}, {-4, -5}, {-2, -5}, {-2, -4}, {-1, -4}, {-1, -5}, {1, -5}, {1, -4}, {2, -4}, {2, -5}, {4, -5}, {4, -2}, {3, -1}, {3, 5}};
// Its roof is flat on top, not to look like a hero.
const float kHouse[][2] = {{-3, 4}, {-3, 0}, {-4, 0}, {-4, -1}, {-2, -3}, {2, -3}, {4, -1}, {4, 0}, {3, 0}, {3, 4}};
const float kLozenge[][2] = {{0, -3}, {3, 0}, {0, 3}, {-3, 0}};
// The heroes' of the strategic map (game/zoomheroes.cpp).
const float kTriangle[][2] = {{0, -5}, {4, 3}, {-4, 3}};
const int kMostCorners = 32, kMarkReach = 8;
const float kMarkRim = 1.0f, kDoorDark = 0.85f, kLitTop = 0.25f, kNobodySize = 0.7f, kNobodyStrong = 0.7f;

struct Outline {
	const float (*at)[2];
	int count;
	// How far down its door goes, from y 2; 0 for none.
	float door;
};
template <int N>
constexpr Outline Of(const float (&at)[N][2], float door = 0)
{
	static_assert(N <= kMostCorners);
	return {at, N, door};
}

Outline OutlineOf(uint8_t kind)
{
	switch (kind) {
	case kDotCity: return Of(kCastle, 5);
	case kDotFort: return Of(kTower, 5);
	case kDotVillage: return Of(kHouse, 4);
	case kDotHero: return Of(kTriangle);
	default: return Of(kLozenge);
	}
}

const float kRouteWide = 0.6f, kRouteStrong = 0.85f, kRouteEdge = 0.45f;

float ToSegment(float x, float y, float ax, float ay, float bx, float by)
{
	const float ex = bx - ax, ey = by - ay, wx = x - ax, wy = y - ay, all = ex * ex + ey * ey;
	const float t = all > 0 ? std::clamp((wx * ex + wy * ey) / all, 0.0f, 1.0f) : 0.0f;
	return std::hypot(wx - ex * t, wy - ey * t);
}

// How far (x, y) is from the outline, less than 0 inside.
float ToOutline(const float (*at)[2], int count, float x, float y)
{
	float d = 1e9f;
	bool inside = false;
	for (int i = 0, j = count - 1; i < count; j = i++) {
		d = (std::min)(d, ToSegment(x, y, at[j][0], at[j][1], at[i][0], at[i][1]));
		if ((at[i][1] > y) != (at[j][1] > y) && x < (at[j][0] - at[i][0]) * (y - at[i][1]) / (at[j][1] - at[i][1]) + at[i][0]) inside = !inside;
	}
	return inside ? -d : d;
}

float Covered(float distance) { return std::clamp(0.5f - distance, 0.0f, 1.0f); }

// `color` (R, G, B, not premultiplied) over the pixel, as much as `cover`.
void Over(uint32_t &px, const float *color, float cover)
{
	if (cover <= 0) return;
	const float left = 1 - cover;
	const auto part = [&](int shift, float c) { return static_cast<uint32_t>(std::clamp(c * cover + static_cast<float>(px >> shift & 255) * left + 0.5f, 0.0f, 255.0f)) << shift; };
	px = part(24, 255) | part(16, color[0]) | part(8, color[1]) | part(0, color[2]);
}

// The pixels of the picture within `reach` of the box, as fn(pixel, x, y) with the point at its middle.
template <class F>
void EachPixel(std::vector<uint32_t> &px, int pw, int ph, float left, float top, float right, float bottom, float reach, F fn)
{
	const int x0 = (std::max)(0, static_cast<int>(std::floor(left - reach))), x1 = (std::min)(pw, static_cast<int>(std::ceil(right + reach)) + 1);
	const int y0 = (std::max)(0, static_cast<int>(std::floor(top - reach))), y1 = (std::min)(ph, static_cast<int>(std::ceil(bottom + reach)) + 1);
	for (int y = y0; y < y1; y++) {
		for (int x = x0; x < x1; x++) fn(px[static_cast<size_t>(y) * pw + x], static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
	}
}
}

uint8_t MinimapAlertOf(const char *notice)
{
	if (!strcmp(notice, "unit attacked") || !strcmp(notice, "building attacked")) return kAlertAttack;
	if (!strcmp(notice, "army starving")) return kAlertHunger;
	if (!strcmp(notice, "location message") || !strncmp(notice, "mod ping ", 9)) return kAlertPing;
	return kAlertNone;
}

int MinimapMarkReach(float unit) { return static_cast<int>(std::ceil(kMarkReach * unit + (std::max)(1.0f, kMarkRim * unit))) + 1; }

void PutMinimapMark(std::vector<uint32_t> &px, int pw, int ph, float cx, float cy, uint8_t kind, float unit, uint32_t rgb, bool nobody)
{
	const Outline shape = OutlineOf(kind);
	const float size = nobody ? kNobodySize * unit : unit, strong = nobody ? kNobodyStrong : 1.0f, rim = (std::max)(1.0f, kMarkRim * unit);
	float at[kMostCorners][2], reach = 0;
	for (int i = 0; i < shape.count; i++) {
		at[i][0] = cx + shape.at[i][0] * size;
		at[i][1] = cy + shape.at[i][1] * size;
		reach = (std::max)({reach, std::fabs(at[i][0] - cx), std::fabs(at[i][1] - cy)});
	}
	const float black[3] = {}, dark[3] = {20, 16, 12};
	float body[3], lit[3];
	for (int k = 0; k < 3; k++) {
		body[k] = static_cast<float>(rgb >> (16 - 8 * k) & 255);
		lit[k] = body[k] + (255 - body[k]) * kLitTop;
	}
	EachPixel(px, pw, ph, cx - reach, cy - reach, cx + reach, cy + reach, rim + 1, [&](uint32_t &p, float x, float y) {
		const float d = ToOutline(at, shape.count, x, y);
		Over(p, black, strong * Covered(d - rim));
		Over(p, y < cy ? lit : body, strong * Covered(d));
		if (shape.door > 0 && !nobody) Over(p, dark, kDoorDark * Covered((std::max)({std::fabs(x - cx) - size, cy + 2 * size - y, y - cy - shape.door * size})));
	});
}

void PutMinimapRoute(std::vector<uint32_t> &px, int pw, int ph, float ax, float ay, float bx, float by, float unit, uint32_t rgb)
{
	const float half = (std::max)(0.5f, kRouteWide * unit), edge = (std::max)(1.0f, 0.8f * unit);
	const float black[3] = {}, color[3] = {static_cast<float>(rgb >> 16 & 255), static_cast<float>(rgb >> 8 & 255), static_cast<float>(rgb & 255)};
	EachPixel(px, pw, ph, (std::min)(ax, bx), (std::min)(ay, by), (std::max)(ax, bx), (std::max)(ay, by), half + edge + 1, [&](uint32_t &p, float x, float y) {
		const float d = ToSegment(x, y, ax, ay, bx, by);
		Over(p, black, kRouteEdge * Covered(d - half - edge));
		Over(p, color, kRouteStrong * Covered(d - half));
	});
}
