// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// [Mods] AutoRuleset (the rule is in mods/rulesetauto.h): what a game plays with is decided by what is played.
//   AutoRulesetAtStart: at the start of LoadGameData, after a switch the player chose in the Load screen is mounted and before the classes are planned (game/loadneeded.h):
//     mounts the ruleset this game needs with the hot switch, or says why it keeps the one mounted. One log line per game. The hook then reads the data again as
//     it does for any switch.
//   AutoRulesetGameEnded: the engine freed the data of a game (UnloadGameData). The ruleset the player had comes back at the next tick with no game alive.
//   AutoRulesetTick: from the game thread, in the menus.
void AutoRulesetAtStart(void *game);
void AutoRulesetGameEnded();
void AutoRulesetTick();
