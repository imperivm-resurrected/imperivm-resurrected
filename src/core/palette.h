// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once

// The colours of the interface and their default value, as X(name, red, green, blue). ui/uikit.h makes the namespace `pal` from this list, and a
// theme (mods/themes.h) names its overrides by the same names, so a colour is added here and nowhere else. sdk/tools/lib/themes.js lists the
// names too, for the validator: tests/test_themes.js fails when the two differ.
#define IMPERIVM_PALETTE(X) \
	/* surfaces, from the window to the controls */ \
	X(bg, 0x12, 0x11, 0x10) X(panel, 0x18, 0x15, 0x13) X(raised, 0x1c, 0x19, 0x17) X(selected, 0x21, 0x1c, 0x1a) \
	X(field, 0x1f, 0x1b, 0x19) X(button, 0x2a, 0x26, 0x24) X(buttonHover, 0x38, 0x33, 0x2f) X(shadow, 0x08, 0x08, 0x07) \
	/* lines */ \
	X(hairline, 0x2a, 0x27, 0x25) X(edge, 0x33, 0x30, 0x2d) X(lineStrong, 0x3a, 0x35, 0x32) X(edgeHot, 0x5a, 0x55, 0x50) \
	/* text, from the brightest to the faintest; onRed on a red fill, onLight on a light one */ \
	X(text, 0xf1, 0xee, 0xe8) X(body, 0xd9, 0xd6, 0xcf) X(textDim, 0xbd, 0xbb, 0xb4) X(caption, 0x9e, 0x9b, 0x94) \
	X(disabled, 0x6f, 0x6b, 0x66) X(onRed, 0xff, 0xff, 0xff) X(onLight, 0x12, 0x11, 0x10) \
	/* red fills things; redText is the red that reads on dark backgrounds, the brand red fails contrast for small text */ \
	X(red, 0xc4, 0x16, 0x1c) X(redPressed, 0x9c, 0x10, 0x16) X(redText, 0xe3, 0x47, 0x4c) \
	/* a switch that is on but can't be changed (a guest of a room, a locked option): its red, darker */ \
	X(redLocked, 0x6e, 0x16, 0x1a) \
	/* ok and warn are state colours; bad is redText today but its own, so an accent that is not red never turns the errors into it */ \
	X(ok, 0x8c, 0xc8, 0x78) X(bad, 0xe3, 0x47, 0x4c) X(warn, 0xe6, 0xbe, 0x5a) \
	/* the secondary buttons, tabs and segments: a dark block with no border, lighter under the mouse and when chosen */ \
	X(well, 0x22, 0x1e, 0x1b) X(wellHover, 0x2e, 0x29, 0x25) X(wellOn, 0x3a, 0x33, 0x2e)
