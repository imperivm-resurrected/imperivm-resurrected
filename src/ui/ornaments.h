// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

enum Ornament {
	kOrnamentLaurel,  // grows from the lower right to the upper left
	kOrnamentRule,  // a line that swells towards a central lozenge and fades out at both ends
	kOrnamentScreen,
	kOrnamentSound,
	kOrnamentSwords,
	kOrnamentGear,
	kOrnamentKeys,
	kOrnamentPin,  // a map pin: a round head with a hole, tapering to its point at the bottom
	kOrnamentChevron,  // a solid arrowhead pointing right
	kOrnamentFlag,  // a banner flying from a pole, to the right
	kOrnamentMouse,  // a mouse seen from above, its left button solid and the right one outlined
	kOrnamentSteam,  // the Steam logo: a disc with its piston cut out
	kOrnamentBack,  // an arrow pointing left, drawn with a pen: meant for a square
	kOrnamentShields,  // three shields side by side, the middle one in front
	kOrnamentRecent,  // a clock whose rim is an arrow that turns back: meant for a square
	kOrnamentCount
};

// The icons of the ping menu in their own colours: each pixel 0xAARRGGBB, its colour premultiplied, row by row.
enum PingIcon { kPingIconPin, kPingIconSwords, kPingIconVexillum, kPingIconShields };
std::vector<uint32_t> PingIconPixels(PingIcon icon, int width, int height);

// How much of each pixel the ornament covers, 0 to 255, row by row.
std::vector<uint8_t> OrnamentMask(Ornament ornament, int width, int height);
// The same for any shape, which says whether a point of its box, from 0 to 1 on each side, is inside it.
std::vector<uint8_t> ShapeMask(int width, int height, bool (*inside)(double x, double y));
