// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The coordinated turns empty the game's own mask of connected players (gate +0x108), so whoever needs to know who is still playing asks here.
// Game thread only.
namespace rejoin_impl {
// The other players still in the match, one bit per seat and never this computer's: the coordinated turns' own list while they run, the
// game's mask otherwise.
unsigned ConnectedSeats(const void *transport);
// Whether this computer can play a match online: there are no other turns for it.
bool TurnsReady();
// The turns of this match are the coordinated ones, or were until everybody else left.
bool TurnsTaken();
// A player's order to leave ran here, on the same turn as on every other computer.
void TurnPlayerQuit(int player);
}
