// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include "net/turnqueue.h"

namespace turns {
// CVXTimer's real-time window immediately after a native turn. Never adjust
// a partly elapsed window, a wrapping timer or an unexpected duration.
struct LocalWindow {
	unsigned sampled, from, until, delay;

	unsigned RecoveryAdvance(unsigned queued, bool paused) const
	{
		if (!queued || paused || sampled != from || until <= from || delay > kStepMs || until - from != kStepMs + delay) return 0;
		return kStepMs / 2;
	}

	// How much later than its window the turn came. The game's clock runs faster while it is behind the real one, so with every turn a little
	// late, as from another computer they always are, it would hurry through each one and stand still until the next. Starting the window
	// when the turn arrives keeps the units moving at one pace.
	unsigned Late(unsigned now, unsigned queued, bool paused) const
	{
		if (queued || paused || sampled != from || until <= from || now <= from || now - from > kMaxLateMs) return 0;
		return now - from;
	}

	static constexpr unsigned kMaxLateMs = 2000;
};
}

namespace rejoin_impl {
// Game thread only. Natural paints and input keep running during recovery.
bool TurnRecovering(const void *game);
}
