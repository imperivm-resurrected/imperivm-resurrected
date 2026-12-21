// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "game/playerpov.h"
#include "game/respawnsites.h"

namespace povcapture {
struct Rect {
	int left = 0, top = 0, right = 0, bottom = 0;
};

inline bool Project(const Rect &from, const Rect &to, int sx, int sy, int &x, int &y)
{
	return RespawnProjectAxis(sx, from.left, from.right, to.left, to.right, x) &&
		RespawnProjectAxis(sy, from.top, from.bottom, to.top, to.bottom, y);
}

inline void AnchorCommand(const Rect &rect, int &x, int &y)
{
	if (x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom) return;
	x = (rect.left + rect.right) / 2;
	y = (rect.top + rect.bottom) / 2;
}

inline bool SamePoint(const PovPoint &a, const PovPoint &b)
{
	return a.space == b.space && a.x == b.x && a.y == b.y && a.command == b.command;
}

class Samples {
public:
	void Click(PlayerPovFrame frame)
	{
		if (frame.cursor.space != PovSpace::Hidden && pending.size() < 32) pending.push_back(std::move(frame));
	}

	void TakeClicks(std::vector<PlayerPovFrame> &out)
	{
		if (pending.empty()) return;
		lastCursor = pending.back().cursor;
		lastDrag = pending.back().dragStart;
		lastMap = pending.back().strategicMap;
		for (auto &frame : pending) out.push_back(std::move(frame));
		pending.clear();
	}

	bool PollDue(uint32_t wallMs)
	{
		if (sent && wallMs - lastPoll < 65) return false;
		lastPoll = wallMs;
		return true;
	}

	void Observe(PlayerPovFrame frame, uint16_t *handles, unsigned count, std::vector<PlayerPovFrame> &out)
	{
		std::sort(handles, handles + count);
		const auto end = std::unique(handles, handles + count);
		const bool keyframe = !sent || frame.clock - lastKeyframe >= 2000;
		frame.hasSelection = keyframe || !std::equal(handles, end, selection.begin(), selection.end());
		if (!frame.hasSelection && frame.strategicMap == lastMap && SamePoint(frame.cursor, lastCursor) && SamePoint(frame.dragStart, lastDrag)) return;
		if (frame.hasSelection) {
			selection.assign(handles, end);
			frame.selection = selection;
		}
		if (keyframe) lastKeyframe = frame.clock;
		sent = true;
		lastCursor = frame.cursor;
		lastDrag = frame.dragStart;
		lastMap = frame.strategicMap;
		out.push_back(std::move(frame));
	}

private:
	bool sent = false, lastMap = false;
	PovPoint lastCursor, lastDrag;
	std::vector<PlayerPovFrame> pending;
	std::vector<uint16_t> selection;
	uint32_t lastKeyframe = 0, lastPoll = 0;
};
}
