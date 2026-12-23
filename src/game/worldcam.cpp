// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldcam.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace {
// The glide's time constant: some 150 ms to all but arrive, as Tzar's wheel.
const double kGlideSeconds = 0.050;
// Below this the glide has ended: z is within a thousandth of its target, under a pixel at the edge of the view.
const double kSettled = 0.002;
// Steps of the wheel this close in time and, from the first one, in the screen are one turn of it.
const double kTurnSeconds = 0.6;
const float kTurnPixels = 24;
// A step of the wheel at 100 %, and how close to a whole z, as a part of it, is that z. At the slowest a step is 12 %, so it always gets away.
const float kNotch = 1.25f;
const float kSnap = 0.07f;
// The z of the wheel while the whole map has a place of its own (WorldCamNearTarget).
const float kNearLeast = 0.5f, kNearMost = 2.0f;

std::atomic<bool> g_presenterReady{false};

struct Glide {
	bool stretch = false;
	bool on = false;
	float mcx = 0, mcy = 0, mw = 0, mh = 0;
	float zMin = 1, zMax = 1;
	float bounds[4] = {};
	float zFrom = 1, zTo = 1;
	float wx = 0, wy = 0;
	float aStartX = 0, aStartY = 0, aEndX = 0, aEndY = 0;
	int64_t start = 0;
	// The turn of the wheel under way: where its first step was on the screen, and the projected point there.
	bool turn = false;
	float turnX = 0, turnY = 0, turnWx = 0, turnWy = 0;
	int64_t turnAt = 0;
};
std::mutex g_lock;
Glide g_glide;

int64_t Frequency()
{
	static const int64_t f = [] {
		LARGE_INTEGER q;
		QueryPerformanceFrequency(&q);
		return q.QuadPart > 0 ? q.QuadPart : 1;
	}();
	return f;
}

double Remaining(const Glide &g, int64_t now)
{
	const double dt = static_cast<double>(now - g.start) / static_cast<double>(Frequency());
	if (dt <= 0) return 1.0;
	const double k = std::exp(-dt / kGlideSeconds);
	return k < kSettled ? 0.0 : k;
}

// The centre along one axis kept so the bounds [lo, hi) fill a footprint of `half` each side while they can, and stay in its middle while they
// cannot: with all of it in view there is nowhere to go.
float Keep(float c, float half, float lo, float hi)
{
	const float a = lo + half, b = hi - half;
	return a <= b ? std::clamp(c, a, b) : (lo + hi) * 0.5f;
}

struct Raw {
	float z, cx, cy;
};

// With g_lock held: where the glide is, before the centre is kept in the bounds.
Raw RawLocked(const Glide &g, int64_t now)
{
	const float k = static_cast<float>(Remaining(g, now));
	Raw r;
	r.z = g.zTo + (g.zFrom - g.zTo) * k;
	const float ax = g.aEndX + (g.aStartX - g.aEndX) * k, ay = g.aEndY + (g.aStartY - g.aEndY) * k;
	r.cx = g.wx - (ax - g.mcx) / r.z;
	r.cy = g.wy - (ay - g.mcy) / r.z;
	return r;
}

// With g_lock held.
WorldCamSample SampleLocked(int64_t now)
{
	WorldCamSample s;
	const Glide &g = g_glide;
	if (!g.on) return s;
	const Raw r = RawLocked(g, now);
	s.on = true;
	s.mcx = g.mcx;
	s.mcy = g.mcy;
	s.mw = g.mw;
	s.mh = g.mh;
	s.z = s.zx = s.zy = r.z;
	s.stretched = g.stretch && WorldCamWholeMap(r.z, g.zMin);
	if (s.stretched) {
		s.zx = g.mw / (g.bounds[2] - g.bounds[0]);
		s.zy = g.mh / (g.bounds[3] - g.bounds[1]);
		s.cx = (g.bounds[0] + g.bounds[2]) * 0.5f;
		s.cy = (g.bounds[1] + g.bounds[3]) * 0.5f;
		return s;
	}
	s.cx = Keep(r.cx, 0.5f * g.mw / r.z, g.bounds[0], g.bounds[2]);
	s.cy = Keep(r.cy, 0.5f * g.mh / r.z, g.bounds[1], g.bounds[3]);
	return s;
}

