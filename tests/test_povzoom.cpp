// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "game/povzoom.h"

int main()
{
	PovZoomState state;
	bool shown = false;
	unsigned writes = 0;
	auto update = [&](int player, bool strategic) {
		return state.Update(player, strategic, shown, [&](bool want) { ++writes; return shown = want; });
	};
	CHECK(!update(3, true));
	CHECK(shown);
	CHECK(!update(3, true));
	CHECK_EQ(writes, 1u);
	CHECK(!update(1, false));
	CHECK(!shown);
	CHECK(!update(1, true));
	CHECK(shown);
	CHECK(!update(-1, false)); // Pausing, seeking and exiting restore the spectator's original view.
	CHECK(!shown);
	CHECK_EQ(writes, 4u);
	shown = true;
	CHECK(!update(3, false));
	CHECK(!shown);
	CHECK(!update(-1, false));
	CHECK(shown);
	CHECK(!update(3, false));
	shown = true; // The spectator opens the map themselves.
	CHECK(update(3, false));
	CHECK(!state.Following());
	CHECK(!update(-1, false));
	CHECK(shown);
	CHECK_EQ(writes, 7u);
	// The native window may decline a transition while loading; a held state should not invoke it every frame.
	unsigned rejected = 0;
	auto reject = [&](bool) { ++rejected; return shown; };
	CHECK(!state.Update(3, false, shown, reject));
	CHECK(!state.Update(3, false, shown, reject));
	CHECK_EQ(rejected, 1u);
	state = {}; // A different replay must never restore a view from the previous game.
	CHECK(!update(-1, false));
	CHECK_EQ(writes, 7u);
	return test::Summary("povzoom");
}
