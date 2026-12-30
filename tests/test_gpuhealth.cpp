// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "core/gpuhealth.h"

namespace {
void Lost()
{
	GpuHealth h;
	CHECK(!h.Pass(false, true, 100));
	CHECK(h.Pass(true, false, 110));
	CHECK_EQ(static_cast<int>(h.WaitMs()), 0);
	h.Tried(120);
	CHECK(!h.Pass(false, true, 130));
	// Lost again right after: not at once this time.
	CHECK(h.Pass(true, false, 140));
	CHECK_EQ(static_cast<int>(h.WaitMs()), 1000);
	h.Tried(1140);
	// A good while later it is as the first time.
	CHECK(!h.Pass(false, true, 1140 + GpuHealth::kGoodMs));
	CHECK(h.Pass(true, false, 9000));
	CHECK_EQ(static_cast<int>(h.WaitMs()), 0);
}

void Blank()
{
	GpuHealth h;
	CHECK(!h.Pass(false, false, 1000));
	CHECK(!h.Pass(false, false, 2999));
	CHECK(!h.Pass(false, true, 3000));
	CHECK(!h.Pass(false, false, 3010));
	CHECK(!h.Pass(false, false, 5009));
	CHECK(h.Pass(false, false, 5010));
	h.Tried(5020);
	// The new one has its own time.
	CHECK(!h.Pass(false, false, 5030));
}

void GivesUp()
{
	GpuHealth h;
	uint32_t now = 0;
	for (int i = 0; i < GpuHealth::kMostTries; i++) {
		CHECK(!h.Hopeless());
		CHECK(h.Pass(true, false, now));
		h.Tried(now += 1000);
	}
	CHECK(h.Hopeless());
}

void Wraps()
{
	GpuHealth h;
	CHECK(!h.Pass(false, false, 0xffffff00u));
	CHECK(!h.Pass(false, false, 0xffffff00u + 1999));
	CHECK(h.Pass(false, false, 0xffffff00u + 2000));
}
}

int main()
{
	Lost();
	Blank();
	GivesUp();
	Wraps();
	return test::Summary("gpuhealth");
}
