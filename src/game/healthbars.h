// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

void InstallHealthBars(bool knownExe);
void HealthBarsGameTick();
// Game thread: the options show the health bar of this CVXScriptObj (whose bars, and whether only the heroes'), on top of the game's own
// mode. Reads the game's memory without a guard of its own.
bool HealthBarsShow(char *script);
