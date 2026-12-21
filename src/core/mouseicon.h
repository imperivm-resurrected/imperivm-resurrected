// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cmath>

// A small mouse with one of its parts filled, to show a button of it among the names of keys. Its box is kMouseIconW as wide as tall.
enum class MousePart { kLeft, kRight, kWheel, kSide };
constexpr double kMouseIconW = 0.72;

// `x` and `y` from 0 to 1 in its box.
inline bool InMouseIcon(MousePart part, double x, double y)
{
	const double dx = std::fabs(x - 0.5) / 0.5, dy = std::fabs(y - 0.5) / 0.5;
	const auto within = [&](double w, double h) { return std::pow(dx / w, 2.8) + std::pow(dy / h, 2.8) <= 1; };
	if (!within(1, 1)) return false;
	if (!within(0.76, 0.83)) return true;
	switch (part) {
	case MousePart::kLeft: return x < 0.46 && y < 0.46;
	case MousePart::kRight: return x > 0.54 && y < 0.46;
	case MousePart::kWheel: return dx < 0.27 && y > 0.18 && y < 0.5;
	default: return x < 0.42 && y > 0.36 && y < 0.64;
	}
}
