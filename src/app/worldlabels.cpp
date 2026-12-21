// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "app/worldlabels.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstddef>

#include "ui/uikit.h"

namespace {
const int kPictureW = 1024, kMaxRows = 32;
// Around each text: its rim, and a clear pixel so none bleeds into the next.
const int kPad = 2;

// White on black: how bright a pixel is says how much of it the letters cover.
bool Letter(const std::vector<std::string> &texts, int px, WorldLabels &out, std::vector<uint8_t> &ink)
{
	HDC dc = CreateCompatibleDC(nullptr);
	if (!dc) return false;
	const wchar_t *face = ui::LoadBrandFonts() ? ui::pal::kFontUi : ui::pal::kFontUiFallback;
	// Grey antialiasing: the coloured edges of ClearType would show.
	HFONT font = CreateFontW(-px, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
		DEFAULT_PITCH, face);
	if (!font) {
		DeleteDC(dc);
		return false;
	}
	HGDIOBJ oldFont = SelectObject(dc, font);
	TEXTMETRICW tm = {};
	GetTextMetricsW(dc, &tm);
	out.cellH = static_cast<int>(tm.tmHeight) + 2 * kPad;
	out.cells.clear();
	int x = 0, row = 0;
	for (const std::string &t : texts) {
		SIZE size = {};
		GetTextExtentPoint32A(dc, t.c_str(), static_cast<int>(t.size()), &size);
		const int w = std::min(kPictureW, static_cast<int>(size.cx) + 2 * kPad);
		if (x + w > kPictureW) {
			x = 0;
			row++;
		}
		if (row >= kMaxRows) break;
		out.cells.push_back({x, row * out.cellH, w});
		x += w;
	}
	out.w = kPictureW;
	out.h = (std::min(row, kMaxRows - 1) + 1) * out.cellH;
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = out.w;
	bi.bmiHeader.biHeight = -out.h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
	const bool ok = bmp && bits;
	if (ok) {
		HGDIOBJ oldBmp = SelectObject(dc, bmp);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, RGB(255, 255, 255));
		for (size_t i = 0; i < out.cells.size(); i++)
			TextOutA(dc, out.cells[i].x + kPad, out.cells[i].y + kPad, texts[i].c_str(), static_cast<int>(texts[i].size()));
		GdiFlush();
		const uint32_t *pixels = static_cast<const uint32_t *>(bits);
		ink.resize(static_cast<size_t>(out.w) * out.h);
		for (size_t i = 0; i < ink.size(); i++) ink[i] = static_cast<uint8_t>(pixels[i]);
		SelectObject(dc, oldBmp);
	}
	if (bmp) DeleteObject(bmp);
	SelectObject(dc, oldFont);
	DeleteObject(font);
	DeleteDC(dc);
	return ok;
}
}

bool WorldLabelsMake(const std::vector<std::string> &texts, int px, WorldLabels &out)
{
	std::vector<uint8_t> ink;
	if (texts.empty() || px <= 0 || !Letter(texts, px, out, ink)) return false;
	out.pixels.assign(ink.size(), 0);
	for (const WorldLabels::Cell &c : out.cells) {
		for (int y = c.y; y < c.y + out.cellH; y++) {
			for (int x = c.x; x < c.x + c.w; x++) {
				uint32_t rim = 0;
				for (int sy = std::max(c.y, y - 1); sy <= std::min(c.y + out.cellH - 1, y + 1); sy++) {
					for (int sx = std::max(c.x, x - 1); sx <= std::min(c.x + c.w - 1, x + 1); sx++)
						rim = std::max<uint32_t>(rim, ink[static_cast<size_t>(sy) * out.w + sx]);
				}
				const size_t i = static_cast<size_t>(y) * out.w + x;
				out.pixels[i] = rim << 24 | ink[i] * 0x010101u;
			}
		}
	}
	return true;
}
