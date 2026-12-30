// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

void InstallLoadCurtain(bool knownExe);
bool LoadCurtainUp();
// The map the replay just refused was played on, once: the game's own message for it blames the version of the replay.
std::string LoadCurtainTakeMissingMap();
void LoadCurtainLift(const char *why);
// Called on the game thread each time the game makes the view of a match (CVXMapView), right after it is built.
void LoadCurtainOnMatchView(void (*callback)());
// Called on the game thread once the match is painted, right before the curtain lifts for it: the work its first picture needs whole.
void LoadCurtainBeforeMatch(void (*callback)());
// Called on the game thread as soon as the match there was is over: another one is created or loaded, or the menus are back.
void LoadCurtainOnMatchEnd(void (*callback)());
// Called on the game thread when the game is about to make the view of the match being played again (another resolution or window).
void LoadCurtainOnViewAgain(void (*callback)());
