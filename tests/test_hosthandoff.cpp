// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/hosthandoff.h"

int main()
{
	using Action = HostHandoffAction;
	// The host remains available for a rollback while the target and the other guests close their native sessions.
	CHECK(NativeHostHandoff(true, false, true, true, false, false, false) == Action::Wait);
	CHECK(NativeHostHandoff(false, true, false, true, false, false, false) == Action::Close);
	CHECK(NativeHostHandoff(false, false, false, false, false, false, false) == Action::Acknowledge);
	CHECK(NativeHostHandoff(false, true, false, false, true, true, false) == Action::Wait);
	// Once Steam confirms the new owner, only that owner starts the replacement, and only after the old host has closed.
	CHECK(NativeHostHandoff(true, false, false, true, false, false, false) == Action::Close);
	CHECK(NativeHostHandoff(true, false, false, false, false, false, false) == Action::Acknowledge);
	CHECK(NativeHostHandoff(false, true, true, false, true, false, false) == Action::Wait);
	CHECK(NativeHostHandoff(false, true, true, false, true, true, false) == Action::Host);
	CHECK(NativeHostHandoff(false, true, true, false, true, true, true) == Action::Wait);
	CHECK(NativeHostHandoff(false, true, true, true, true, true, true) == Action::Restore);
	CHECK(NativeHostHandoff(false, false, false, false, true, true, false) == Action::Wait);
	using Lobby = LobbyHandoffAction;
	CHECK(LobbyHostHandoff(false, true, false, 1000) == Lobby::Wait);
	CHECK(LobbyHostHandoff(false, true, true, 19999) == Lobby::Commit);
	CHECK(LobbyHostHandoff(false, false, true, 1000) == Lobby::Cancel);
	CHECK(LobbyHostHandoff(false, true, false, 20000) == Lobby::Cancel);
	CHECK(LobbyHostHandoff(true, true, true, 59999) == Lobby::Wait);
	CHECK(LobbyHostHandoff(true, true, true, 60000) == Lobby::Recover);
	return test::Summary("hosthandoff");
}