// With g_lock held: W is moved so the centre now is the kept one, so a pan against the edge leaves nothing to undo.
void SettleLocked(int64_t now)
{
	Glide &g = g_glide;
	const Raw r = RawLocked(g, now);
	const WorldCamSample s = SampleLocked(now);
	g.wx += s.cx - r.cx;
	g.wy += s.cy - r.cy;
}

// With g_lock held: a new glide of the point (wx, wy) from where it is now to (ax, ay), z to zTo.
void GlideLocked(float wx, float wy, float ax, float ay, float zTo, int64_t now)
{
	Glide &g = g_glide;
	const WorldCamSample s = SampleLocked(now);
	g.zFrom = s.z;
	g.zTo = std::clamp(zTo, g.zMin, g.zMax);
	g.wx = wx;
	g.wy = wy;
	g.aStartX = s.mcx + (wx - s.cx) * s.z;
	g.aStartY = s.mcy + (wy - s.cy) * s.z;
	g.aEndX = ax;
	g.aEndY = ay;
	g.start = now;
	g.turn = false;
}

// With g_lock held.
void ZoomLocked(float lx, float ly, float zTo, int64_t now)
{
	Glide &g = g_glide;
	const bool same = g.turn && now - g.turnAt < static_cast<int64_t>(kTurnSeconds * static_cast<double>(Frequency())) &&
		std::fabs(lx - g.turnX) <= kTurnPixels && std::fabs(ly - g.turnY) <= kTurnPixels;
	if (!same) {
		const WorldCamSample s = SampleLocked(now);
		g.turnX = lx;
		g.turnY = ly;
		g.turnWx = s.cx + (lx - s.mcx) / s.zx;
		g.turnWy = s.cy + (ly - s.mcy) / s.zy;
	}
	GlideLocked(g.turnWx, g.turnWy, g.turnX, g.turnY, zTo, now);
	g.turn = true;
	g.turnAt = now;
}
}

void WorldCamSetPresenterReady(bool ready) { g_presenterReady = ready; }
bool WorldCamPresenterReady() { return g_presenterReady; }

int64_t WorldCamNow()
{
	LARGE_INTEGER q;
	QueryPerformanceCounter(&q);
	return q.QuadPart;
}

void WorldCamStart(float mcx, float mcy, float mw, float mh, float cx, float cy, float zMin, float zMax, const float *bounds, int64_t now, bool stretch)
{
	std::lock_guard<std::mutex> lock(g_lock);
	Glide g;
	g.on = true;
	g.stretch = stretch;
	g.mcx = mcx;
	g.mcy = mcy;
	g.mw = mw;
	g.mh = mh;
	g.zMin = std::min(zMin, 1.0f);
	g.zMax = std::max(zMax, 1.0f);
	std::copy(bounds, bounds + 4, g.bounds);
	g.wx = cx;
	g.wy = cy;
	g.aStartX = g.aEndX = mcx;
	g.aStartY = g.aEndY = mcy;
	g.start = now;
	g_glide = g;
}

void WorldCamRestore(float cx, float cy, float z, int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	Glide &g = g_glide;
	if (!g.on) return;
	g.turn = false;
	g.zFrom = g.zTo = std::clamp(z, g.zMin, g.zMax);
	g.wx = cx;
	g.wy = cy;
	g.aStartX = g.aEndX = g.mcx;
	g.aStartY = g.aEndY = g.mcy;
	g.start = now;
}

void WorldCamSetFrame(float mcx, float mcy, float mw, float mh, float zMin, const float *bounds, int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	Glide &g = g_glide;
	if (!g.on) return;
	const WorldCamSample s = SampleLocked(now);
	const bool whole = g.stretch && WorldCamWholeMap(g.zTo, g.zMin);
	g.turn = false;
	g.mcx = mcx;
	g.mcy = mcy;
	g.mw = mw;
	g.mh = mh;
	g.zMin = std::min(zMin, 1.0f);
	std::copy(bounds, bounds + 4, g.bounds);
	g.zFrom = g.zTo = whole ? g.zMin : std::clamp(s.z, g.zMin, g.zMax);
	g.wx = s.cx;
	g.wy = s.cy;
	g.aStartX = g.aEndX = mcx;
	g.aStartY = g.aEndY = mcy;
	g.start = now;
}

float WorldCamWheelTarget(float from, int steps, int speedPercent)
{
	const float z = from * std::pow(kNotch, static_cast<float>(steps) * static_cast<float>(speedPercent) / 100.0f);
	if ((from < 1 && z > 1) || (from > 1 && z < 1)) return 1;
	const float whole = std::round(z);
	return whole >= 1 && std::fabs(z - whole) <= kSnap * z ? whole : z;
}

