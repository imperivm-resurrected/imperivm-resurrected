// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/regiongrid.h"

int main()
{
	const int kTile = 16;
	// 16 by 8 tiles: two words a row, two rows of blocks.
	const uint32_t blocks[4] = {0x00010000u, 0xffff8000u, 0x80010002u, 0x0007fffeu};
	uint16_t mixed[1][16];
	for (int i = 0; i < 16; i++) mixed[0][i] = static_cast<uint16_t>(i < 4 ? 1 : 2);
	mixed[0][6] = 0xffff;
	const RegionGrid grid = {blocks, 2, mixed, 1, 3};
	const auto at = [&](int tx, int ty) { return grid.At((tx + 2) * kTile + 8, (ty + 2) * kTile + 8); };
	CHECK(at(0, 0) == 0 && at(3, 3) == 0);
	CHECK(at(4, 0) == 1 && at(7, 3) == 1);
	CHECK(at(0, 4) == 2);
	// Several areas in one block, a column after another.
	CHECK(at(8, 0) == 1 && at(8, 3) == 1 && at(9, 0) == 2);
	CHECK(at(9, 2) == RegionGrid::kNone);
	// Without any, and with what the map does not have.
	CHECK(at(12, 0) == RegionGrid::kNone);
	CHECK(at(4, 4) == RegionGrid::kNone);
	CHECK(at(8, 4) == RegionGrid::kNone);
	CHECK(at(12, 4) == RegionGrid::kNone);
	// The edge of the map.
	CHECK(at(-1, 0) == RegionGrid::kNone && at(0, -1) == RegionGrid::kNone && at(16, 0) == RegionGrid::kNone);
	return test::Summary("regiongrid");
}
