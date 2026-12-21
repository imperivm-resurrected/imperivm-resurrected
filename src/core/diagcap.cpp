// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/diagcap.h"

#include <mutex>

#include "core/log.h"

namespace {

// Thin sprites are the ones that matter most; 25 + 20 + 15 is the 60 of the cap.
const unsigned kGroupLimit[kDiagGroups] = {25, 20, 15};
const char *const kGroupName[kDiagGroups] = {"thin sprite", "oversized sprite", "match"};

std::mutex g_lock;
unsigned g_used[kDiagGroups] = {};

}

bool DiagCapTake(DiagGroup group, const char *channel)
{
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_used[group] >= kGroupLimit[group]) return false;
	if (++g_used[group] == kGroupLimit[group]) {
		LogI(channel, "diagnostics: the limit of %u lines for the %s lines of a session is reached, the rest is not written", kGroupLimit[group], kGroupName[group]);
		return false;
	}
	return true;
}

unsigned DiagCapUsed()
{
	std::lock_guard<std::mutex> lock(g_lock);
	unsigned n = 0;
	for (unsigned u : g_used) n += u;
	return n;
}

void DiagCapReset()
{
	std::lock_guard<std::mutex> lock(g_lock);
	for (unsigned &u : g_used) u = 0;
}
