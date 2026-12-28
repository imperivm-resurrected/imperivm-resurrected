// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

void InstallRejoin(bool knownExe);
// The hooks of the rejoin are in: some of them change the simulation (the paths' limits), so rooms compare it.
bool RejoinHooksReady();
// An online game's network starts (its transport is built): the sync snapshots of the game before are forgotten.
void RejoinNetworkStarted(void *transport);

void RejoinGameThreadTick();
// Game thread only. The network match's own local exit; ignores a deferred request for a game that already ended.
bool RejoinExitToMenu(void *expectedGame);
bool RejoinWantsWake();
void RejoinMenuTick();
void RejoinOnSteamMessage(uint64_t peer, uint8_t type, const std::string &data);

void RejoinRequest(uint64_t hostId, const std::string &hostName, const std::vector<std::pair<uint64_t, std::string>> &others = {});
void RejoinCancel();
bool RejoinClientActive();
std::string RejoinClientStatus();
bool RejoinClientFailed();
// The failure is final: that game is over, or its host does not let this player back.
bool RejoinClientOver();
void RejoinClientDismiss();
bool RejoinBusy();
// The host of a game this player left on purpose turned them away for good (the AI keeps their army), after that game started (`started`,
// seconds since 1970, the room's "t0"): the list does not offer to go back to it. A later game of the same host is offered again.
bool RejoinRefusedSince(uint64_t host, long long started);
bool RejoinReloading();
// This computer is bringing a player who dropped back into its game.
bool RejoinHosting();

// The match is being loaded again for a player who comes back, and this other one (0-7) is still out of it.
bool RejoinStaysOut(int player);
