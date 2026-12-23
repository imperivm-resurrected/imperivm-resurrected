// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Liga Steam contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// When another player's turn arrived, as the game's own first turns have to read it to choose how long the next ones last. The game does
// not note it for a turn that arrives before its time, and on a computer up for more than 24 days it takes that zero for a moment still to
// come: its proposal is then huge here and cut to 16 bits for the others, who choose another length. The times wrap round at 32 bits.
inline uint32_t NetTurnArrival(uint32_t start, uint32_t now, uint32_t arrival)
{
	const uint32_t elapsed = arrival - start;
	if (elapsed > now - start) return start;
	// The proposal is one more than this, and the others get only 16 bits of it.
	constexpr uint32_t kLast = 0xffffu - 1;
	return elapsed > kLast ? start + kLast : arrival;
}
