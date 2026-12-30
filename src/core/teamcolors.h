// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>

constexpr int kTeamColorPalette = 12, kTeamColorSlots = 8;

// The colour the rooms give a team (1 to 4), 0xRRGGBB.
constexpr int kTeamCount = 4;
uint32_t RoomTeamColor(int team);

// Black, grey and white shades reserved from player selection, in 0xRRGGBB.
bool IsReservedPlayerColor(uint32_t rgb);

// "Team colours" of a room: each team takes the palette's colours nearest its own hue (team 1 red, 2 blue, 3 green, 4 yellow), one
// round at a time so that every team gets its nearest first; the players without a team then take the colours furthest from those
// already given. The hues come from the palette itself (0xRRGGBB, [PlayerColors] of const.ini, which mods change). `team[i]` is 1 to 4
// or 0, `used[i]` whether slot i has a player. The palette index of each used slot, all different; -1 for empty slots or when no eligible colour remains.
std::array<int, kTeamColorSlots> TeamColorsFor(const uint32_t (&palette)[kTeamColorPalette], const int (&team)[kTeamColorSlots],
	const bool (&used)[kTeamColorSlots]);
// The colour each player shows under "Team colours" (0xRRGGBB, the room's own colours over the palette's): shades of their team's colour,
// in the order of the slots (the brightest first, then a dark one, a light one and one in between), so that a team reads as one colour and
// each of its players is still told apart. 0 for a slot without a team or a player: it keeps the palette's.
std::array<uint32_t, kTeamColorSlots> TeamShadesFor(const int (&team)[kTeamColorSlots], const bool (&used)[kTeamColorSlots]);