float WorldCamMapZoom(float mw, float mh, const float *bounds)
{
	return std::min({0.998f, mw / (bounds[2] - bounds[0]), mh / (bounds[3] - bounds[1])});
}

bool WorldCamWholeMap(float z, float zMin)
{
	return z < 1 && z <= zMin * 1.01f;
}

float WorldCamNearTarget(float from, int steps, int speedPercent, float zMin)
{
	const float low = std::clamp(zMin * 1.1f, kNearLeast, 1.0f);
	// Past them only by following someone else's view: it stays there until it is turned back.
	if ((steps < 0 && from <= low) || (steps > 0 && from >= kNearMost)) return from;
	return std::clamp(WorldCamWheelTarget(from, steps, speedPercent), low, kNearMost);
}

void WorldCamZoomAt(float lx, float ly, float zTo, int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_glide.on) ZoomLocked(lx, ly, zTo, now);
}

void WorldCamZoomNow(float lx, float ly, float zTo, int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	Glide &g = g_glide;
	if (!g.on) return;
	g.turn = false;
	ZoomLocked(lx, ly, zTo, now);
	g.turn = false;
	g.zFrom = g.zTo;
	g.aStartX = g.aEndX;
	g.aStartY = g.aEndY;
	g.start = now - Frequency();
	SettleLocked(now);
}

void WorldCamGlideTo(float wx, float wy, int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	Glide &g = g_glide;
	if (!g.on) return;
	GlideLocked(wx, wy, g.mcx, g.mcy, g.zTo, now);
}

void WorldCamJump(float wx, float wy, int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	Glide &g = g_glide;
	if (!g.on) return;
	const WorldCamSample s = SampleLocked(now);
	// The zoom goes on as it was; the centre is there now.
	GlideLocked(wx, wy, g.mcx, g.mcy, g.zTo, now);
	g.aStartX = g.aEndX;
	g.aStartY = g.aEndY;
	g.zFrom = s.z;
	SettleLocked(now);
}

void WorldCamPan(float dx, float dy, int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	Glide &g = g_glide;
	if (!g.on) return;
	g.turn = false;
	SettleLocked(now);
	g.wx += dx;
	g.wy += dy;
	SettleLocked(now);
}

WorldCamSample WorldCamAt(int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	return SampleLocked(now);
}

float WorldCamTarget()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_glide.on ? g_glide.zTo : 1.0f;
}

bool WorldCamSettled(int64_t now)
{
	std::lock_guard<std::mutex> lock(g_lock);
	return !g_glide.on || Remaining(g_glide, now) == 0.0;
}

void WorldCamStop()
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_glide = Glide();
}

bool WorldCamView(int64_t now, int &x, int &y, int &zoom)
{
	std::lock_guard<std::mutex> lock(g_lock);
	const WorldCamSample s = SampleLocked(now);
	if (!s.on) return false;
	x = static_cast<int>(std::lround(s.cx));
	y = static_cast<int>(std::lround(s.cy));
	// Stretched, the whole map is told apart from a near z by being the farthest, whatever its own is.
	zoom = g_glide.stretch && WorldCamWholeMap(g_glide.zTo, g_glide.zMin) ? 1 : std::max(1, static_cast<int>(std::lround(g_glide.zTo * 1000)));
	return true;
}

bool WorldCamShown(int64_t now, int rect[4])
{
	const WorldCamSample s = WorldCamAt(now);
	if (!s.on || s.z <= 0) return false;
	const float hw = 0.5f * s.mw / s.zx, hh = 0.5f * s.mh / s.zy;
	rect[0] = static_cast<int>(std::lround(s.cx - hw));
	rect[1] = static_cast<int>(std::lround(s.cy - hh));
	rect[2] = std::max(rect[0], static_cast<int>(std::lround(s.cx + hw)) - 1);
	rect[3] = std::max(rect[1], static_cast<int>(std::lround(s.cy + hh)) - 1);
	return true;
}

void WorldCamToWorld(const WorldCamSample &s, float lx, float ly, float &wx, float &wy)
{
	wx = s.cx + (lx - s.mcx) / (s.zx > 0 ? s.zx : 1.0f);
	wy = s.cy + (ly - s.mcy) / (s.zy > 0 ? s.zy : 1.0f);
}
