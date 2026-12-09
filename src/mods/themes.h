// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/scroll.h"

namespace mods_impl {

// A theme is a folder of a content package, themes/<id>/, that gives the mod's own screens an identity: colours, typefaces, a logo and a backdrop. It
// only feeds the painters of the DLL's screens (ui/theme.h). It is never mounted into the game's file system and never counts as gameplay: the
// files of a theme are left out of the package's loose files, its gameplay hash, the lobby's mods line and the room key (tests/test_themes.cpp).
struct ThemeDecl {
	std::string id;
	std::string path;
};

enum class ThemeProblem { kBadId, kDuplicate, kBadPath, kOverlap };

struct ThemeIssue {
	ThemeProblem problem{};
	std::string id;
	std::string other;
};

const char kThemesFolder[] = "themes/";
// The files of a theme folder. Every one is optional.
const char kThemeFile[] = "theme.json", kThemeLogo[] = "logo.png", kThemeIsotype[] = "isotype.png";
const char *const kThemeBackdrops[] = {"backdrop.jpg", "backdrop.png"};
// The strip of the scrolling main-menu backdrop (theme.json "scroll"): a JPEG or PNG, with the size limits of core/scroll.h instead of the 4096 pixels of the others.
const char *const kThemeScrolls[] = {"scroll.jpg", "scroll.png"};
// theme.json is read whole: a longer one is refused. The pictures are decoded by ui::LoadPicture (4096 pixels a side at most) and a file over this many
// bytes is not opened.
const size_t kThemeFileMax = 64 * 1024;
const uint64_t kThemeImageMax = 16ull << 20;

// Gives each path its normal form (lower case, '/', no trailing '/'; a missing one becomes themes/<id>) and drops the themes that cannot be used: a bad
// id (the rules of a ruleset's), an id declared before, a path outside themes/, a path inside or equal to the one of an earlier theme. What stays never
// overlaps.
std::vector<ThemeIssue> ThemeResolve(std::vector<ThemeDecl> &decls);

// Whether a path of a package root (normalized, relative to it) is inside themes/, declared or not.
bool IsThemePath(const std::string &rel);

// How a player's choice names a theme: "<package id>/<theme id>". The package id is the mod.json one, which a new version of the package keeps.
std::string ThemeKey(const std::string &modId, const std::string &themeId);
bool ThemeKeySplit(const std::string &key, std::string &modId, std::string &themeId);

// The typefaces a theme may change, by the family name they go by in Windows (empty: the default one). The files are .ttf files inside the theme's
// folder, loaded for this process only; a theme whose files do not all load keeps the default typefaces.
struct ThemeFonts {
	std::vector<std::string> files;
	std::string body, ui, uiStrong, display;
};

// What theme.json says: colours by the names of core/palette.h as 0xRRGGBB (the accent's first, then the ones named one by one, which win), typefaces,
// and a line for each thing that was ignored (an unknown key, a bad colour...). A theme with warnings is still used; whatever is wrong in it is left
// as the default look.
struct ThemeSpec {
	std::vector<std::pair<std::string, uint32_t>> colors;
	ThemeFonts fonts;
	// theme.json "scroll": the speed of the strip (core/scroll.h SafeSpeed: pixels a second of a 768-high menu, negative the other way), when the theme has the key.
	bool hasScroll = false;
	double scrollSpeed = 0;
	// theme.json "scroll"."rect" (core/scroll.h Rect), when it is there and usable. A rect that is there and is not turns the scroll off (hasScroll false).
	bool hasScrollRect = false;
	scroll::Rect scrollRect;
	std::vector<std::string> warnings;
	// False when the text is not a JSON object at all.
	bool readable = false;
};

ThemeSpec ThemeParse(const std::string &text);

// What one accent colour sets: red as given, redPressed and redLocked darker, redText lighter (the red that reads on the dark panels). The state
// colours (ok, bad, warn) are never part of it.
std::vector<std::pair<std::string, uint32_t>> ThemeAccentColors(uint32_t rgb);

bool ThemeParseColor(const std::string &text, uint32_t &rgb);

}
