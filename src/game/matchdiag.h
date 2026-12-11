// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// Game thread, once per game, after the units' graphics were loaded: what the game holds at the start of a match, in two or three log lines
// (see core/diagcap.h for their limit). `preloaded` is the count of classes UnitArtPreload loaded.
void MatchDiagLog(int preloaded);
