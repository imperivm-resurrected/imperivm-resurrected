// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

#include "core/json.h"

// A field of a mod.json that is a text or an object of texts by language ({"spanish": "...", "english": "..."}), in the language given (lower case, as the game
// names it): the text of that language, else the English one, else the first that has any text; def when the field is missing or has none. Every name and
// description of a manifest is read with this rule (mods_manifest.cpp, modoptions.cpp), so the Content screen and the help's About page agree.
std::string ModsLocalizedTextIn(const Json &j, const char *key, const std::string &def, const std::string &language);
