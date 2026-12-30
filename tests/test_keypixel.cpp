// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <cmath>
#include <cstdlib>

#include "check.h"
#include "core/keypixel.h"

namespace {
const uint16_t kKey = 0x8421;

int Blend(int colour, int under, double alpha) { return static_cast<int>(std::lround(colour * alpha + under * (1 - alpha))); }

uint16_t Over(const int (&c)[3], int under, double alpha)
{
	return static_cast<uint16_t>(Blend(c[0], under, alpha) << 10 | Blend(c[1], under, alpha) << 5 | Blend(c[2], under, alpha));
}

void Plain()
{
	CHECK_EQ(SeeThroughPixel(0, 0x7fff, kKey), kKey);
	CHECK_EQ(SeeThroughPixel(0, 0x7fff, kWorldKeyShade), kWorldKeyShade);
	CHECK_EQ(SeeThroughPixel(0x1234, 0x1234, kKey), 0x1234);
	CHECK_EQ(SeeThroughPixel(0, 0, kKey), 0);
	CHECK_EQ(KeyPixelArgb(kWorldKeyShade), 0x80000000u);
	// The shadow of a sprite: half of what is under it.
	const uint32_t shadow = KeyPixelArgb(SeeThroughPixel(0, 0x3def, kKey));
	CHECK_EQ(shadow & 0xffffffu, 0u);
	CHECK(std::abs(static_cast<int>(shadow >> 24) - 128) <= 1);
}

// What the presenter shows over any ground is near what the game would have drawn there.
void Blended()
{
	const int colours[][3] = {{31, 24, 6}, {4, 4, 4}, {0, 31, 0}, {20, 10, 2}};
	int worst = 0, taken = 0;
	for (const auto &c : colours) {
		for (int a = 0; a <= 16; a++) {
			const double alpha = a / 16.0;
			const uint16_t p = SeeThroughPixel(Over(c, 0, alpha), Over(c, 31, alpha), kKey);
			if (p != kKey && (p & 0x8000) && !(p & 0x7000)) taken++;
			for (int ground = 0; ground <= 31; ground += 31) {
				const uint32_t argb = p == kKey ? 0 : p & 0x8000 ? KeyPixelArgb(p) : 0xff000000u | (p >> 10 & 31) * 255 / 31 << 16 | (p >> 5 & 31) * 255 / 31 << 8 | (p & 31) * 255 / 31;
				for (int i = 0; i < 3; i++) {
					const int shown = static_cast<int>(argb >> (16 - 8 * i) & 255) + ground * 255 / 31 * static_cast<int>(255 - (argb >> 24)) / 255;
					worst = (std::max)(worst, std::abs(shown - Blend(c[i], ground, alpha) * 255 / 31));
				}
			}
		}
	}
	CHECK_EQ(taken, 0);
	CHECK(worst <= 28);
	printf("see-through pixels: %d of 255 away at most\n", worst);
}

// What the interface blends onto the picture: over the key the world shows through what is left, over the game's own pixels nothing does.
void BlendedOn()
{
	CHECK_EQ(OpacityOver(0, 0), 0u);
	CHECK_EQ(OpacityOver(0, 255), 0xff000000u);
	int wrong = 0, worst = 0;
	for (unsigned a = 1; a < 256; a++) {
		if (OpacityOver(0xff123456u, a) != 0xff000000u) wrong++;
		for (unsigned under = 0; under < 255; under += 5) {
			// White at that opacity over a grey as light as its own lets it be.
			const unsigned c = (255 * a + under * (255 - a)) >> 8;
			const uint32_t was = under * 0x01010101u, now = OpacityOver(was, a) | c * 0x010101u;
			if (!IsSeeThrough(now, was)) wrong++;
			const int shows = static_cast<int>(255 - (now >> 24)), should = static_cast<int>((255 - under) * (255 - a) / 255);
			worst = (std::max)(worst, std::abs(shows - should));
		}
	}
	CHECK_EQ(wrong, 0);
	CHECK(worst <= 1);
	// GDI leaves no opacity, over the key or over a shade.
	CHECK(!IsSeeThrough(0x00808080u, 0));
	CHECK(!IsSeeThrough(0x00000000u, 0x80000000u));
	CHECK(!IsSeeThrough(0xff808080u, 0xff123456u));
	// The shade of ui::DimBackdrop over the key.
	CHECK(IsSeeThrough(0x80000000u, 0));
}
}

// A colour laid over black and over white tells its opacity, and comes out multiplied by it.
static void OpacityOfTwoPaints()
{
	for (int alpha = 0; alpha <= 255; alpha += 5) {
		uint32_t black = 0, white = 0;
		for (int shift = 0; shift < 24; shift += 8) {
			const uint32_t colour = 40u + static_cast<uint32_t>(shift) * 8;
			black |= colour * alpha / 255 << shift;
			white |= (colour * alpha + 255u * (255 - alpha)) / 255 << shift;
		}
		const uint32_t argb = SeeThroughArgb(black, white);
		CHECK_EQ(argb & 0xffffffu, black);
		CHECK(std::abs(static_cast<int>(argb >> 24) - alpha) <= 1);
		if (alpha > 0) CHECK(IsSeeThrough(argb, 0));
	}
	CHECK_EQ(SeeThroughArgb(0x123456u, 0x123456u), 0xff123456u);
	CHECK_EQ(SeeThroughArgb(0u, 0xffffffu), 0u);
}

int main()
{
	OpacityOfTwoPaints();
	BlendedOn();
	Plain();
	Blended();
	return test::Summary("keypixel");
}
