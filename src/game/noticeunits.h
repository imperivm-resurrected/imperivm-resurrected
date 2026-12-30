// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Which soldier carries the icon of a notice about units (an army that starves, units under attack). The game puts it at the average of their
// places, which may be empty ground. The idea of holding it over a soldier comes from Imperivm Liga Steam (JoiKKo).
constexpr uint16_t kNoUnit = 0xffff;

// A unit of a notice that is in the scene: its projected point, its health bar's row from it, and the way to where it was a scene before.
struct NoticeUnit {
	uint16_t handle = kNoUnit;
	// The hero it follows, itself for a hero, kNoUnit for none.
	uint16_t leader = kNoUnit;
	int x = 0, y = 0, barY = 0;
	int16_t backX = 0, backY = 0;
};

// The one nearest to the middle of them all; `kept`, which carried it before, for as long as it is not much further, or the icon would jump
// from one to another as they walk.
inline const NoticeUnit *NoticeCarrier(const std::vector<NoticeUnit> &units, uint16_t kept)
{
	const double slack = 160;
	if (units.empty()) return nullptr;
	double cx = 0, cy = 0;
	for (const NoticeUnit &u : units) {
		cx += u.x;
		cy += u.y;
	}
	cx /= static_cast<double>(units.size());
	cy /= static_cast<double>(units.size());
	const auto away = [&](const NoticeUnit &u) { return std::hypot(u.x - cx, u.y - cy); };
	const NoticeUnit *best = nullptr, *before = nullptr;
	for (const NoticeUnit &u : units) {
		if (kept != kNoUnit && u.handle == kept) before = &u;
		if (!best || away(u) < away(*best) || (away(u) == away(*best) && u.handle < best->handle)) best = &u;
	}
	return before && away(*before) <= away(*best) + slack ? before : best;
}

// The units of each army apart: those of a hero together, those without one together.
inline std::vector<std::vector<NoticeUnit>> NoticeArmies(const std::vector<NoticeUnit> &units)
{
	std::vector<std::vector<NoticeUnit>> armies;
	for (const NoticeUnit &u : units) {
		const auto it = std::find_if(armies.begin(), armies.end(), [&](const std::vector<NoticeUnit> &a) { return a.front().leader == u.leader; });
		if (it == armies.end()) armies.push_back({u});
		else it->push_back(u);
	}
	return armies;
}
