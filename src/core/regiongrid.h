// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// Which area of the map a point is in, as the game keeps it (CSmartPathData): a number for each block of 4 by 4 tiles, the first of them
// two tiles in, and for the blocks with several areas 16 more, a column after another. The ground that was shut when the map was made has none.
struct RegionGrid {
	static const int kNone = 0xffff, kMixed = 0x8000;

	// Two blocks a word, and the words of a row.
	const uint32_t *blocks;
	int row;
	const uint16_t (*mixed)[16];
	int mixedCount;
	int regions;

	int At(int x, int y) const
	{
		const int tx = (x >> 4) - 2, ty = (y >> 4) - 2;
		if (tx < 0 || ty < 0 || (tx >> 3) >= row) return kNone;
		int region = blocks[(ty >> 2) * row + (tx >> 3)] >> ((tx >> 2 & 1) * 16) & 0xffff;
		if (region >= kMixed) {
			const int n = region - kMixed;
			if (n >= mixedCount) return kNone;
			region = mixed[n][(tx & 3) * 4 + (ty & 3)];
		}
		return region < regions ? region : kNone;
	}
};
