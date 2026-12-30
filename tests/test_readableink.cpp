// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "ui/readableink.h"

using namespace ui;

int main()
{
	const COLORREF dark = RGB(0x18, 0x15, 0x13);
	CHECK(ContrastOf(RGB(0, 0, 0), RGB(255, 255, 255)) > 20.9);
	// What already reads stays as the player chose it.
	CHECK(ReadableInk(RGB(240, 210, 60), dark) == RGB(240, 210, 60));
	CHECK(ReadableInk(RGB(255, 255, 255), dark) == RGB(255, 255, 255));
	// Any other is lifted until it reads.
	bool all = true;
	for (int r = 0; r < 256; r += 15) {
		for (int g = 0; g < 256; g += 15) {
			for (int b = 0; b < 256; b += 15) all = all && ContrastOf(ReadableInk(RGB(r, g, b), dark), dark) >= kInkContrast;
		}
	}
	CHECK(all);
	// Still blue, and still red.
	const COLORREF blue = ReadableInk(RGB(20, 30, 160), dark), red = ReadableInk(RGB(120, 0, 0), dark);
	CHECK(GetBValue(blue) > GetRValue(blue) + 40);
	CHECK(GetRValue(red) > GetGValue(red) + 40);
	return test::Summary("readableink");
}
