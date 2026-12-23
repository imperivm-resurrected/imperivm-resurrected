// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/routedots.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <tuple>
#include <utility>
#include <vector>

#include "addr/state.h"
#include "addr/world.h"
#include "core/config.h"

namespace {
typedef void(__fastcall *Invalidate_t)(void *mgr, void *edx, int *rect);

const float kRim = 1;
std::shared_ptr<const std::vector<UnitRoute>> g_routes;
// In projected pixels, by height: what is in a part of the view is found at once.
std::vector<RouteDot> g_dots;
float g_reach = 0;

auto Key(const RouteDot &d) { return std::make_tuple(d.y, d.x, d.r, d.arrow, d.angle); }
bool Before(const RouteDot &a, const RouteDot &b) { return Key(a) < Key(b); }

void PaintAgain(const std::vector<RouteDot> &dots)
{
	void *view = *reinterpret_cast<void **>(addr::kVisibleMgr);
	if (!view) return;
	for (const RouteDot &d : dots) {
		const float m = RouteDotReach(d, kRim);
		int rect[4] = {static_cast<int>(std::floor(d.x - m)), static_cast<int>(std::floor(d.y - m)), static_cast<int>(std::ceil(d.x + m)),
			static_cast<int>(std::ceil(d.y + m))};
		reinterpret_cast<Invalidate_t>(addr::kVisibleMgrInvalidateRect)(view, nullptr, rect);
	}
}

template <class Each> void DotsIn(int x0, int y0, int x1, int y1, const Each &each)
{
	const auto from = std::lower_bound(g_dots.begin(), g_dots.end(), y0 - g_reach, [](const RouteDot &d, float y) { return d.y < y; });
	for (auto d = from; d != g_dots.end() && d->y <= y1 + g_reach; ++d) {
		if (d->x >= x0 - g_reach && d->x <= x1 + g_reach && !each(*d)) return;
	}
}

uint16_t Mixed(uint16_t was, float body, float dark)
{
	const float kept = 1 - body - dark;
	const auto part = [&](int shift, int rgbShift) {
		const float to = static_cast<float>(kRouteDotRgb >> rgbShift & 0xff) * 31 / 255;
		return static_cast<uint16_t>(std::clamp(static_cast<int>((was >> shift & 31) * kept + to * body + 0.5f), 0, 31) << shift);
	};
	return static_cast<uint16_t>((was & 0x8000) | part(10, 16) | part(5, 8) | part(0, 0));
}
}

void ClassicRoutesSet(std::shared_ptr<const std::vector<UnitRoute>> routes)
{
	if (routes == g_routes) return;
	g_routes = std::move(routes);
	std::vector<RouteDot> dots;
	RouteDotView view;
	view.endsOnly = GetConfig().unitRoutes == kUnitRoutesEnds;
	if (g_routes) dots = LayRouteDots(*g_routes, view);
	// By half pixels: the ground under the first stretch is sampled from where the unit is now, and its dots would tremble.
	for (RouteDot &d : dots) {
		d.x = std::floor(d.x * 2 + 0.5f) / 2;
		d.y = std::floor(d.y * 2 + 0.5f) / 2;
	}
	std::sort(dots.begin(), dots.end(), Before);
	std::vector<RouteDot> changed;
	std::set_symmetric_difference(g_dots.begin(), g_dots.end(), dots.begin(), dots.end(), std::back_inserter(changed), Before);
	g_dots = std::move(dots);
	g_reach = 0;
	for (const RouteDot &d : g_dots) g_reach = std::max(g_reach, RouteDotReach(d, kRim));
	PaintAgain(changed);
}

void ClassicRoutesForget()
{
	g_routes.reset();
	g_dots.clear();
}

std::shared_ptr<const std::vector<UnitRoute>> ClassicRoutes() { return g_routes; }

bool ClassicRoutesShown() { return !g_dots.empty(); }

bool ClassicRoutesIn(int x0, int y0, int x1, int y1)
{
	bool any = false;
	DotsIn(x0, y0, x1, y1, [&](const RouteDot &) { return !(any = true); });
	return any;
}

void ClassicRoutesPaint(const std::vector<uint16_t *> &rows, int x0, int y0, int x1, int y1, int originX, int originY)
{
	DotsIn(x0 - originX, y0 - originY, x1 - originX, y1 - originY, [&](const RouteDot &d) {
		const float cx = d.x + originX, cy = d.y + originY, m = RouteDotReach(d, kRim);
		const int left = std::max(x0, static_cast<int>(std::floor(cx - m))), right = std::min(x1, static_cast<int>(std::ceil(cx + m)));
		const int top = std::max(y0, static_cast<int>(std::floor(cy - m))), bottom = std::min(y1, static_cast<int>(std::ceil(cy + m)));
		for (int y = top; y <= bottom; y++) {
			uint16_t *row = rows[static_cast<size_t>(y) - y0];
			for (int x = left; row && x <= right; x++) {
				float body = 0, dark = 0;
				RouteDotCover(d, kRim, x + 0.5f - cx, y + 0.5f - cy, body, dark);
				if (body + dark > 0) row[x] = Mixed(row[x], body, dark);
			}
		}
		return true;
	});
}
