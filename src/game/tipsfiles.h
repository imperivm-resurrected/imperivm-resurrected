// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "core/helpdoc.h"

// The tips of the player's language: the game's own tips.xml first, then the tips.xml of each active package's Local\<language>\ folder, in the
// order the packages are mounted, each tip with the name of the package that brought it. A file that is missing gives none; one that is too big or
// has no tip in it is logged and left out. Reads files: on the game thread.
std::vector<Tip> TipsRead();
// What TipsRead depends on: the language and the folders mounted. When it changes the tips have to be read again.
std::string TipsSignature();
