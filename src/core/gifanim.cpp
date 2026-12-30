// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/gifanim.h"

#include <algorithm>
#include <utility>

namespace {
const int kMostSide = 512;
const size_t kMostFrames = 2000;
const int kMostCodes = 4096;
}

size_t GifAnim::SkipBlocks(size_t at) const
{
	while (at < bytes_.size()) {
		const unsigned n = Byte(at);
		if (!n) return at + 1;
		at += n + 1;
	}
	return 0;
}

bool GifAnim::Open(std::string bytes)
{
	*this = GifAnim();
	bytes_ = std::move(bytes);
	if (bytes_.compare(0, 6, "GIF89a") != 0 && bytes_.compare(0, 6, "GIF87a") != 0) return false;
	width_ = static_cast<int>(Word(6));
	height_ = static_cast<int>(Word(8));
	if (width_ < 1 || height_ < 1 || width_ > kMostSide || height_ > kMostSide) return false;
	const unsigned screen = Byte(10);
	size_t at = 13, palette = at, colours = 0;
	if (screen & 0x80) {
		colours = size_t(2) << (screen & 7);
		at += colours * 3;
	}
	Frame f;
	bool whole = false;
	while (at && at < bytes_.size() && !whole) {
		const unsigned kind = Byte(at);
		if (kind == 0x3b) whole = true;
		else if (kind == 0x21) {
			if (Byte(at + 1) == 0xf9 && Byte(at + 2) == 4) {
				const unsigned flags = Byte(at + 3), delay = Word(at + 4);
				f.disposal = (flags >> 2) & 7;
				f.transparent = flags & 1 ? static_cast<int>(Byte(at + 6)) : -1;
				// As the browsers do with the ones that ask for no time at all.
				f.delay = delay <= 1 ? 100 : static_cast<int>(delay) * 10;
			}
			at = SkipBlocks(at + 2);
		}
		else if (kind == 0x2c) {
			f.x = static_cast<int>(Word(at + 1));
			f.y = static_cast<int>(Word(at + 3));
			f.w = static_cast<int>(Word(at + 5));
			f.h = static_cast<int>(Word(at + 7));
			const unsigned flags = Byte(at + 9);
			f.interlaced = (flags & 0x40) != 0;
			at += 10;
			f.palette = palette;
			f.colours = colours;
			if (flags & 0x80) {
				f.palette = at;
				f.colours = size_t(2) << (flags & 7);
				at += f.colours * 3;
			}
			f.data = at;
			if (f.w < 1 || f.h < 1 || f.x + f.w > width_ || f.y + f.h > height_ || !f.colours || frames_.size() >= kMostFrames) return false;
			frames_.push_back(f);
			f = Frame();
			at = SkipBlocks(at + 1);
		}
		else return false;
	}
	if (!whole || frames_.size() < 2) return false;
	canvas_.assign(static_cast<size_t>(width_) * height_, 0);
	return true;
}

void GifAnim::Clear(const Frame &f)
{
	for (int y = f.y; y < f.y + f.h; y++) std::fill_n(canvas_.begin() + static_cast<size_t>(y) * width_ + f.x, f.w, 0u);
}

void GifAnim::Next()
{
	if (frames_.empty()) return;
	if (!next_) std::fill(canvas_.begin(), canvas_.end(), 0u);
	else {
		const Frame &before = frames_[next_ - 1];
		if (before.disposal == 2) Clear(before);
		else if (before.disposal == 3) canvas_ = saved_;
	}
	const Frame &f = frames_[next_];
	if (f.disposal == 3) saved_ = canvas_;
	Paint(f);
	delay_ = f.delay;
	next_ = (next_ + 1) % frames_.size();
}

void GifAnim::Paint(const Frame &f)
{
	const size_t area = static_cast<size_t>(f.w) * f.h;
	pixels_.clear();
	pixels_.reserve(area);
	const unsigned minBits = Byte(f.data);
	if (minBits < 2 || minBits > 8) return;
	const int clear = 1 << minBits, end = clear + 1;
	uint16_t prefix[kMostCodes];
	uint8_t suffix[kMostCodes], first[kMostCodes], stack[kMostCodes + 1];
	for (int i = 0; i < clear; i++) {
		prefix[i] = 0;
		suffix[i] = first[i] = static_cast<uint8_t>(i);
	}
	size_t at = f.data + 1, left = 0;
	uint32_t hold = 0;
	unsigned held = 0, bits = minBits + 1;
	int codes = end + 1, last = -1;
	while (pixels_.size() < area) {
		while (held < bits) {
			if (!left) {
				left = Byte(at++);
				if (!left) break;
			}
			hold |= static_cast<uint32_t>(Byte(at++)) << held;
			held += 8;
			left--;
		}
		if (held < bits) break;
		const int code = static_cast<int>(hold & ((1u << bits) - 1));
		hold >>= bits;
		held -= bits;
		if (code == end) break;
		if (code == clear) {
			bits = minBits + 1;
			codes = end + 1;
			last = -1;
			continue;
		}
		// The code being made now is the last one with its own first colour after it.
		if (code > codes || (code == codes && last < 0) || (last < 0 && code >= clear)) break;
		int walk = code == codes ? last : code, n = 0;
		const uint8_t head = first[walk];
		if (code == codes) stack[n++] = head;
		while (walk >= clear) {
			stack[n++] = suffix[walk];
			walk = prefix[walk];
		}
		stack[n++] = suffix[walk];
		while (n && pixels_.size() < area) pixels_.push_back(stack[--n]);
		if (last >= 0 && codes < kMostCodes) {
			prefix[codes] = static_cast<uint16_t>(last);
			suffix[codes] = head;
			first[codes] = first[last];
			codes++;
			if (codes == 1 << bits && bits < 12) bits++;
		}
		last = code;
	}
	auto row = [&](int source, int y) {
		const size_t from = static_cast<size_t>(source) * f.w;
		uint32_t *to = &canvas_[static_cast<size_t>(f.y + y) * width_ + f.x];
		for (int x = 0; x < f.w && from + x < pixels_.size(); x++) {
			const int c = pixels_[from + x];
			if (c == f.transparent || static_cast<size_t>(c) >= f.colours) continue;
			const size_t rgb = f.palette + static_cast<size_t>(c) * 3;
			to[x] = 0xff000000u | Byte(rgb) << 16 | Byte(rgb + 1) << 8 | Byte(rgb + 2);
		}
	};
	int source = 0;
	if (!f.interlaced) {
		for (int y = 0; y < f.h; y++) row(source++, y);
		return;
	}
	const int start[] = {0, 4, 2, 1}, step[] = {8, 8, 4, 2};
	for (int pass = 0; pass < 4; pass++) {
		for (int y = start[pass]; y < f.h; y += step[pass]) row(source++, y);
	}
}
