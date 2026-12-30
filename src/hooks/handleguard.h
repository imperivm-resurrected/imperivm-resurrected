// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
void InstallHandleGuard(bool knownExe);
// Takes out of the squads of an adventure the units that are gone. A saved game keeps them, and most of what the AI asks of a squad reads each of
// its units unchecked. Before the game's update, with nothing walking the squads.
void ForgetMissingUnits(void *game);
