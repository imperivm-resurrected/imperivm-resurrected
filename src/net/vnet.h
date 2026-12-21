// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <utility>
#include <vector>

typedef void (*VnetSendFn)(uint64_t peer, const void *data, int len);

// Host byte order, as in the native game browser's list of servers.
inline constexpr uint32_t VnetRoomAddress(int number)
{
	return (127u << 24) | (77u << 16) | static_cast<uint32_t>(number & 0xffff);
}

void VnetInstallHooks(bool knownExe);
void VnetSetSender(VnetSendFn fn);
void VnetSetPeers(int myK, const std::vector<std::pair<uint64_t, int>> &peers);
bool VnetActive();
int VnetMyNumber();
void VnetPump(int timeoutMs);
void VnetDeliver(uint64_t from, const void *data, int len);
void VnetLogStats();
int VnetSilenceMs(uint64_t peer);
bool VnetHasPeer(uint64_t peer);
// Joining a room of the local network (IPv4, network order; 0 when done): the game's search for games, a broadcast, goes to that host
// only, so the one game its old screen finds is that room's.
void VnetSetLanTarget(uint32_t ip);
