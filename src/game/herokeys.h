// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <vector>

// The hero's panel: its skills are improved and its items used from the keyboard, and an item is used with one click.
enum HeroKeyKind { kHeroSkill, kHeroItem };

// What a key can do now, with its icon on the screen: the skills that can be improved, counted among all of the panel from the left, and
// the items that can be used, counted among themselves.
struct HeroKeySpot {
	HeroKeyKind kind;
	int index;
	RECT r;
};

void InstallHeroKeys(bool knownExe);
// Game thread.
std::vector<HeroKeySpot> HeroKeySpots();
void HeroKeyUse(HeroKeyKind kind, int index);
