// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "core/league.h"
#include "ui/coverart.h"
#include "ui/uikit.h"

// The mastery of the civilizations on the league's screens: the coin of its hero, its bar and its tooltip. The league counts the wins and
// keeps the thresholds; these only draw what it sends.

// A civilization by the key the league keeps (a base one's "ImperialRome", a mod civilization's id), as the game names it now; a key it
// doesn't know, as words.
std::string LeagueCivName(const std::string &id);
// The level's name, translated: "Veteran", "Master", "Master 4".
std::string LeagueMasteryLabel(const LeagueMastery &m);
// The metal of a level: Novice iron, Apprentice bronze, Veteran silver, Expert and Master gold.
COLORREF LeagueMasteryInk(int level);
// The coin of a civilization's hero in the metal of the level, in a square of `size`; from Master 2 on with its number at the foot of a
// large one. `locked`: of a level still to come.
void DrawMasteryBadge(ui::Painter &p, int x, int y, int size, const std::string &civ, const LeagueMastery &m, bool locked = false);
// The painted portrait of a civilization's hero, by the name DrawGameArt knows it; an eagle for one of a mod.
const char *CivPortrait(const std::string &civ);
// The landscape that goes with a civilization, over (x, y, w, h); nothing for one of a mod.
void DrawCivLandscape(ui::Painter &p, int x, int y, int w, int h, const std::string &civ, LandscapeLook look = LandscapeLook::Hall);
// The civilizations to show a player: those they have rated games with, as the league orders them, and then the rest of the game's.
std::vector<LeagueCivMastery> LeagueMasteryShown(const LeagueMe &me);
// The bar from the level to the next one, full without one; the last `seasonWins` of the way, those of this season, in the lighter
// shade.
void PaintMasteryBar(ui::Painter &p, int x, int y, int w, int h, const LeagueMastery &m, int seasonWins = 0);
// "3 more wins for Veteran"; the wins so far ("73 ranked wins") when the league does not tell of a next level.
std::string LeagueMasteryNextText(const LeagueMastery &m);
// The tooltip of a civilization's mastery drawn in a square of `size`, when the mouse is over it; drawn by PaintMasteryTip after
// everything else.
void HoverMastery(ui::Painter &p, int x, int y, int size, const std::string &civ, const LeagueMastery &m, int mx, int my);
void PaintMasteryTip(ui::Painter &p, int screenW, int screenH);
