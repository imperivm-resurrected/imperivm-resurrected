// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// How an order to many units is carried out, for the log: what giving it took, how many of them had moved after a while, and what their
// steps found in the way.
void InstallOrderStats(bool knownExe);

// The simulation is at that moment, in ms of the game's clock.
void OrderStatsAt(unsigned gameMs);
