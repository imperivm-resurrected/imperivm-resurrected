// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// [Mods] LoadNeeded: a new match reads the classes of the packs it needs, not those of every enabled pack (the civilization indices, the rooms and the profile
// still count all of them). Called by the hook of LoadGameData (game/hotreload.cpp): Begin right before the game reads its data, End right after.
// What decides which packs, before anything is read, by the kind of game (the log line says which and why):
//   - The seats of a skirmish, online game, adventure or conquest. The Random players are given their civilization now (CivsDrawAhead), with the pools and chances
//     of the draw the game makes later in StartGame. On a map of the game or a random one, that is all; the pack that has the map stays.
//   - A loose map, one received online, an adventure or a conquest also has what its file names (mods/needscan.h): a class that a pack gives, or a name a script
//     builds that one of its classes starts with, keeps that pack. A conquest's territories give the civilizations the player can take.
//   - A saved game or a replay: the note beside it (<save>.mods.json "needLeft") of the packs its game had left out; the game that loads it has the same classes. A
//     save without the note reads every pack.
//   - The editor, a spectator and a game being rejoined read every pack.
// The classes that only the packs left out provide are hidden from the game's file listing until End (mods/needplan.h).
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
