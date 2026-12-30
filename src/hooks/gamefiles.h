// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

bool ReadGameFile(const char *path, unsigned mode, std::vector<char> &out);
// The names of the files in a folder of the game ("data/randommap/"), as the game finds them: its packs, its folders and the active mods'.
std::vector<std::string> ListGameFiles(const char *folder);
