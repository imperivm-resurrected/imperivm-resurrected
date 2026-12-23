// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>

#include "game/worldcam.h"

namespace {
const float kBounds[4] = {0, 0, 16000, 8000};
const float kW = 1600, kH = 900, kMin = 0.1f;

int64_t Ms(double ms)
{
	LARGE_INTEGER f;
	QueryPerformanceFrequency(&f);
	return static_cast<int64_t>(ms * static_cast<double>(f.QuadPart) / 1000.0);
}

void Start(float cx, float cy, int64_t now) { WorldCamStart(kW / 2, kH / 2, kW, kH, cx, cy, kMin, 4, kBounds, now); }

// The notches of a fast turn, `every` ms apart, the mouse moving `slip` pixels at each.
int64_t Turn(float lx, float ly, float by, int notches, double every, float slip, int64_t now)
{
	for (int i = 0; i < notches; i++) {
		WorldCamZoomAt(lx + slip * i, ly, std::clamp(WorldCamTarget() * by, kMin, 1.0f), now);
		now += Ms(every);
	}
	return now;
}

// Out to the whole map and back in, fast: the camera ends where it began, also beside the map's edges.
void OutAndBack()
{
	const float places[][2] = {{8000, 4000}, {1000, 600}, {15000, 7400}, {2500, 7000}};
	const float cursors[][2] = {{800, 450}, {100, 80}, {1500, 850}, {1300, 200}};
	for (const auto &at : places) {
		for (const auto &c : cursors) {
			int64_t now = WorldCamNow();
			Start(at[0], at[1], now);
			const WorldCamSample before = WorldCamAt(now);
			now = Turn(c[0], c[1], 0.8f, 12, 12, 1, now);
			now = Turn(c[0], c[1], 1.25f, 12, 12, 1, now);
			const WorldCamSample after = WorldCamAt(now + Ms(1000));
			CHECK(std::fabs(after.z - 1) < 0.001f);
			CHECK(std::fabs(after.cx - before.cx) < 1 && std::fabs(after.cy - before.cy) < 1);
		}
	}
}

// From the whole map to a place, at once: z = 1 with the place in the middle, or as near as the map's edge lets it.
void ToPlace()
{
	const float places[][4] = {{5000, 3000, 5000, 3000}, {100, 50, 800, 450}, {15900, 7900, 15200, 7550}};
	for (const auto &p : places) {
		const int64_t now = WorldCamNow();
		Start(8000, 4000, now);
		WorldCamZoomNow(800, 450, kMin, now);
		WorldCamRestore(p[0], p[1], 1, now);
		CHECK(WorldCamTarget() == 1);
		for (int ms : {0, 10, 1500}) {
			const WorldCamSample s = WorldCamAt(now + Ms(ms));
			CHECK(s.z == 1 && std::fabs(s.cx - p[2]) < 0.5f && std::fabs(s.cy - p[3]) < 0.5f);
		}
	}
}

// The whole map, asked for from any place: in the middle of the view, with as much around it on each side.
void WholeMap()
{
	const float places[][2] = {{8000, 4000}, {900, 500}, {15100, 7500}};
	for (const auto &p : places) {
		const int64_t now = WorldCamNow();
		Start(p[0], p[1], now);
		WorldCamRestore((kBounds[0] + kBounds[2]) / 2, (kBounds[1] + kBounds[3]) / 2, kMin * 0.9f, now);
		const WorldCamSample s = WorldCamAt(now);
		CHECK(s.z == kMin && s.cx == 8000 && s.cy == 4000);
	}
}

// All of the map in view: nothing moves it, not even while it glides out there. Along the axis that still does not fit it goes on moving, and
// back in the point under the cursor is the one it was.
void NowhereToGo()
{
	int64_t now = WorldCamNow();
	Start(3000, 2000, now);
	WorldCamRestore(3000, 2000, kMin * 0.9f, now);
	const float moves[][2] = {{5000, 0}, {-5000, 0}, {0, 3000}, {0, -3000}};
	for (const auto &m : moves) {
		WorldCamPan(m[0], m[1], now);
		WorldCamSample s = WorldCamAt(now);
		CHECK(s.cx == 8000 && s.cy == 4000);
		WorldCamGlideTo(8000 + m[0], 4000 + m[1], now);
		s = WorldCamAt(now + Ms(20));
		CHECK(s.cx == 8000 && s.cy == 4000);
		WorldCamJump(8000 + m[0], 4000 + m[1], now);
		s = WorldCamAt(now);
		CHECK(s.cx == 8000 && s.cy == 4000);
	}
	// 8000 high fits in 900 / 0.11 and 16000 wide does not in 1600 / 0.11.
	WorldCamRestore(8000, 4000, 0.11f, now);
	WorldCamPan(300, 300, now);
	CHECK(std::fabs(WorldCamAt(now).cx - 8300) < 1 && WorldCamAt(now).cy == 4000);
	float wx, wy, x, y;
	WorldCamRestore(8000, 4000, kMin, now);
	WorldCamToWorld(WorldCamAt(now), 700, 500, wx, wy);
	WorldCamZoomAt(700, 500, 1, now);
	WorldCamToWorld(WorldCamAt(now + Ms(1000)), 700, 500, x, y);
	CHECK(std::fabs(x - wx) < 0.5f && std::fabs(y - wy) < 0.5f);
}

// Away from the edges the point under the cursor does not move while it zooms.
void Anchor()
{
	int64_t now = WorldCamNow();
	Start(8000, 4000, now);
	float wx, wy, x, y;
	WorldCamToWorld(WorldCamAt(now), 1100, 300, wx, wy);
	for (int i = 0; i < 5; i++) {
		WorldCamZoomAt(1100, 300, WorldCamTarget() * 0.8f, now);
		for (int k = 0; k < 4; k++) {
			now += Ms(5);
			WorldCamToWorld(WorldCamAt(now), 1100, 300, x, y);
			CHECK(std::fabs(x - wx) < 0.5f && std::fabs(y - wy) < 0.5f);
		}
	}
}

// A turn is over when the mouse goes elsewhere or the camera is moved: the next one takes what is under the cursor then.
void NewTurn()
{
	int64_t now = WorldCamNow();
	Start(8000, 4000, now);
	now = Turn(800, 450, 0.8f, 2, 12, 0, now) + Ms(500);
	WorldCamPan(500, 0, now);
	float wx, wy, x, y;
	WorldCamToWorld(WorldCamAt(now), 1000, 450, wx, wy);
	WorldCamZoomAt(1000, 450, 1, now);
	WorldCamToWorld(WorldCamAt(now + Ms(1000)), 1000, 450, x, y);
	CHECK(std::fabs(x - wx) < 0.5f && std::fabs(y - wy) < 0.5f);
}

void AtOnce()
{
	const int64_t now = WorldCamNow();
	Start(3000, 2000, now);
	WorldCamZoomNow(kW / 2, kH / 2, kMin, now);
	CHECK(WorldCamAt(now).z == kMin);
	CHECK(WorldCamSettled(now));
	float wx, wy, x, y;
	WorldCamToWorld(WorldCamAt(now), 600, 400, wx, wy);
	WorldCamZoomNow(600, 400, 1, now);
	const WorldCamSample s = WorldCamAt(now), later = WorldCamAt(now + Ms(300));
	WorldCamToWorld(s, 600, 400, x, y);
	CHECK(s.z == 1);
	CHECK(std::fabs(x - wx) < 0.5f && std::fabs(y - wy) < 0.5f);
	CHECK(std::fabs(s.cx - later.cx) < 0.01f && std::fabs(s.cy - later.cy) < 0.01f);
}

// Every step moves the camera at any speed, and whatever the z a turn starts from, it ends on the game's own when it goes through it.
void WheelSpeed()
{
	CHECK(std::fabs(WorldCamWheelTarget(0.5f, -1, 100) - 0.4f) < 1e-4f);
	for (int speed = 50; speed <= 200; speed++) {
		for (float start = 0.06f; start < 1; start *= 1.013f) {
			float z = start;
			bool own = false;
			for (int i = 0; i < 80 && z < 4; i++) {
				const float to = WorldCamWheelTarget(z, 1, speed);
				CHECK(to > z * 1.03f || (to == 1 && z < 1));
				z = to;
				own = own || z == 1;
			}
			CHECK(own && z >= 4);
			own = false;
			for (int i = 0; i < 80 && z > start; i++) {
				const float to = WorldCamWheelTarget(z, -1, speed);
				CHECK(to < z * 0.97f || (to == 1 && z > 1));
				z = to;
				own = own || z == 1;
			}
			CHECK(own && z <= start);
		}
	}
	CHECK(WorldCamWheelTarget(0.5f, 1, 200) > WorldCamWheelTarget(0.5f, 1, 100) && WorldCamWheelTarget(0.5f, 1, 100) > WorldCamWheelTarget(0.5f, 1, 50));
}

// What a spectator gets of it: the centre, the z it goes to, and the rectangle the points of the screen are taken from.
void Watched()
{
	const int64_t now = WorldCamNow();
	WorldCamStop();
	int x = 0, y = 0, zoom = 0, shown[4] = {};
	CHECK(!WorldCamView(now, x, y, zoom) && !WorldCamShown(now, shown));
	Start(8000, 4000, now);
	CHECK(WorldCamView(now, x, y, zoom) && x == 8000 && y == 4000 && zoom == 1000);
	CHECK(WorldCamShown(now, shown) && shown[0] == 7200 && shown[1] == 3550 && shown[2] == 8799 && shown[3] == 4449);
	WorldCamRestore(8000, 4000, 0.5f, now);
	CHECK(WorldCamView(now, x, y, zoom) && x == 8000 && y == 4000 && zoom == 500);
	CHECK(WorldCamShown(now, shown) && shown[0] == 6400 && shown[1] == 3100 && shown[2] == 9599 && shown[3] == 4899);
	// By the edge the centre is the one kept in the map; from the whole map what shows goes past its bounds.
	WorldCamRestore(0, 0, 1, now);
	CHECK(WorldCamView(now, x, y, zoom) && x == 800 && y == 450);
	WorldCamRestore(0, 0, 0.001f, now);
	CHECK(WorldCamView(now, x, y, zoom) && zoom == 100);
	CHECK(WorldCamShown(now, shown) && shown[1] == -500 && shown[3] == 8499);
}

// The camera of the classic way of playing: the whole map fills the view, each axis at its own scale, and any other z is as ever.
void Stretched()
{
	const int64_t now = WorldCamNow();
	const float zMin = WorldCamMapZoom(kW, kH, kBounds);
	CHECK(std::fabs(zMin - 0.1f) < 1e-6f);
	WorldCamStart(kW / 2, kH / 2, kW, kH, 3000, 2000, zMin, 4, kBounds, now, true);
	WorldCamSample s = WorldCamAt(now);
	CHECK(!s.stretched && s.zx == 1 && s.zy == 1);
	WorldCamRestore(3000, 2000, zMin, now);
	s = WorldCamAt(now);
	CHECK(s.stretched && s.cx == 8000 && s.cy == 4000 && s.zx == kW / 16000 && s.zy == kH / 8000);
	const float corners[4][4] = {{0, 0, 0, 0}, {kW, 0, 16000, 0}, {0, kH, 0, 8000}, {kW, kH, 16000, 8000}};
	float wx, wy, x, y;
	for (const auto &c : corners) {
		WorldCamToWorld(s, c[0], c[1], wx, wy);
		CHECK(std::fabs(wx - c[2]) < 0.5f && std::fabs(wy - c[3]) < 0.5f);
	}
	int shown[4] = {}, cx = 0, cy = 0, zoom = 0;
	CHECK(WorldCamShown(now, shown) && shown[0] == 0 && shown[1] == 0 && shown[2] == 15999 && shown[3] == 7999);
	CHECK(WorldCamView(now, cx, cy, zoom) && zoom == 1);
	// In to the point under the cursor.
	WorldCamToWorld(s, 1000, 300, wx, wy);
	WorldCamZoomNow(1000, 300, WorldCamNearTarget(0, 0, 100, zMin), now);
	s = WorldCamAt(now);
	WorldCamToWorld(s, 1000, 300, x, y);
	CHECK(!s.stretched && s.z == 0.5f && s.zx == s.z && s.zy == s.z && std::fabs(x - wx) < 0.5f && std::fabs(y - wy) < 0.5f);
	// Another size of the view: the whole map stays whole.
	WorldCamRestore(0, 0, 0, now);
	const float fits = WorldCamMapZoom(800, 600, kBounds);
	WorldCamSetFrame(400, 300, 800, 600, fits, kBounds, now);
	s = WorldCamAt(now);
	CHECK(s.stretched && s.zx == 800.0f / 16000 && s.zy == 600.0f / 8000);
	// A map smaller than the view is stretched too, and there the wheel never goes below the game's own z.
	const float little[4] = {0, 0, 1200, 800};
	const float least = WorldCamMapZoom(kW, kH, little);
	CHECK(least < 1 && WorldCamWholeMap(least, least) && !WorldCamWholeMap(1, least));
	CHECK(WorldCamNearTarget(1, -1, 200, least) == 1);
	WorldCamStart(kW / 2, kH / 2, kW, kH, 600, 400, least, 4, little, now, true);
	WorldCamRestore(600, 400, least, now);
	s = WorldCamAt(now);
	CHECK(s.stretched && s.Far() < 0.3f && std::fabs(s.zx - kW / 1200) < 1e-5f);
	// The wheel goes from half to twice, whatever its speed, and stops on the game's own z.
	for (int speed = 50; speed <= 200; speed += 10) {
		float z = 1;
		for (int i = 0; i < 40; i++) z = WorldCamNearTarget(z, 1, speed, zMin);
		CHECK(z == 2);
		bool own = false;
		for (int i = 0; i < 40; i++) {
			z = WorldCamNearTarget(z, -1, speed, zMin);
			own = own || z == 1;
		}
		CHECK(z == 0.5f && own);
	}
	CHECK(WorldCamNearTarget(0.6f, -9, 100, 0.52f) > 0.52f * 1.01f);
	WorldCamStop();
}
}

int main()
{
	WheelSpeed();
	OutAndBack();
	ToPlace();
	WholeMap();
	NowhereToGo();
	Anchor();
	NewTurn();
	AtOnce();
	Watched();
	Stretched();
	return test::Summary("worldcam");
}
