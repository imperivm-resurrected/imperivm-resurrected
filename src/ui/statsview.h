// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <map>
#include <vector>

#include "game/gamestats.h"
#include "ui/linechart.h"
#include "ui/uikit.h"

namespace ui {

// The statistics of a game: its board with who was ahead at each moment, and the figures of every player or team by their kind with the
// chart of how each got there. The same at the end of a game and wherever a finished one is opened (ui/gamepage.h).
enum StatsViewKind { kViewBoard, kViewCombat, kViewArmy, kViewConquest };
struct StatsFilters {
	int view = kViewBoard, metric = 0;
	bool teams = false;
	// The players without their line in the charts, by their index.
	uint32_t hidden = 0;
	bool sortAscending = false;
	ChartView chart;
};
struct StatsPane {
	int x = 0, y = 0, w = 0, h = 0;
	const StatsSnapshot *data = nullptr;
	// Only these, by their index; every one when empty.
	std::vector<int> only;
	// The Steam accounts that are known, by the same index; a click on their names is `steam` with it.
	const std::map<int, uint64_t> *ids = nullptr;
	int steam = 0;
	// The hits of the titles of its board, for ui/tableview.h.
	int table = 0;
	const StatsFilters *filters = nullptr;
	// Its hits: the argument goes to StatsViewPress.
	int action = 0;
	int mx = 0, my = 0;
	// With the type of the full screens, which is larger than the windows'.
	bool screen = false;
	BYTE card = 72, highlight = 80;
};
void PaintStatsView(Painter &p, const StatsPane &s);
void StatsViewPress(StatsFilters &f, int arg, const RECT &hit, int mouseX);
// The end of a drag over its chart.
void StatsViewRelease(StatsFilters &f, const StatsSnapshot *data, const std::vector<int> &only, int mouseX);

}
