// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "core/helpdoc.h"

// The help.xml of each active package's Local\<language>\ folder, in the order the packages are mounted, with the package's name (`name` in
// mod.json, or its folder). Only the active language: a package with help in another one gives none. Reads files: on the game thread.
std::vector<HelpText> HelpPackTexts();
// The game's own currentlang/help.xml in the player's language (with its patches, not the packages' files). False when the language has none.
bool HelpGameOwnText(std::string &out);
