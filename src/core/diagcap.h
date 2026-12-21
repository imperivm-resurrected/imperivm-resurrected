// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// A limit on the lines a diagnostic may write in one session, so that a probe left on by default cannot flood the log: 60 lines in all,
// and a group of its own for each kind of line so that a frequent one cannot use up the room of a rare one. The last line a group is
// allowed is a notice that the rest is not written.
enum DiagGroup { kDiagThinSprite = 0, kDiagBigSprite, kDiagMatch, kDiagGroups };

inline constexpr unsigned kDiagLineCap = 60;

// True when the caller may write one more line of the group. `channel` is the log channel of the notice.
bool DiagCapTake(DiagGroup group, const char *channel);
unsigned DiagCapUsed();
// Tests only.
void DiagCapReset();
