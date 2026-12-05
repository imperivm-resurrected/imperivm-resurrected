// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <vector>

#include "game/zoomsprite.h"

int main()
{
	CHECK_EQ(ZoomSpriteLevel(8191), 8);
	CHECK_EQ(ZoomSpriteLevel(8192), 16);
	CHECK_EQ(ZoomSpriteLevel(16384), 32);
	int x = 0, w = 0, y = 0, h = 0;
	// A 28x18 building on a 512x384 base map. The screen doubles x and stretches y by 1.5.
	CHECK(ZoomSpriteAxis(4016, -80, 8111, 16, 28, 73, 1096, x, w));
	CHECK_EQ(x, 555);
	CHECK_EQ(w, 56);
	CHECK(ZoomSpriteAxis(2896, -176, 5967, 16, 18, 27, 602, y, h));
	CHECK_EQ(y, 300);
	CHECK_EQ(h, 27);
	CHECK(ZoomSpriteAxis(2896 - 128, -176, 5967, 16, 18, 27, 602, y, h));
	CHECK_EQ(y, 288);
	// The native half-width truncates an odd sprite before it is stretched.
	CHECK(ZoomSpriteAxis(1024, 0, 16383, 32, 15, 17, 1040, x, w));
	CHECK_EQ(x, 65);
	CHECK_EQ(w, 30);
	CHECK(!ZoomSpriteAxis(0, 10, 10, 16, 15, 17, 1040, x, w));

	const std::vector<float> source = {0, 1, 1, 0, 0, 0, 0, 1, 0, 0};
	std::vector<float> alpha;
	ZoomSpriteAlpha(source, 5, 2, alpha, 5, 2);
	CHECK(alpha == source);
	ZoomSpriteAlpha(source, 5, 2, alpha, 10, 2);
	CHECK(alpha[0] == 0.0f);
	CHECK(alpha[2] == 0.75f);
	CHECK(alpha[4] == 1.0f);
	CHECK(alpha[8] == 0.0f);
	return test::Summary("zoomsprite");
}
