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
void LoadNeededBegin(void *game);
void LoadNeededEnd();

// A reason to read every pack for the game now being made, from a layer after game/ (net/): returns nullptr when there is none.
typedef const char *(*LoadNeededVeto)();
void LoadNeededAddVeto(LoadNeededVeto veto);
