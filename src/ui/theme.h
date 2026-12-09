// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "core/scroll.h"
#include <cstdint>
#include <string>
#include <vector>

// The theme of the DLL's own screens: a content package (mods/themes.h) gives them its colours, typefaces, logo and backdrop, and each player chooses
// whether to use it. It reaches only the painters of ui/: never the game's files, a room, a save or the gameplay hash.
//
// Threads. Choose() may be called from any thread (the options screen runs on the game's window thread). Apply() is called by the render thread, at the
// start of each frame that draws the interface (app/render.cpp DrawUi), before any screen paints: it is the only writer of the pal:: colours and of the
// typeface names, so between two frames nothing changes under a painter. Another thread that paints (the performance panel's) reads a colour either
// as it was or as it is, never torn. The art of a theme is read by the painters of the render thread from the files this names; each painter
// reloads its picture when Serial() is not the number it loaded it under.
namespace ui {
namespace theme {

struct Option {
	// What the choice stores: "<package id>/<theme id>".
	std::string key;
	// What the options row shows: the theme's name, with the package's after it when two themes share a name.
	std::string label;
	std::string pack;
	std::string description;
};

// The themes of the packages the mounted profile loads, in the profile's order. Takes a lock of the mods list: not for every frame.
std::vector<Option> Options();

// The player's choice: a key of Options(), or "" for the default look. A key whose package is not loaded is kept and not used (the default look shows,
// with a log line) until the package is back, so choosing a profile without it does not forget the choice.
void Choose(const std::string &key);

// The render thread, once per frame that draws the interface, before anything is painted: applies a new choice, and once a second looks again at
// whether the chosen theme is still loaded (a profile switched in place, a package updated or removed).
void Apply();

// The key of the theme in use ("" for the default look) and its name; changes when Apply changes the look.
std::string Active();
std::string Name();
// A number that changes every time Apply changes the look.
unsigned Serial();

// The theme's red as 0xRRGGBB (its accent, or the `red` it names), false when none is in use or it leaves the brand red. The brand's logo is tinted with it
// (ui/brandtint.h) unless the theme ships its own.
bool Accent(uint32_t &rgb);

// The pictures of the theme in use: an absolute path, empty when the theme has none (or none is in use, or the file is too big).
std::wstring LogoFile();
std::wstring IsotypeFile();
std::wstring BackdropFile();
// The strip of the scrolling main-menu backdrop (scroll.jpg or scroll.png), empty when the theme has none, and its speed (core/scroll.h).
std::wstring ScrollFile(double &speed);
// Where in the theme's backdrop picture the strip moves (theme.json "scroll"."rect", fractions of the picture), false for the whole window.
bool ScrollRect(scroll::Rect &rect);

}
}
