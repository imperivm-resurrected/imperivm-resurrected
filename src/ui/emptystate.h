// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

namespace ui {
struct Painter;
}

// What a list or a card shows with nothing in it, centred in the room it has: the brand's mark lit from behind, a line in the big type
// (already translated; its final stop is left out) and, when there is something to do about it that is not on screen, one button. The
// mark and the type follow the height, down to the line alone in a low card; a line too long for the big type goes in the plain one, on as many as it takes. The cards beside a screen's main list take a drawing of their
// own for the mark not to repeat.
enum class EmptyArt { Mark, Swords, Crown, Podium };
struct EmptyButton {
	std::string label;
	int action = 0, arg = 0;
	bool enabled = true;
};
void PaintEmptyState(ui::Painter &p, int x, int y, int w, int h, std::string line, int mx = -1, int my = -1, const EmptyButton &button = EmptyButton(),
	EmptyArt art = EmptyArt::Mark);
// The same with one of the game's painted pictures (ui/gameart.h) in place of the mark.
void PaintEmptyThing(ui::Painter &p, int x, int y, int w, int h, std::string line, const char *picture, int mx = -1, int my = -1,
	const EmptyButton &button = EmptyButton());
