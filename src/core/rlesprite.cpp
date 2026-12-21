// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/rlesprite.h"

#include <cstring>

namespace {
const uint32_t kModePalette = 1, kModePlayer = 2, kModeShadow = 4;
// How a picture keeps its pixels: a byte each, or none, as only its shape matters.
const uint16_t kOneByte = 1, kMask = 7;
const int kMaxSide = 4096;
const size_t kCellHead = 30;

struct Reader {
	const uint8_t *data;
	size_t size, at = 0;
	bool ok = true;
	template <class T> T Get()
	{
		T v = {};
		if (size - at < sizeof(T)) {
			ok = false;
			return v;
		}
		memcpy(&v, data + at, sizeof(T));
		at += sizeof(T);
		return v;
	}
	bool Skip(size_t n)
	{
		if (size - at < n) return ok = false;
		at += n;
		return true;
	}
};
}

bool ParseSpriteSheet(const uint8_t *data, size_t size, SpriteSheet &out)
{
	out = SpriteSheet();
	if (size < 6 || memcmp(data, "IMGRLE", 6) != 0) return false;
	Reader in = {data, size, 6};
	const uint32_t mode = in.Get<uint32_t>();
	in.Skip(8);
	const uint32_t cols = in.Get<uint32_t>(), rows = in.Get<uint32_t>();
	if (!in.ok || (mode != kModePalette && mode != kModePlayer && mode != kModeShadow) || !cols || !rows || cols > 64 || rows > 1024) return false;
	out.cols = static_cast<int>(cols);
	out.rows = static_cast<int>(rows);
	out.playerColor = mode == kModePlayer;
	out.cells.resize(static_cast<size_t>(cols) * rows);
	for (SpriteCell &c : out.cells) {
		const int32_t x0 = in.Get<int32_t>(), y0 = in.Get<int32_t>(), x1 = in.Get<int32_t>(), y1 = in.Get<int32_t>();
		if (!in.ok) return false;
		if (x0 > x1 || y0 > y1) continue;
		const size_t head = in.at;
		if (size - head < kCellHead || memcmp(data + head, "RLE2", 4) != 0) return false;
		in.Skip(4);
		c.x = x0;
		c.y = y0;
		c.w = in.Get<int32_t>();
		c.h = in.Get<int32_t>();
		const uint16_t format = in.Get<uint16_t>();
		c.size = in.Get<uint32_t>();
		in.Skip(4);
		c.wideRows = in.Get<uint32_t>() != 0;
		in.Skip(4);
		c.mask = format == kMask;
		if ((format != kOneByte && format != kMask) || c.w <= 0 || c.h <= 0 || c.w > kMaxSide || c.h > kMaxSide) return false;
		if (size - in.at >= 8 && memcmp(data + in.at, "pamm", 4) == 0) {
			in.Skip(4);
			c.offset = in.Get<uint32_t>();
			c.outside = true;
		}
		else {
			c.offset = static_cast<uint32_t>(in.at);
			if (!in.Skip(c.size)) return false;
		}
	}
	const uint32_t colors = in.Get<uint32_t>();
	if (!in.ok || colors > 256) return false;
	for (uint32_t i = 0; i < colors; i++) out.palette.push_back(in.Get<uint32_t>() & 0xffffffu);
	return in.ok;
}

bool DecodeSprite(const SpriteCell &cell, const uint8_t *data, size_t size, SpritePixels &out)
{
	out.w = cell.w;
	out.h = cell.h;
	out.index.assign(static_cast<size_t>(cell.w) * cell.h, -1);
	const size_t step = cell.wideRows ? 4 : 2;
	if (size < step * cell.h) return false;
	for (int y = 0; y < cell.h; y++) {
		uint32_t at = 0;
		memcpy(&at, data + y * step, step);
		int x = 0;
		while (x < cell.w) {
			if (at + 2 > size) return false;
			const int skip = data[at], count = data[at + 1];
			at += 2;
			x += skip;
			const int kept = cell.mask ? 0 : count;
			if (at + kept > size || (!skip && !count)) return false;
			for (int k = 0; k < count; k++, x++) {
				if (x < cell.w) out.index[static_cast<size_t>(y) * cell.w + x] = cell.mask ? 0 : data[at + k];
			}
			at += kept;
		}
	}
	return true;
}

uint32_t SpriteColor(const SpriteSheet &sheet, int index, uint32_t player)
{
	if (sheet.playerColor && index < 64) {
		// The entry is the shade's brightness (its upper three bits) and how much of the colour it keeps (the lower three).
		const float light = 0.25f + 0.75f * static_cast<float>(index >> 3) / 7, keep = static_cast<float>(index & 7) / 7;
		uint32_t color = 0;
		for (int shift = 16; shift >= 0; shift -= 8) {
			const float base = static_cast<float>(player >> shift & 255);
			color |= static_cast<uint32_t>((base * keep + (base + 255) * 0.5f * (1 - keep)) * light + 0.5f) << shift;
		}
		return color;
	}
	return index >= 0 && static_cast<size_t>(index) < sheet.palette.size() ? sheet.palette[index] : 0;
}
