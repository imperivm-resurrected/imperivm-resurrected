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
	HostGuestReconnect guest{19, 3};
	CHECK(guest.Matches(19, 3));
	CHECK(!guest.Matches(19, 4)); // Same lobby, but voluntarily left and joined again.
	CHECK(!guest.Matches(20, 3));
	CHECK(guest.CanAttempt(0));
	guest.Failed(70000);
	CHECK(!guest.CanAttempt(72999));
	CHECK(guest.Matches(19, 3) && guest.CanAttempt(73000));
	guest.Failed(UINT32_MAX - 999);
	CHECK(!guest.CanAttempt(1999));
	CHECK(guest.CanAttempt(2000));
	guest = {};
	CHECK(!guest.Matches(19, 3));
	CHECK(!HostRowMatches(0x7f4d0001, true, 0));          // Waiting for the owner's number.
	CHECK(!HostRowMatches(0x7f4d0001, true, 0x7f4d0102)); // The old native session is still listed.
	CHECK(HostRowMatches(0x7f4d0102, true, 0x7f4d0102));
	CHECK(!HostRowMatches(0xc0a80105, true, 0x7f4d0001)); // The same host, seen by a network of their own.
	CHECK(!HostRowMatches(0xc0a80105, true, 0));
	CHECK(HostRowMatches(0xc0a80105, false, 0));          // A room of the local network has no other address.
	CHECK(HostRowMatches(0x7f4d0001, false, 0));
	CHECK(!HostRowMatches(0, false, 0));
	using Dial = HostReconnectDial;
	CHECK(CheckHostReconnectDial(3, 3, true, 0x7f4d0102, 0x7f4d0102) == Dial::Connect);
	CHECK(CheckHostReconnectDial(3, 3, true, 0x7f4d0001, 0x7f4d0102) == Dial::Retry);
	CHECK(CheckHostReconnectDial(3, 3, true, 0, 0) == Dial::Retry);
	CHECK(CheckHostReconnectDial(3, 4, true, 0x7f4d0102, 0x7f4d0102) == Dial::Superseded);
	CHECK(CheckHostReconnectDial(3, 3, false, 0x7f4d0102, 0x7f4d0102) == Dial::Superseded);
	return test::Summary("hosthandoff");
}
