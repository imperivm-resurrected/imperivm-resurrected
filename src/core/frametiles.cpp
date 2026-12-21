// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/frametiles.h"

#include <emmintrin.h>

#include <cstring>

namespace {
bool SamePixels(const uint32_t *a, const uint32_t *b, int n)
{
	int x = 0;
	for (; x + 8 <= n; x += 8) {
		const __m128i first = _mm_cmpeq_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i *>(a + x)), _mm_loadu_si128(reinterpret_cast<const __m128i *>(b + x)));
		const __m128i second =
			_mm_cmpeq_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i *>(a + x + 4)), _mm_loadu_si128(reinterpret_cast<const __m128i *>(b + x + 4)));
		if (_mm_movemask_epi8(_mm_and_si128(first, second)) != 0xffff) return false;
	}
	for (; x < n; x++) {
		if (a[x] != b[x]) return false;
	}
	return true;
}
}

void FrameTiles::Fit(int w, int h)
{
	w = std::max(w, 0);
	h = std::max(h, 0);
	if (w == w_ && h == h_) return;
	const int cols = (w + kSide - 1) / kSide, rows = (h + kSide - 1) / kSide;
	on_.assign(static_cast<size_t>(cols) * rows, 0);
	w_ = w;
	h_ = h;
	cols_ = cols;
	rows_ = rows;
}

void FrameTiles::Add(int left, int top, int right, int bottom)
{
	left = std::max(left, 0);
	top = std::max(top, 0);
	right = std::min(right, w_);
	bottom = std::min(bottom, h_);
	if (left >= right || top >= bottom) return;
	for (int r = top / kSide; r <= (bottom - 1) / kSide; r++) {
		for (int c = left / kSide; c <= (right - 1) / kSide; c++) on_[static_cast<size_t>(r) * cols_ + c] = 1;
	}
}

void FrameTiles::Add(const FrameTiles &other)
{
	if (other.w_ != w_ || other.h_ != h_) return;
	for (size_t i = 0; i < on_.size(); i++) on_[i] |= other.on_[i];
}

void FrameTiles::AddAll()
{
	std::fill(on_.begin(), on_.end(), static_cast<uint8_t>(1));
}

void FrameTiles::Clear()
{
	std::fill(on_.begin(), on_.end(), static_cast<uint8_t>(0));
}

bool FrameTiles::Any() const
{
	return std::find(on_.begin(), on_.end(), static_cast<uint8_t>(1)) != on_.end();
}

void CopyTiles(std::vector<uint32_t> &to, const std::vector<uint32_t> &from, const FrameTiles &where)
{
	const size_t w = static_cast<size_t>(where.Width());
	if (to.size() != w * where.Height() || from.size() != to.size()) return;
	where.Runs([&](int left, int top, int right, int bottom) {
		for (int y = top; y < bottom; y++) memcpy(&to[y * w + left], &from[y * w + left], static_cast<size_t>(right - left) * 4);
	});
}

void CopyChangedTiles(std::vector<uint32_t> &to, const std::vector<uint32_t> &from, const FrameTiles &where, FrameTiles &changed)
{
	const size_t w = static_cast<size_t>(where.Width());
	if (to.size() != w * where.Height() || from.size() != to.size()) return;
	where.Runs([&](int left, int top, int right, int bottom) {
		for (int x = left; x < right; x += FrameTiles::kSide) {
			const int n = std::min(FrameTiles::kSide, right - x);
			int y = top;
			while (y < bottom && SamePixels(&to[y * w + x], &from[y * w + x], n)) y++;
			if (y == bottom) continue;
			for (; y < bottom; y++) memcpy(&to[y * w + x], &from[y * w + x], static_cast<size_t>(n) * 4);
			changed.Add(x, top, x + n, bottom);
		}
	});
}
