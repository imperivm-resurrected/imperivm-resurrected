// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <string>

// Whether all an item's script of use does is take the item away from who carries it, as the mods write it for the ones that work by being
// carried: using it is only a way to get rid of it. A script with anything unknown in it is one that does something.
bool ItemUseOnlyDiscards(const std::string &script);
