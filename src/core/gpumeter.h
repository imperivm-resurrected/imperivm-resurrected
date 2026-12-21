// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

// How busy the graphics card is, from the counters of Windows the Task Manager shows.
namespace perf {

// One of Windows' "GPU Engine" counters: a process on an engine of a card, "pid_4242_luid_0x0_0xDB00_phys_0_eng_0_engtype_3D".
struct GpuEngineUse {
	std::wstring instance;
	double percent = 0;
};
struct GpuUse {
	// The game's share and everybody's, on the engine each uses the most; below 0 when Windows does not say.
	float process = -1, total = -1;
};
// The shares out of the counters. An engine's is the sum of what each process takes of it.
GpuUse GpuUseOf(const std::vector<GpuEngineUse> &engines, unsigned pid);

// Reads the counters; the shares are those of the time since the last call, so the first ones have none. From one thread only.
GpuUse GpuMeterTake();

}
