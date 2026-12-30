// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

typedef void(__fastcall *RunTicksFn)(void *timer, void *edx, unsigned target);

// One tick of the match with CVXGameTimer::RunTicksUpTo (`run`). A replay carries out the orders of the tick when it is over, as the match
// did: the game does it before the units eat and heal, and from the first order that falls on such a tick the replay is another match.
void RunMatchTick(RunTicksFn run, void *timer);
void RunMatchTicks(RunTicksFn run, void *timer, unsigned target);

void InstallMatchTick(bool knownExe);
