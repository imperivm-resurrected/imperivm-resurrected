// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The ticks of the match up to `target`, as CVXGameTimer::RunTicksUpTo (`run`) does, but no longer than a few milliseconds at once: the rest
// are run in the next updates, with the screen drawn between them. The ticks, their order and the turn of each order are the same.
void RunTicksInParts(void(__fastcall *run)(void *timer, void *edx, unsigned target), void *timer, unsigned target);
