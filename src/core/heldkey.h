// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// Windows repeats a key while it is held down, and the game takes each repetition as an order to whatever is selected by then: with the
// key of the food mules still down, a click on the tavern bought food there. What a held key does belongs to what was selected when it
// went down.
class HeldKey {
public:
	void Down(const uint16_t *selection, size_t count) { then_.assign(selection, selection + count); }
	// Whether nothing of what was selected then still is.
	bool Strayed(const uint16_t *selection, size_t count) const
	{
		return std::none_of(selection, selection + count, [&](uint16_t handle) { return std::find(then_.begin(), then_.end(), handle) != then_.end(); });
	}

private:
	std::vector<uint16_t> then_;
};
