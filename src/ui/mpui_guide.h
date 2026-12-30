// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ui/mpui_internal.h"

// What the "How it works" screens of the league and of the clans draw with: rows of cards with a drawing over a title and a line, and
// cards of big figures, each with its rule whole under the mouse.
namespace mpui_impl {

struct GuideCard {
	const char *title, *text;
	// The rule in full, for the tooltip; none when the line says it all.
	const char *tip;
	// Draws within the box w x h centred on (cx, cy).
	std::function<void(int cx, int cy, int w, int h)> art;
};
// A row of cards as wide as each other, the titles on one line; `steps`: numbered, with an arrow from each to the next.
void PaintGuideRow(Painter &p, const State &st, int x, int y, int w, int h, int gap, const std::vector<GuideCard> &cards, bool steps);

struct GuideFigure {
	std::string value;
	const char *label, *title, *tip;
};
void PaintGuideFigures(Painter &p, const State &st, int x, int y, int w, int h, const char *title, const std::vector<GuideFigure> &figures, int columns);

// "How it works" of the clans.
void PaintClanGuide(Painter &p, const State &st, int x, int y, int w, int h);

}
