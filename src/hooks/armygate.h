// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// A gate that shuts because of the enemies near it left out the units of a hero who was already inside: the game took them from the army,
// at once if they marched in formation and after some seconds if not, and they stayed before the gate. Here they stay in the army, try to
// get back to their hero and, if another gate of the stronghold can be passed, go in by it.

// False when some part could not be put in; then none of it works.
bool InstallArmyGate();

// Whether the way of a unit to its hero goes through a gate of their side that is shut to it now. Always false in the replay of a match of an earlier version.
bool GateParts(void *unit, void *hero);
