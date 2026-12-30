// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>

// Game thread: the Steam account of each player of the match on screen, by index, as far as the room tells; 0 for the computer's and for
// those not known for certain. Without a room, only the player's own.
std::array<uint64_t, 8> MatchSeatIds();
// Those found since the game began: whoever left the room before the end is still in its statistics.
std::array<uint64_t, 8> MatchSeatIdsSeen();
