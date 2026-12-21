// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <intrin.h>
#include <vector>

// A bit for each cell of a grid, to go only through those that have something.
class CellBits {
public:
	void Reset(size_t cells)
	{
		words_.assign((cells + 31) / 32, 0);
		cells_ = cells;
	}
	size_t Cells() const { return cells_; }
	void Set(size_t i) { words_[i >> 5] |= 1u << (i & 31); }
	void Clear(size_t i) { words_[i >> 5] &= ~(1u << (i & 31)); }
	bool Get(size_t i) const { return (words_[i >> 5] >> (i & 31) & 1) != 0; }

	// The first set bit in [from, end), or end.
	size_t Next(size_t from, size_t end) const
	{
		if (from >= end) return end;
		size_t w = from >> 5;
		uint32_t bits = words_[w] & ~0u << (from & 31);
		while (!bits) {
			if (++w << 5 >= end) return end;
			bits = words_[w];
		}
		unsigned long low = 0;
		_BitScanForward(&low, bits);
		const size_t i = (w << 5) + low;
		return i < end ? i : end;
	}

private:
	std::vector<uint32_t> words_;
	size_t cells_ = 0;
};
