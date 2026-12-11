// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

class PovZoomState {
public:
	bool Following() const { return player >= 0; }

	// Treat a change made between two frames as the spectator taking control. Leave that local choice in place.
	template<class SetVisible> bool Update(int next, bool strategic, bool shown, SetVisible setVisible)
	{
		if (Following() && shown != expected) {
			player = -1;
			return next >= 0;
		}
		if (next < 0) {
			if (Following() && shown != original) setVisible(original);
			player = -1;
			return false;
		}
		if (!Following()) original = shown;
		if (player != next || requested != strategic) {
			expected = shown == strategic ? shown : setVisible(strategic);
			requested = strategic;
			player = next;
		}
		return false;
	}

private:
	int player = -1;
	bool original = false, requested = false, expected = false;
};

// Game thread. A negative player leaves the POV. True when the spectator changed their own map and follow should pause.
bool PovZoomFollow(const void *game, int player, bool strategicMap);
