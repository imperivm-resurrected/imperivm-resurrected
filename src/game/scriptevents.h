// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

void InstallScriptEvents(bool knownExe);
// Called on every defeat, with the player's index, once the game counts them out.
void SetDefeatListener(void (*listener)(int player));

int ModAttackDamage();
void ModSetAttackDamage(int damage);
