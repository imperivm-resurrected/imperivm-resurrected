// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/blockline.h"

int main()
{
	CHECK(SegmentsMeet({0, 0}, {10, 10}, {0, 10}, {10, 0}));
	CHECK(SegmentsMeet({0, 0}, {10, 10}, {10, 10}, {20, 0}));
	CHECK(!SegmentsMeet({0, 0}, {10, 10}, {6, 5}, {20, 0}));
	CHECK(!SegmentsMeet({0, 0}, {10, 10}, {100, 0}, {100, 50}));
	// On one line: the game looks at where they are only when it is level or upright.
	CHECK(SegmentsMeet({0, 0}, {10, 10}, {20, 20}, {30, 30}));
	CHECK(!SegmentsMeet({0, 0}, {10, 10}, {20, 21}, {30, 31}));
	CHECK(SegmentsMeet({0, 5}, {10, 5}, {10, 5}, {20, 5}));
	CHECK(!SegmentsMeet({0, 5}, {10, 5}, {11, 5}, {20, 5}));
	CHECK(!SegmentsMeet({5, 0}, {5, 10}, {5, 11}, {5, 20}));
	CHECK(SegmentsMeet({5, 0}, {5, 10}, {5, 20}, {5, 10}));
	return test::Summary("blockline");
}
