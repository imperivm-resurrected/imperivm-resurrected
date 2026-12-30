// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// [Mods] LoadNeeded: a new match reads the classes of the packs whose civilizations it plays, not those of every enabled pack (the civilization indices, the
// rooms and the profile still count all of them). Called by the hook of LoadGameData (game/hotreload.cpp): Begin right before the game reads its data, End right after.
//   1. The Random players are given their civilization now (CivsDrawAhead), with the pools and chances of the draw the game makes later in StartGame, so the
//      civilizations of the match are known before anything is read.
//   2. The classes that only the packs nobody plays provide are hidden from the game's file listing until End (mods/needplan.h).
// Only for a new skirmish or online game made from the room. A saved game, a replay, a campaign, a conquest, the editor, a spectator and a game being
// rejoined read every pack, as before; the log says which and why.
// The game reads its classes once per process, so a match that needs other classes than the registry holds (the match before read fewer, or more, or a different
// set) makes the game read its data again first, the way a ruleset switch does (game/hotreload.cpp). Every kind of game takes part in that: one that reads every
// pack wants no class hidden, and is given the full set if the registry holds a partial one.
//   LoadNeededPlan: decides which classes this match leaves out (draws the Random seats, once). Before the choice to reload.
//   LoadNeededHeldDiffers: whether the registry holds other classes than the plan wants; says how many are missing and how many are to be freed.
//   LoadNeededBegin: right before the game reads its classes (after any reload): hides them. LoadNeededEnd: right after; ok is false if LoadGameData failed.
void LoadNeededPlan(void *game);
bool LoadNeededHeldDiffers(unsigned *missing, unsigned *extra);
void LoadNeededBegin();
void LoadNeededEnd(bool ok);

// A reason to read every pack for the game now being made, from a layer after game/ (net/): returns nullptr when there is none.
typedef const char *(*LoadNeededVeto)();
void LoadNeededAddVeto(LoadNeededVeto veto);
