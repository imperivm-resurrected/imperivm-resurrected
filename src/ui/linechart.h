// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/statshistory.h"
#include "ui/uikit.h"

namespace ui {

// The one chart of the mod: a line for each series over its own axis, the values under the mouse, and a drag over it to see a part of it
// closer. The statistics of a game draw it over the game's time, a player's over their games or the days of the season.
struct ChartPoint {
	int64_t at = 0;
	int value = 0;
};
struct ChartSeries {
	std::string name;
	COLORREF color = 0;
	// Drawn wider and over the others.
	bool thick = false;
	std::vector<ChartPoint> points;
	// What happened at a moment of it, as a lozenge.
	std::vector<ChartPoint> marks;
};
using ChartSpan = StatsWindow;
// What a screen keeps of its chart: the part of it shown (none: all), and where a selection under way began, in pixels of the screen.
struct ChartView {
	ChartSpan zoom;
	int dragX = -1, left = 0, right = 0;
	bool Dragging() const { return dragX >= 0; }
};
struct ChartSpec {
	int x = 0, y = 0, w = 0, h = 0;
	// The whole of it, and what a drag cannot go under.
	ChartSpan limits;
	int64_t minSpan = 1;
	const ChartView *view = nullptr;
	// The hit over the plot: the screen hands its press to ChartPress and its release to ChartRelease.
	int action = 0, arg = 0;
	std::function<std::string(int64_t)> atText;
	std::function<std::string(int)> valueText;
	// The value of a series at a moment is the last one before it; without this, only the points themselves are values.
	bool holds = true;
	// The axis starts at zero; without this, around the values.
	bool fromZero = true;
	// A dashed line across it: the average.
	bool ruled = false;
	int rule = 0;
	// With words already translated: what the lozenges are, and what to say when there is nothing to draw.
	std::string markName, empty;
	// The painted picture over the words of an empty one (ui/gameart.h).
	const char *emptyArt = "scroll";
	// What the box under the mouse says of a moment, instead of its time and the values of the series.
	std::function<std::vector<std::pair<std::string, COLORREF>>(int64_t)> tip;
	int mx = 0, my = 0;
	// The highest the box under the mouse goes.
	int tipTop = 0;
};
void PaintLineChart(Painter &p, const ChartSpec &c, const std::vector<ChartSeries> &series);
// The part shown: the zoom inside the limits, or all of it.
ChartSpan ChartShown(const ChartView &v, const ChartSpan &limits);
void ChartPress(ChartView &v, const RECT &plot, int mouseX);
void ChartRelease(ChartView &v, int mouseX, const ChartSpan &limits, int64_t minSpan);
// Dark colours would vanish on the panels, so the lines get lifted a little.
COLORREF ChartInk(COLORREF c);

}
