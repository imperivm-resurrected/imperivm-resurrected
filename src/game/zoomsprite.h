// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

// The base map's compositor (00616f10) reduces the projected world by powers of two until its width is below 1024.
inline int ZoomSpriteLevel(int worldWidth)
{
	int level = 1;
	while (worldWidth / level >= 1024) level *= 2;
	return level;
}

// It places the sprite on the base bitmap at an integer centre minus half the full sprite (transparent margins included).
// Stretch those two edges with the picture, including when the map is letterboxed or stretched differently in x and y.
inline bool ZoomSpriteAxis(int position, int worldBegin, int worldEnd, int level, int spriteSize, int screenBegin, int screenEnd, int &first, int &size)
{
	if (worldEnd <= worldBegin || level < 1 || spriteSize < 1 || screenEnd <= screenBegin) return false;
	const int bitmapSize = worldEnd / level - worldBegin / level + 1;
	if (bitmapSize < 2) return false;
	const int64_t worldSize = static_cast<int64_t>(worldEnd) - worldBegin + 1;
	const int64_t centre = (static_cast<int64_t>(position) - worldBegin) * (bitmapSize - 1) / worldSize;
	const int64_t start = centre - spriteSize / 2;
	const double scale = (screenEnd - screenBegin + 1.0) / bitmapSize;
	first = screenBegin + static_cast<int>(std::lround(start * scale));
	size = static_cast<int>(std::lround((start + spriteSize) * scale)) - (first - screenBegin);
	return size > 0;
}

inline void ZoomSpriteAlpha(const std::vector<float> &source, int sw, int sh, std::vector<float> &out, int w, int h)
{
	auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= sw || y >= sh ? 0.0f : source[static_cast<size_t>(y) * sw + x]; };
	out.resize(static_cast<size_t>(w) * h);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const float u = (x + 0.5f) * sw / w - 0.5f, v = (y + 0.5f) * sh / h - 0.5f;
			const int ix = static_cast<int>(std::floor(u)), iy = static_cast<int>(std::floor(v));
			const float fx = u - ix, fy = v - iy;
			out[static_cast<size_t>(y) * w + x] = (at(ix, iy) * (1 - fx) + at(ix + 1, iy) * fx) * (1 - fy) +
				(at(ix, iy + 1) * (1 - fx) + at(ix + 1, iy + 1) * fx) * fy;
		}
	}
}
