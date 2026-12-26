// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>

void InstallNetDrop(bool knownExe);

void NetDropReset();
// "Waiting for player X (n)" in the game's messages, its own words for who does not answer.
void NetDropAwaited(int player, unsigned seconds);
// These players (one bit per seat) are out of the match without having given the order to leave: queues the command the game's own network
// uses for a drop, the first one of the turn about to run, for the coordinated turns, which the game does not know of. A command, so that
// it runs on the same turn everywhere and the broadcast has it too.
// Returns those of them the command is for: whoever was defeated or surrendered has nothing left to tell.
unsigned NetDropQueue(unsigned seats);
// By the game's state alone: who is neither defeated nor out, and of those whom no AI plays for.
void NetDropPlaying(unsigned &playing, unsigned &people);
std::string NetDropPlayerName(int player);
// An online game's network starts (its transport is built, before its first tick): whether the league's drop rules hold for it is read
// once now, from its Steam room's "drop", which the host set when it made the room and every player got when joining. Every computer
// decides each drop by that, never by what reaches it later.
void NetDropNetworkStarted();
// The hooks that decide whether the AI plays for whoever drops are in: they change the simulation, so rooms compare it.
bool NetDropHooksReady();

// The AI plays for a player who drops, until they come back: whether that player's army has such an AI (for the host, who lets them in),
// and, on every computer on the same tick (the rejoin's stop order), taking it away, by the game's state alone.
bool NetDropAiReturnable(int player);
void NetDropAiRelease(int player);
// Their return came to nothing: on every computer on the same tick.
void NetDropAiAgain(int player);
// A player whose AI was taken away and who is not in the game, for the computer that has to ask for it again; -1 when there is none.
int NetDropUnattended(unsigned connected);
// Whom the AI plays for until they come back, in a match everybody loads again: 0, or one more than the game's clock when they dropped;
// UINT32_MAX for who left by themselves.
void NetDropRecord(uint32_t drops[8]);
void NetDropRestore(const uint32_t drops[8]);

// Under the drop rules, `player` (0-7) left the game for good by the game's own state at this tick: still in it for the game, they quit, or
// they dropped 5 minutes of the game's clock ago and did not come back.
bool NetDropGoneDue(int player);
// A "#IRG:k" message command (LeagueGoneMessage), sent once NetDropGoneDue(k) and run on every computer and in the broadcast at the same
// tick: an enemy of its sender whom the AI plays for is defeated there by the game itself, which then declares the victory of the side
// that stayed. It checks only the game's state, which every copy holds alike, a reloaded one too. True when the text was such a command,
// whatever came of it (it is never shown as a message).
bool NetDropGoneCommand(void *cmd, const char *text, unsigned size);
