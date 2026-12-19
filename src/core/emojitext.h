// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>

// Which characters of a UTF-16 text are emojis drawn in colour.
namespace emojitext {

inline uint32_t CodePointAt(const std::wstring &s, size_t i, size_t &units)
{
	units = 1;
	if (i >= s.size()) return 0;
	const uint32_t a = static_cast<uint16_t>(s[i]);
	if (a < 0xd800 || a > 0xdbff || i + 1 >= s.size()) return a;
	const uint32_t b = static_cast<uint16_t>(s[i + 1]);
	if (b < 0xdc00 || b > 0xdfff) return a;
	units = 2;
	return 0x10000 + ((a - 0xd800) << 10) + (b - 0xdc00);
}

// A picture of the screens' own inside a text (a gesture of the room's chat) is one character, from Unicode's private ones.
const uint32_t kFirstPicture = 0xe9a0, kLastPicture = 0xe9ff;
inline int PictureAt(const std::wstring &s, size_t i)
{
	const uint32_t c = i < s.size() ? static_cast<uint16_t>(s[i]) : 0;
	return c >= kFirstPicture && c <= kLastPicture ? static_cast<int>(c - kFirstPicture) : -1;
}

inline int Pictures(const std::wstring &s)
{
	int count = 0;
	for (size_t i = 0; i < s.size(); i++) count += PictureAt(s, i) >= 0;
	return count;
}

// The text with its first `most` pictures only.
inline std::wstring WithPictures(const std::wstring &s, int most)
{
	std::wstring out;
	for (size_t i = 0; i < s.size(); i++) {
		if (PictureAt(s, i) < 0 || most-- > 0) out += s[i];
	}
	return out;
}

// The emojis Unicode draws in colour by default, and the crossed swords, the shield and the heart, which the room's panel sends
// without the mark that asks for colour.
inline bool ColorByDefault(uint32_t c)
{
	struct Range {
		uint32_t from, to;
	};
	static const Range kRanges[] = {
		{0x231a, 0x231b}, {0x23e9, 0x23ec}, {0x23f0, 0x23f0}, {0x23f3, 0x23f3}, {0x25fd, 0x25fe}, {0x2614, 0x2615}, {0x2648, 0x2653},
		{0x267f, 0x267f}, {0x2693, 0x2694}, {0x26a1, 0x26a1}, {0x26aa, 0x26ab}, {0x26bd, 0x26be}, {0x26c4, 0x26c5}, {0x26ce, 0x26ce},
		{0x26d4, 0x26d4}, {0x26ea, 0x26ea}, {0x26f2, 0x26f3}, {0x26f5, 0x26f5}, {0x26fa, 0x26fa}, {0x26fd, 0x26fd}, {0x2705, 0x2705},
		{0x270a, 0x270b}, {0x2728, 0x2728}, {0x274c, 0x274c}, {0x274e, 0x274e}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2764, 0x2764},
		{0x2795, 0x2797}, {0x27b0, 0x27b0}, {0x27bf, 0x27bf}, {0x2b1b, 0x2b1c}, {0x2b50, 0x2b50}, {0x2b55, 0x2b55}, {0x1f004, 0x1f004},
		{0x1f0cf, 0x1f0cf}, {0x1f18e, 0x1f18e}, {0x1f191, 0x1f19a}, {0x1f201, 0x1f201}, {0x1f21a, 0x1f21a}, {0x1f22f, 0x1f22f},
		{0x1f232, 0x1f236}, {0x1f238, 0x1f23a}, {0x1f250, 0x1f251}, {0x1f300, 0x1f64f}, {0x1f680, 0x1f6ff}, {0x1f7e0, 0x1f7eb},
		{0x1f7f0, 0x1f7f0}, {0x1f900, 0x1faff},
	};
	size_t lo = 0, hi = std::size(kRanges);
	while (lo < hi) {
		const size_t mid = (lo + hi) / 2;
		if (c > kRanges[mid].to) lo = mid + 1;
		else hi = mid;
	}
	return lo < std::size(kRanges) && c >= kRanges[lo].from;
}

// The units of the emoji that starts at `i`, with its skin tone and what is joined to it, or of the picture; 0 when there is neither.
inline size_t LengthAt(const std::wstring &s, size_t i)
{
	const uint32_t kColorMark = 0xfe0f, kJoiner = 0x200d;
	size_t units = 0, at = i;
	const uint32_t first = CodePointAt(s, at, units);
	// A digit, "#" and the like are emojis with the mark of colour, and keys with one more.
	if (first < 0x2000) {
		const bool key = first == '#' || first == '*' || (first >= '0' && first <= '9');
		if ((!key && first != 0xa9 && first != 0xae) || i + 1 >= s.size() || s[i + 1] != kColorMark) return 0;
		return key && i + 2 < s.size() && s[i + 2] == 0x20e3 ? 3 : 2;
	}
	if (PictureAt(s, i) >= 0) return 1;
	size_t next = 0;
	if (!ColorByDefault(first) && CodePointAt(s, at + units, next) != kColorMark) return 0;
	for (;;) {
		at += units;
		uint32_t c = CodePointAt(s, at, units);
		if (c == kColorMark) {
			at += units;
			c = CodePointAt(s, at, units);
		}
		if (c >= 0x1f3fb && c <= 0x1f3ff) {
			at += units;
			c = CodePointAt(s, at, units);
		}
		if (c != kJoiner) return at - i;
		size_t joined = 0;
		if (CodePointAt(s, at + units, joined) < 0x2000) return at - i;
		at += units;
		units = joined;
	}
}

inline bool Any(const std::wstring &s)
{
	for (size_t i = 0; i < s.size(); i++) {
		if ((static_cast<uint16_t>(s[i]) >= 0x2000 || (i + 1 < s.size() && s[i + 1] == 0xfe0f)) && LengthAt(s, i)) return true;
	}
	return false;
}

}
