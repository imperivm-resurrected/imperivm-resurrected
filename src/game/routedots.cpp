// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/routedots.h"

#include <algorithm>
#include <cmath>

// The rim goes further out at the point of the arrow, as in shaders/dot.hlsl.
float RouteDotReach(const RouteDot &dot, float rim) { return dot.arrow ? dot.r * kRouteArrowTip + (rim + 1) * 3 : dot.r + rim + 1; }

// Counted back from the end of each order, so the dots stay on the land while the unit walks.
std::vector<RouteDot> LayRouteDots(const std::vector<UnitRoute> &routes, const RouteDotView &view)
{
	const float px = view.px, gap = 9 * px, clear = 14 * px, dotR = 1.7f * px, stopR = 4.2f * px, rim = RouteDotRim(view);
	std::vector<RouteDot> dots, arrows;
	if (px <= 0) return dots;
	const auto add = [&](float x, float y, float r, const UnitRoutePoint *looks) {
		RouteDot dot;
		dot.x = x;
		dot.y = y;
		dot.r = r;
		dot.arrow = view.looks && looks && (looks->lookX != 0 || looks->lookY != 0);
		if (dot.arrow) dot.angle = std::atan2(looks->lookY, looks->lookX);
		const float m = RouteDotReach(dot, rim);
		if (view.w > 0 && (x < -m || y < -m || x > view.w + m || y > view.h + m)) return;
		(dot.arrow ? arrows : dots).push_back(dot);
	};
	for (const UnitRoute &route : routes) {
		if (route.size() < 2) continue;
		const float sx = route[0].x * view.scaleX + view.left, sy = route[0].y * view.scaleY + view.top;
		float left = gap, bx = 0, by = 0;
		for (size_t i = route.size(); i-- > 0;) {
			const float ax = route[i].x * view.scaleX + view.left, ay = route[i].y * view.scaleY + view.top;
			if (i + 1 < route.size()) {
				const float dx = ax - bx, dy = ay - by, length = std::sqrt(dx * dx + dy * dy);
				for (; !view.endsOnly && left <= length && length > 0; left += gap) {
					const float x = bx + dx * left / length, y = by + dy * left / length;
					const float ox = x - sx, oy = y - sy;
					if (ox * ox + oy * oy >= clear * clear) add(x, y, dotR, nullptr);
				}
				left -= length;
			}
			if (route[i].stop) {
				add(ax, ay, stopR, &route[i]);
				left = stopR + gap;
			}
			bx = ax;
			by = ay;
		}
	}
	// No dot under an arrow: it would change its shape.
	for (const RouteDot &a : arrows) {
		const float dx = std::cos(a.angle), dy = std::sin(a.angle), reach = a.r * kRouteArrowTip, half = a.r * kRouteArrowHalf;
		dots.erase(std::remove_if(dots.begin(), dots.end(), [&](const RouteDot &d) {
			const float x = d.x - a.x, y = d.y - a.y, along = x * dx + y * dy, off = std::fabs(y * dx - x * dy), m = d.r + 2 * rim;
			return d.r < a.r && along > 0 && along < reach + m && off < half + m;
		}), dots.end());
	}
	dots.insert(dots.end(), arrows.begin(), arrows.end());
	return dots;
}

void RouteDotCover(const RouteDot &dot, float rim, float x, float y, float &body, float &dark)
{
	const float r = dot.r;
	float d = std::sqrt(x * x + y * y) - r;
	if (dot.arrow) {
		const float c = std::cos(dot.angle), s = std::sin(dot.angle), along = x * c + y * s, off = std::fabs(y * c - x * s);
		const float base = 2.1f * r, tip = kRouteArrowTip * r, half = kRouteArrowHalf * r, thin = 0.4f * r;
		const float shaft = std::max(std::max(-along, along - base - 0.5f), off - thin);
		const float n = std::hypot(half, tip - base);
		const float head = std::max(base - along, ((along - tip) * half + off * (tip - base)) / n);
		d = std::min(d, std::min(shaft, head));
	}
	body = std::clamp(0.5f - d, 0.0f, 1.0f);
	dark = 0.65f * std::clamp(rim - d + 0.5f, 0.0f, 1.0f) * (1 - body);
}
