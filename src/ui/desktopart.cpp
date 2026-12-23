// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/desktopart.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace ui {
namespace {
// In units of a screen 320 by 180.
struct Canvas {
	int w, h;
	std::vector<uint32_t> &px;

	template <class Cover> void Paint(uint32_t rgb, float alpha, const Cover &cover)
	{
		const float unit = 180.0f / h;
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const float a = alpha * std::clamp(cover((x + 0.5f) * 320 / w, (y + 0.5f) * unit) / unit + 0.5f, 0.0f, 1.0f);
				if (a <= 0) continue;
				uint32_t &d = px[static_cast<size_t>(y) * w + x], out = 0;
				for (int shift = 0; shift <= 16; shift += 8) {
					const float was = static_cast<float>(d >> shift & 0xff), to = static_cast<float>(rgb >> shift & 0xff);
					out |= static_cast<uint32_t>(was + (to - was) * a + 0.5f) << shift;
				}
				d = out;
			}
		}
	}
	void Rect(float l, float t, float rw, float rh, float round, uint32_t rgb, float alpha = 1)
	{
		Paint(rgb, alpha, [=](float x, float y) {
			const float dx = std::fabs(x - l - rw / 2) - rw / 2 + round, dy = std::fabs(y - t - rh / 2) - rh / 2 + round;
			return round - std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) - std::min(std::max(dx, dy), 0.0f);
		});
	}
	// The bar of a window, its three buttons and its page.
	void Window(float l, float t, float rw, float rh, uint32_t bar, uint32_t page)
	{
		Rect(l - 2, t, rw + 4, rh + 5, 6, 0x000000, 0.25f);
		Rect(l, t, rw, rh, 4, page);
		Rect(l, t, rw, 14, 4, bar);
		Rect(l, t + 8, rw, 6, 0, bar);
		const uint32_t mark = 0x5a6472;
		Rect(l + rw - 36, t + 6.5f, 6, 1.4f, 0, mark);
		Rect(l + rw - 24, t + 4, 6, 6, 1, mark);
		Rect(l + rw - 22.8f, t + 5.2f, 3.6f, 3.6f, 0, bar);
		const float cx = l + rw - 9, cy = t + 7;
		Paint(mark, 1, [=](float x, float y) {
			const float a = std::fabs(x - cx), b = std::fabs(y - cy);
			return std::min(0.8f - std::fabs(a - b) * 0.707f, 3.2f - std::max(a, b));
		});
	}
};
}

std::vector<uint32_t> DesktopPicture(int w, int h)
{
	std::vector<uint32_t> px(static_cast<size_t>(std::max(w, 0)) * std::max(h, 0));
	if (px.empty()) return px;
	Canvas c = {w, h, px};
	// Blue, lighter towards the middle, with wide folds of light.
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const float u = (x + 0.5f) / w, v = (y + 0.5f) / h;
			const float glow = std::exp(-((u - 0.62f) * (u - 0.62f) * 5 + (v - 0.55f) * (v - 0.55f) * 6));
			const float fold = 0.5f + 0.5f * std::sin(9 * u + 5 * std::sin(3.2f * v + 2 * u)), k = std::clamp(glow * (0.55f + 0.45f * fold), 0.0f, 1.0f);
			const auto part = [k](float dark, float light) { return static_cast<uint32_t>(dark + (light - dark) * k + 0.5f); };
			px[static_cast<size_t>(y) * w + x] = part(10, 96) << 16 | part(52, 190) << 8 | part(120, 250);
		}
	}
	// The icons down the left side, each with its name.
	const uint32_t icons[] = {0xf5c451, 0xe8eef5, 0x59b36a};
	for (int i = 0; i < 3; i++) {
		const float top = 12 + i * 36.0f;
		c.Rect(14, top, 18, 16, 3, icons[i]);
		if (i == 0) c.Rect(14, top - 3, 9, 6, 2, icons[i]);
		c.Rect(12, top + 20, 22, 3, 1.5f, 0xffffff, 0.85f);
	}
	// A page behind, and the folder in front.
	c.Window(62, 16, 170, 100, 0xd5dde8, 0xffffff);
	c.Rect(72, 38, 60, 6, 2, 0x2f6fd0);
	for (int i = 0; i < 5; i++) c.Rect(72, 52 + i * 10.0f, i % 2 ? 60.0f : 76.0f, 3.5f, 1.5f, 0xb9c3d0);
	c.Window(128, 50, 168, 92, 0xe9eef5, 0xf8fafc);
	c.Rect(128, 64, 40, 74, 0, 0xe3e9f1);
	for (int i = 0; i < 4; i++) c.Rect(134, 72 + i * 12.0f, 27, 4, 2, i == 1 ? 0x2f6fd0 : 0xaab6c5);
	for (int i = 0; i < 6; i++) {
		const float l = 180 + i % 3 * 37.0f, t = 74 + i / 3 * 32.0f;
		c.Rect(l, t - 3, 12, 6, 2, 0xe0a92f);
		c.Rect(l, t, 24, 16, 2, 0xf5c451);
	}
	// The bar, with the four squares of its start button and the programs in the middle, and the clock.
	c.Rect(0, 160, 320, 20, 0, 0xe6edf6);
	for (int i = 0; i < 4; i++) c.Rect(118 + i % 2 * 6.0f, 164.5f + i / 2 * 6.0f, 5, 5, 0.6f, 0x0a78d4);
	const uint32_t programs[] = {0x5a6472, 0xf5c451, 0x2f9e6e, 0x7a5bd0};
	for (int i = 0; i < 4; i++) c.Rect(138 + i * 18.0f, 164.5f, 11, 11, 3, programs[i]);
	c.Rect(156, 177, 11, 1.6f, 0.8f, 0x0a78d4);
	c.Rect(284, 165, 24, 3, 1.5f, 0x5a6472);
	c.Rect(280, 172, 28, 3, 1.5f, 0x5a6472);
	return px;
}

std::vector<uint32_t> ProgramPicture(int w, int h)
{
	std::vector<uint32_t> px(static_cast<size_t>(std::max(w, 0)) * std::max(h, 0), 0xf8fafc);
	if (px.empty()) return px;
	Canvas c = {w, h, px};
	c.Rect(0, 0, 320, 24, 0, 0xd5dde8);
	c.Rect(12, 8, 70, 8, 3, 0xffffff);
	const uint32_t buttons[] = {0x9aa6b5, 0x9aa6b5, 0xd9534f};
	for (int i = 0; i < 3; i++) c.Rect(262 + i * 18.0f, 7, 10, 10, 5, buttons[i]);
	c.Rect(0, 24, 74, 156, 0, 0xe3e9f1);
	for (int i = 0; i < 6; i++) c.Rect(12, 40 + i * 20.0f, 50, 6, 3, i == 1 ? 0x2f6fd0 : 0xaab6c5);
	c.Rect(92, 40, 120, 10, 3, 0x2f6fd0);
	for (int i = 0; i < 7; i++) c.Rect(92, 64 + i * 15.0f, i % 3 == 2 ? 130.0f : 204.0f, 5, 2, 0xb9c3d0);
	return px;
}
}
