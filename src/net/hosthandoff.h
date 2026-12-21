// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

enum class HostHandoffAction { Wait, Close, Acknowledge, Host, Restore };

inline HostHandoffAction NativeHostHandoff(bool source, bool target, bool owner, bool active, bool closed, bool sourceClosed, bool launched)
{
	// Keep the original native host until Steam accepts the new owner. Clients disconnect first so its exit cannot dismiss their lobby.
	if (source && owner) return HostHandoffAction::Wait;
	if (!closed) return active ? HostHandoffAction::Close : HostHandoffAction::Acknowledge;
	if (!target || !owner || !sourceClosed) return HostHandoffAction::Wait;
	if (!launched && !active) return HostHandoffAction::Host;
	if (launched && active) return HostHandoffAction::Restore;
	return HostHandoffAction::Wait;
}

enum class LobbyHandoffAction { Wait, Commit, Cancel, Recover };

inline LobbyHandoffAction LobbyHostHandoff(bool newOwner, bool targetPresent, bool guestsClosed, unsigned elapsedMs)
{
	if (newOwner) return elapsedMs >= 60000 ? LobbyHandoffAction::Recover : LobbyHandoffAction::Wait;
	if (!targetPresent || elapsedMs >= 20000) return LobbyHandoffAction::Cancel;
	return guestsClosed ? LobbyHandoffAction::Commit : LobbyHandoffAction::Wait;
}

struct HostGuestReconnect {
	uint64_t room = 0;
	uint32_t membership = 0, failedAt = 0;
	bool waiting = false;

	bool Matches(uint64_t currentRoom, uint32_t currentMembership) const
	{
		return room && room == currentRoom && membership == currentMembership;
	}
	bool CanAttempt(uint32_t now) const { return !waiting || now - failedAt >= 3000; }
	void Failed(uint32_t now)
	{
		failedAt = now;
		waiting = true;
	}
};

inline bool HostHandoffRowMatches(uint32_t listed, bool reconnecting, uint32_t ownerAddress)
{
	return listed && (!reconnecting || listed == ownerAddress);
}

enum class HostReconnectDial { Connect, Retry, Superseded };

inline HostReconnectDial CheckHostReconnectDial(uint32_t attempt, uint32_t current, bool reconnecting, uint32_t selected, uint32_t owner)
{
	if (!reconnecting || !attempt || attempt != current) return HostReconnectDial::Superseded;
	return HostHandoffRowMatches(selected, true, owner) ? HostReconnectDial::Connect : HostReconnectDial::Retry;
}
