// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

// Emojis in colour inside a line of GDI text, which draws them in black and white. Each one takes a square as tall as the line, so
// what measures the text and what draws it agree whatever font Windows has for them.
namespace ui {

// Lays a picture with transparency (premultiplied, 0xAARRGGBB) over the DC, within its clip.
void BlendPicture(HDC dc, int x, int y, int w, int h, const uint32_t *pixels);

// An emoji takes some 15 ms to draw the first time, so threads of their own draw them: until one is ready its place stays empty.
void PaintEmoji(HDC dc, int x, int y, int side, const std::wstring &emoji, COLORREF ink);
// Has one drawn for later, after those on screen.
void WarmEmoji(const std::wstring &emoji, int side);

// Whether the font of emojis has it: Windows' own lacks the newest ones.
bool CanPaintEmoji(const std::wstring &emoji);

// The pictures of the screens' own (emojitext::PictureAt), which the line leaves room for and whoever sets this paints.
struct LinePictures {
	// The width of a picture `height` tall.
	int (*width)(int picture, int height) = nullptr;
	void (*paint)(HDC dc, const RECT &r, int picture) = nullptr;
};
void SetLinePictures(const LinePictures &pictures);
// A line with a picture is a little taller than its letters, with the text in the middle.
int LineTall(HDC dc, const std::wstring &line);

// Where each character of the line ends, in pixels from its start, in the font the DC has selected.
std::vector<int> LineEdges(HDC dc, const std::wstring &line);
int LineWidth(HDC dc, const std::wstring &line);
// How many characters of the line fit in `width`, without cutting an emoji in two: at least its first one.
int LineFit(HDC dc, const std::wstring &line, int width);
// The line from the rectangle's left and top, in one row. With `lettersOnly` the emojis and pictures leave their place empty: for the
// shadow and the outline under a line.
void DrawLine(HDC dc, const RECT &r, const std::wstring &line, COLORREF ink, bool lettersOnly = false);

}
