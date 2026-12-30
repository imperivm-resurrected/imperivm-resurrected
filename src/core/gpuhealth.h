// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// When the presenter (app/render.cpp) has to make its Direct3D device again. Windows takes the device away for good when the driver fails,
// is updated or runs out of memory: from then on every call fails and the screen keeps its last picture while the game goes on.
// Times are in milliseconds, of a clock that may wrap around.
class GpuHealth {
public:
	// After each pass. `lost`: the device was taken away. `drawn`: the picture could be drawn. True when the device has to be made again: at
	// once when it was lost, and after a while without a picture.
	bool Pass(bool lost, bool drawn, uint32_t now);
	// How long to wait before making it: nothing the first time, a second when it was made just before.
	uint32_t WaitMs() const { return tries_ ? kRetryMs : 0; }
	// It was tried again, well or not.
	void Tried(uint32_t now);
	// It fails again and again: the window is left to the game.
	bool Hopeless() const { return tries_ >= kMostTries; }

	static constexpr uint32_t kBlankMs = 2000, kRetryMs = 1000, kGoodMs = 5000;
	static constexpr int kMostTries = 10;

private:
	int tries_ = 0;
	uint32_t triedAt_ = 0, blankAt_ = 0;
	bool blank_ = false;
};
