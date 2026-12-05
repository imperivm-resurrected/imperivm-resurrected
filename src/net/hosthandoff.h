// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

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
