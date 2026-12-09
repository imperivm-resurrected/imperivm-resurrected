// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "core/helpdoc.h"

// Each active package, in the order the packages are mounted, with its name (`name` in mod.json, or its folder), its About page (from mod.json, in the active
// language) and the help.xml of its Local\<language>\ folder if it has one (only the active language: help in another one gives none). Reads files: on the game
// thread.
std::vector<HelpText> HelpPackTexts();
// The game's own currentlang/help.xml in the player's language (with its patches, not the packages' files). False when the language has none.
bool HelpGameOwnText(std::string &out);
// The engine's own help (imperivm-resurrected\\help\\english.xml, shipped with the DLL) for a language the game has no help.xml for. True only for English: the
// game's own help stays the base in every language that has it, and the other languages have no text of ours.
bool HelpEngineOwnText(std::string &out);
// The one line shown on the home page over the engine's help. In English only, as the help it is about is only used in English.
inline constexpr char kEngineHelpNote[] = "This English help is an unreviewed translation of the game's Spanish help.";
