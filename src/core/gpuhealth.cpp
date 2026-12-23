// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/gpuhealth.h"

bool GpuHealth::Pass(bool lost, bool drawn, uint32_t now)
{
	if (lost) return true;
	if (drawn) {
		blank_ = false;
		if (tries_ && now - triedAt_ >= kGoodMs) tries_ = 0;
		return false;
	}
	if (!blank_) {
		blank_ = true;
		blankAt_ = now;
	}
	return now - blankAt_ >= kBlankMs;
}

void GpuHealth::Tried(uint32_t now)
{
	tries_++;
	triedAt_ = now;
	blank_ = false;
}
