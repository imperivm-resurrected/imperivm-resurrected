// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstdint>

// The pixels of the game's RGB555 picture that let the world under it through. They have the top bit, which no pixel the game draws has:
// the key (0x8421, nothing drawn), kWorldKeyShade (half a shade) and, with something in bits 12 to 14, a see-through pixel: those bits are
// its eighths of opacity and the other twelve its colour, four bits a channel.
constexpr uint16_t kWorldKeyShade = 0x8000;

// The pixel something see-through leaves, from what it gives drawn over black and over white. `under` is what to keep where it draws nothing.
inline uint16_t SeeThroughPixel(uint16_t black, uint16_t white, uint16_t under)
{
	const int b[3] = {black >> 10 & 31, black >> 5 & 31, black & 31}, w[3] = {white >> 10 & 31, white >> 5 & 31, white & 31};
	const int through = (std::max)(0, (w[0] - b[0]) + (w[1] - b[1]) + (w[2] - b[2]));
	const int eighths = 8 - (through * 8 + 46) / 93;
	if (eighths <= 0) return under;
	if (eighths >= 8) return static_cast<uint16_t>(black & 0x7fff);
	int out = 0x8000 | eighths << 12;
	for (int i = 0; i < 3; i++) {
		const int whole = (std::min)(15, (b[i] * 8 * 15 + eighths * 31 / 2) / (eighths * 31));
		out |= whole << (8 - 4 * i);
	}
	return static_cast<uint16_t>(out);
}

// An ARGB pixel, its colour multiplied by its opacity, over one of the picture.
inline uint16_t ArgbOver555(uint16_t under, uint32_t argb)
{
	const unsigned a = argb >> 24;
	if (!a) return under;
	const auto over = [&](unsigned ground) {
		unsigned out = 0;
		for (int i = 0; i < 3; i++) {
			const unsigned was = under & 0x8000 ? ground : under >> (10 - 5 * i) & 31u;
			const unsigned now = ((argb >> (16 - 8 * i) & 255u) * 31u + was * (255u - a) + 127u) / 255u;
			out |= (std::min)(31u, now) << (10 - 5 * i);
		}
		return static_cast<uint16_t>(out);
	};
	return under & 0x8000 ? SeeThroughPixel(over(0), over(31), under) : over(0);
}

// A pixel with the top bit other than the key as ARGB, its colour multiplied by its opacity.
inline uint32_t KeyPixelArgb(uint16_t p)
{
	const unsigned eighths = p >> 12 & 7;
	if (!eighths) return 0x80000000u;
	const auto part = [&](int shift) { return ((p >> shift & 15u) * 17u * eighths + 4u) / 8u; };
	return (eighths * 255u + 4u) / 8u << 24 | part(8) << 16 | part(4) << 8 | part(0);
}

// The same from two pixels of 32 bits: what something see-through gives over black and over white, as ARGB with its colour multiplied by
// its opacity.
inline uint32_t SeeThroughArgb(uint32_t black, uint32_t white)
{
	int through = 0, most = 0;
	for (int shift = 0; shift < 24; shift += 8) {
		through += (std::max)(0, static_cast<int>(white >> shift & 255) - static_cast<int>(black >> shift & 255));
		most = (std::max)(most, static_cast<int>(black >> shift & 255));
	}
	return static_cast<uint32_t>((std::max)(most, 255 - (through + 1) / 3)) << 24 | (black & 0xffffff);
}

// The opacity, in the top byte, of an ARGB pixel with its colour multiplied by it once something of opacity a (0 to 255) is blended over
// it. What is blended onto the game's picture has to leave this: the world shows through what is left, and with the pixel made opaque its
// empty places, which are black, would show instead.
inline uint32_t OpacityOver(uint32_t under, unsigned a)
{
	return (255u - (255u - (under >> 24)) * (255u - a) / 255u) << 24;
}

// Whether a pixel painted over `was` says itself how much shows through it. What GDI paints does not: it leaves no opacity.
inline bool IsSeeThrough(uint32_t now, uint32_t was)
{
	const uint32_t a = now >> 24;
	return a > was >> 24 && (now >> 16 & 255) <= a && (now >> 8 & 255) <= a && (now & 255) <= a;
}
