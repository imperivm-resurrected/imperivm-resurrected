// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// When the strips of the land at 1:1 (game/worldterrain.h) show over the far land, which is less sharp. They are drawn a few with each scene,
// from the middle of the view out: shown as they come, the picture would sharpen in patches. None shows until all those in view are there;
// then all come in together, and the later ones, at the edges, each on its own.
struct WorldNearShow {
	bool on = false;
	// What was there by `by` shows from `since` on.
	int64_t since = 0, by = 0;

	// With each scene: how many of the strips in view are there. `atOnce`: nothing of this place was on screen before, so no change is seen.
	void Step(int there, int needed, bool atOnce, int64_t now)
	{
		// Somewhere else, or much further out: most of the view would come in patches again.
		if (needed <= 0 || there * 3 < needed) on = false;
		else if (atOnce || (!on && there >= needed)) {
			on = true;
			since = atOnce ? 0 : now;
			by = now;
		}
	}
	// When a strip drawn at `made` began to show.
	int64_t From(int64_t made) const { return made <= by ? since : made; }
};
