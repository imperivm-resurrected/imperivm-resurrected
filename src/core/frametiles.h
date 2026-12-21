// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

// A set of square tiles of an image of w x h pixels: what of it changed, so only that is copied.
class FrameTiles {
public:
	static constexpr int kSide = 64;

	// Another size empties the set.
	void Fit(int w, int h);
	// The tiles the rectangle touches, cut to the image.
	void Add(int left, int top, int right, int bottom);
	// Of a set of the same size.
	void Add(const FrameTiles &other);
	void AddAll();
	void Clear();
	bool Any() const;
	int Width() const { return w_; }
	int Height() const { return h_; }

	// each(left, top, right, bottom) for every run of tiles side by side.
	template <class F> void Runs(F &&each) const
	{
		for (int r = 0; r < rows_; r++) {
			const uint8_t *row = &on_[static_cast<size_t>(r) * cols_];
			for (int c = 0; c < cols_; c++) {
				if (!row[c]) continue;
				const int first = c;
				while (c < cols_ && row[c]) c++;
				each(first * kSide, r * kSide, (std::min)(c * kSide, w_), (std::min)((r + 1) * kSide, h_));
			}
		}
	}

private:
	int w_ = 0, h_ = 0, cols_ = 0, rows_ = 0;
	std::vector<uint8_t> on_;
};

// The tiles of `where` from one image to another, both of its size.
void CopyTiles(std::vector<uint32_t> &to, const std::vector<uint32_t> &from, const FrameTiles &where);
// The same, only those that differ, which are added to `changed`.
void CopyChangedTiles(std::vector<uint32_t> &to, const std::vector<uint32_t> &from, const FrameTiles &where, FrameTiles &changed);
