// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "net/steamnet.h"

namespace turns {
inline bool EligibleRoom(const OnlineRoom &room)
{
	const auto &info = room.info;
	// Password-protected games use public visibility. The Steam join flow
	// checks access before this point. Tournament rooms can also be public.
	return room.id && !info.lan && (info.visibility == 0 || info.visibility == 1) &&
		info.leagueTag.empty() && !info.dropAi && info.saveName.empty() &&
		!info.spectate && !info.specLobby && !info.specOnly && !room.contentSync;
}
}
