// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/creditstext.h"

// What the Credits screen adds after the game's credits: one section for each active package, from its credits/<language>.txt.

// A credits file is read up to this many bytes, and what a package adds to the screen is cut there too: the text is untrusted and 13 packages may add theirs.
constexpr size_t kCreditsPackMax = 256 * 1024;

// Which of the files of a package's credits/ folder its section is made from, by index: the one of `language` (lower case, as the game names it), else english, else the
// first by name. The names are file names ("Spanish.txt"), compared without case; a file that is not a .txt is never picked. -1 when there is none.
int CreditsPackPick(const std::vector<std::string> &files, const std::string &language);

// The text of a credits file as it is shown: UTF-8 without control characters or marks that turn the text around, lines and blank lines kept. Empty when the file is
// blank or is not UTF-8 (a UTF-16 file is refused instead of being drawn as garbage).
std::string CreditsPackClean(const std::string &raw);

struct CreditsPackSource {
	std::string name, version;
	// As CreditsPackClean gives it; empty when the package has no credits file.
	std::string text;
	// The package has civilizations: with no file it still gets a section, with its authors.
	bool civs = false;
	std::vector<std::string> authors;
};

// Whether the package gets a section: it has a credits text, or civilizations.
bool CreditsPackWanted(const CreditsPackSource &p);

// Adds the section of one package at the end of doc: a heading with its name, the line of its version (given in the player's language, empty for none), and then its
// text laid out like the game's, or, with no text, "authorsRole" and its authors. A rule goes before it when doc already has something. It has one line of the index
// (the name): the sections of the text itself are not in it, so 13 packages do not bury the game's. Nothing is added when the package is not wanted.
void CreditsPackAppend(CreditsDoc &doc, const CreditsPackSource &p, const std::string &versionLine, const std::string &authorsRole);
