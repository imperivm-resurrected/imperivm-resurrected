// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cmath>

namespace ui {
// How light a colour looks, 0 to 1, and the contrast between two of them, 1 to 21 (WCAG 2).
inline double Luminance(COLORREF c)
{
	const auto part = [](int v) {
		const double s = v / 255.0;
		return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * part(GetRValue(c)) + 0.7152 * part(GetGValue(c)) + 0.0722 * part(GetBValue(c));
}

inline double ContrastOf(COLORREF a, COLORREF b)
{
	const double la = Luminance(a), lb = Luminance(b);
	return ((std::max)(la, lb) + 0.05) / ((std::min)(la, lb) + 0.05);
}

// The colour to write with on a dark background: the same one, or as little lighter as it needs to be read. First as bright as its hue goes,
// which keeps it vivid, and only then towards white.
constexpr double kInkContrast = 4.5;
inline COLORREF ReadableInk(COLORREF c, COLORREF background)
{
	const int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c), most = (std::max)({r, g, b, 1});
	COLORREF ink = c;
	for (int step = 1; step <= 40 && ContrastOf(ink, background) < kInkContrast; step++) {
		const double bright = 1 + (255.0 / most - 1) * (std::min)(step, 20) / 20, white = (std::max)(step - 20, 0) / 20.0;
		const auto lift = [&](int v) { return static_cast<int>(std::lround(v * bright + (255 - v * bright) * white)); };
		ink = RGB(lift(r), lift(g), lift(b));
	}
	return ink;
}
}
