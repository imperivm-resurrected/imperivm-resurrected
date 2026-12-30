// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/loading.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>

#include "ui/uikit.h"

namespace ui {

void PaintSkeleton(Painter &p, int x, int y, int w, int h)
{
	p.Fill(x, y, w, h, pal::raised);
	const int bandW = 420, period = 1500, span = 1920 + bandW;
	const int center = -bandW / 2 + static_cast<int>(static_cast<int64_t>(GetTickCount() % period) * span / period);
	const struct {
		int half;
		COLORREF c;
	} layers[] = {{bandW / 2, RGB(0x21, 0x1d, 0x1a)}, {bandW / 3, RGB(0x26, 0x22, 0x1f)}, {bandW / 6, RGB(0x2b, 0x27, 0x23)}};
	for (const auto &layer : layers) {
		const int x0 = std::max(x, center - layer.half), x1 = std::min(x + w, center + layer.half);
		if (x1 > x0) p.Fill(x0, y, x1 - x0, h, layer.c);
	}
}

void PaintLoading(Painter &p, int x, int y, int w, int h)
{
	PaintSkeleton(p, x, y, w, h);
	const int r = std::max(7, std::min(22, std::min(w, h) * 11 / 40));
	p.Spinner(x + w / 2, y + h / 2, r, std::max(3, std::min(8, r / 3)), GetTickCount());
}

}
