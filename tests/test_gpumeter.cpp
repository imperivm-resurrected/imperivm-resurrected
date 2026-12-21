// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cmath>

#include "core/gpumeter.h"

int main()
{
	const std::vector<perf::GpuEngineUse> engines = {
		{L"pid_42_luid_0x0_0xDB00_phys_0_eng_0_engtype_3D", 30}, {L"pid_42_luid_0x0_0xDB00_phys_0_eng_1_engtype_Copy", 5},
		{L"pid_421_luid_0x0_0xDB00_phys_0_eng_0_engtype_3D", 20}, {L"pid_7_luid_0x0_0xDB00_phys_0_eng_2_engtype_VideoDecode", 60},
		{L"pid_7_luid_0x0_0xC8C7_phys_0_eng_0_engtype_3D", 10}, {L"_Total", 99}};
	const perf::GpuUse use = perf::GpuUseOf(engines, 42);
	CHECK(std::fabs(use.process - 30) < 0.01f);
	CHECK(std::fabs(use.total - 60) < 0.01f);
	const perf::GpuUse other = perf::GpuUseOf(engines, 4);
	CHECK(other.process == 0);
	CHECK(perf::GpuUseOf({}, 42).process < 0);
	CHECK(perf::GpuUseOf({{L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 80}, {L"pid_2_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 30}}, 1).total == 100);
	return test::Summary("gpumeter");
}
