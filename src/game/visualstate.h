// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Liga Steam contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// CVXVisibleEntity::SetAnimFrame: the still state, the direction and where it stands (null to leave it there).
typedef void(__fastcall *SetAnimFrame_t)(void *visual, void *edx, int state, int direction, const int *point);

// What turns in the middle of an animation has no still state, and the game gives a negative one. It only checks that it is not too high,
// and would look for the picture before the first of them; the animation goes on instead, already facing the new direction.
inline void SetStillState(SetAnimFrame_t set, void *visual, int state, int direction, const int *point)
{
	if (state >= 0) set(visual, nullptr, state, direction, point);
}
