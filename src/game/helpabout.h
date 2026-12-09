// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "core/helpdoc.h"
#include "mods/mods.h"

// Limits of what an About page takes from a mod.json, which is not trusted: longer text is cut (with "...") at a character, never in the middle of one.
constexpr size_t kAboutMaxName = 80, kAboutMaxDescription = 2000, kAboutMaxField = 300, kAboutMaxItem = 60, kAboutMaxItems = 30, kAboutMaxList = 600;

// The About page of a package, as the entries of a help topic: a heading ("About"; the group is titled with the name), then what its mod.json says, one fact per entry: the description,
// version, authors, license, website, category, civilizations (civs: their names, in the player's language), themes, rulesets, what it needs and what it
// cannot go with. A fact it does not give is not shown; with none, a line says so. The name and the description of `m` are already in the player's language (the
// rule of the Content screen: ModsLocalizedText), and the labels go through Tr. Never empty.
std::vector<HelpEntry> HelpAboutEntries(const ModInfo &m, const std::vector<std::string> &civs);

// The text as one line (or, with paragraphs, lines of a text) that is safe to put in a help page: valid UTF-8, no control characters, at most `max` bytes.
std::string HelpAboutClean(const std::string &text, size_t max, bool paragraphs);
