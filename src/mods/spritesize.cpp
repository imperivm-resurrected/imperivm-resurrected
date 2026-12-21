// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/spritesize.h"

#include <algorithm>
#include <cctype>
#include <cstring>

bool SpriteSizeReadable(int w, int h)
{
	return w > 0 && h > 0 && w <= kSpriteMaxSide && h <= kSpriteMaxSide;
}

bool SpriteIsBig(int w, int h)
{
	return w > kSpriteBigSide || h > kSpriteBigSide;
}

bool SpriteIsThin(int w, int h)
{
	if (!SpriteSizeReadable(w, h)) return false;
	const long long hi = std::max(w, h), lo = std::min(w, h);
	return hi > lo * kSpriteMaxAspect;
}

namespace {

uint32_t U32(const unsigned char *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24;
}

}

SpriteScan SpriteScanDescriptor(const std::function<bool(uint64_t, void *, size_t)> &read, uint64_t size)
{
	SpriteScan out;
	unsigned char head[26];
	if (size < sizeof(head) || !read(0, head, sizeof(head)) || memcmp(head, "IMGRLE", 6) != 0) return out;
	out.descriptor = true;
	const uint32_t columns = U32(head + 18), rows = U32(head + 22);
	if (columns > 4096 || rows > 4096 || static_cast<uint64_t>(columns) * rows > 100000) {
		out.damaged = "the columns and rows are absurd";
		return out;
	}
	uint64_t at = sizeof(head);
	for (uint32_t i = 0, n = columns * rows; i < n; i++) {
		unsigned char rect[16], block[34];
		if (at + sizeof(rect) > size || !read(at, rect, sizeof(rect))) {
			out.damaged = "it ends before its last cell";
			return out;
		}
		at += sizeof(rect);
		const int x0 = static_cast<int>(U32(rect)), y0 = static_cast<int>(U32(rect + 4)), x1 = static_cast<int>(U32(rect + 8)), y1 = static_cast<int>(U32(rect + 12));
		if (x0 > x1 || y0 > y1) continue;
		// RLE2 + width, height, format (2), data size, palette, flag, key = 30 bytes, then "pamm" and an offset, or the data.
		if (at + 30 > size || !read(at, block, 30) || memcmp(block, "RLE2", 4) != 0) {
			out.damaged = "a cell has no RLE2 block";
			return out;
		}
		const int w = static_cast<int>(U32(block + 4)), h = static_cast<int>(U32(block + 8));
		const uint32_t dataSize = U32(block + 14);
		out.cells++;
		if (w != x1 - x0 + 1 || h != y1 - y0 + 1) out.mismatch++;
		if (SpriteIsBig(w, h)) {
			out.big++;
			if (std::max(w, h) > std::max(out.bigW, out.bigH)) out.bigW = w, out.bigH = h;
		}
		if (SpriteIsThin(w, h)) {
			out.thin++;
			if (out.thin == 1 || static_cast<long long>(std::max(w, h)) * std::min(out.thinW, out.thinH) > static_cast<long long>(std::max(out.thinW, out.thinH)) * std::min(w, h)) out.thinW = w, out.thinH = h;
		}
		at += 30;
		if (at + 4 <= size && read(at, block, 4) && memcmp(block, "pamm", 4) == 0) at += 8;
		else at += dataSize;
		if (at > size) {
			out.damaged = "the data of a cell is past its end";
			return out;
		}
	}
	return out;
}

std::string SpriteEntityFolder(const std::string &file)
{
	std::string s = file;
	for (char &c : s) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	const size_t slash = s.rfind('/');
	return slash == std::string::npos ? std::string() : s.substr(0, slash);
}

std::string SpriteFolder(const std::string &path)
{
	return SpriteEntityFolder(path);
}
