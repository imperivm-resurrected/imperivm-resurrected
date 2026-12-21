// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/emoji.h"

#include <d2d1.h>
#include <d2d1_1.h>
#include <dwrite.h>

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "core/emojitext.h"
#include "core/log.h"
#include "ui/uikit.h"

namespace ui {
namespace {
// A DIB of its own with a DC to draw on it.
struct Bitmap {
	HDC dc = nullptr;
	HBITMAP bmp = nullptr;
	HGDIOBJ old = nullptr;
	uint32_t *bits = nullptr;
	Bitmap(HDC like, int w, int h)
	{
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = w;
		bi.bmiHeader.biHeight = -h;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		bi.bmiHeader.biCompression = BI_RGB;
		void *data = nullptr;
		bmp = CreateDIBSection(like, &bi, DIB_RGB_COLORS, &data, nullptr, 0);
		if (!bmp || !data) return;
		dc = CreateCompatibleDC(like);
		old = SelectObject(dc, bmp);
		bits = static_cast<uint32_t *>(data);
		memset(bits, 0, static_cast<size_t>(w) * h * 4);
	}
	~Bitmap()
	{
		if (dc) {
			SelectObject(dc, old);
			DeleteDC(dc);
		}
		if (bmp) DeleteObject(bmp);
	}
	Bitmap(const Bitmap &) = delete;
	Bitmap &operator=(const Bitmap &) = delete;
};

template <class T> void Release(T *&p)
{
	if (p) p->Release();
	p = nullptr;
}

struct ColorText {
	ID2D1Factory *d2d = nullptr;
	IDWriteFactory *write = nullptr;
	ID2D1DCRenderTarget *target = nullptr;
	bool failed = false;
	bool Open()
	{
		if (target) return true;
		if (failed) return false;
		HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d);
		if (SUCCEEDED(hr)) hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&write));
		if (SUCCEEDED(hr)) {
			const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
				D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
			hr = d2d->CreateDCRenderTarget(&props, &target);
		}
		if (SUCCEEDED(hr)) return true;
		Failed(hr);
		return false;
	}
	void Failed(HRESULT hr)
	{
		LogW("ui", "emojis: Direct2D cannot draw them (0x%08lx), so they stay in black and white", static_cast<unsigned long>(hr));
		Release(target);
		Release(write);
		Release(d2d);
		failed = true;
	}
	IDWriteFontFace *face = nullptr;
	bool Has(const std::wstring &emoji)
	{
		if (!Open()) return true;
		if (!face) {
			IDWriteFontCollection *fonts = nullptr;
			IDWriteFontFamily *family = nullptr;
			IDWriteFont *font = nullptr;
			UINT32 index = 0;
			BOOL found = FALSE;
			if (SUCCEEDED(write->GetSystemFontCollection(&fonts)) && SUCCEEDED(fonts->FindFamilyName(L"Segoe UI Emoji", &index, &found)) && found &&
				SUCCEEDED(fonts->GetFontFamily(index, &family)) &&
				SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font))) {
				font->CreateFontFace(&face);
			}
			Release(font);
			Release(family);
			Release(fonts);
			if (!face) return true;
		}
		bool joined = false;
		size_t units = 0;
		for (size_t i = 0; i < emoji.size(); i += units) {
			const UINT32 c = emojitext::CodePointAt(emoji, i, units);
			if (c == 0x200d) joined = true;
			if (c == 0x200d || c == 0xfe0f) continue;
			UINT16 glyph = 0;
			if (FAILED(face->GetGlyphIndices(&c, 1, &glyph)) || !glyph) return false;
		}
		if (!joined) return true;
		// The font has the parts but not always the whole: then they come out side by side.
		IDWriteTextFormat *format = nullptr;
		IDWriteTextLayout *layout = nullptr;
		DWRITE_TEXT_METRICS size = {};
		const float px = 20;
		if (SUCCEEDED(write->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, px, L"",
				&format)) &&
			SUCCEEDED(write->CreateTextLayout(emoji.c_str(), static_cast<UINT32>(emoji.size()), format, 1000, 1000, &layout))) {
			layout->GetMetrics(&size);
		}
		Release(layout);
		Release(format);
		return size.width < px * 2;
	}
	bool Draw(HDC like, const std::wstring &emoji, int side, COLORREF ink, std::vector<uint32_t> &out)
	{
		if (!Open()) return false;
		Bitmap bitmap(like, side, side);
		if (!bitmap.bits) return false;
		IDWriteTextFormat *format = nullptr;
		IDWriteTextLayout *layout = nullptr;
		ID2D1SolidColorBrush *brush = nullptr;
		HRESULT hr = write->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
			static_cast<float>(side), L"", &format);
		const float room = side * 8.0f;
		if (SUCCEEDED(hr)) hr = write->CreateTextLayout(emoji.c_str(), static_cast<UINT32>(emoji.size()), format, room, room, &layout);
		DWRITE_TEXT_METRICS size = {};
		if (SUCCEEDED(hr)) hr = layout->GetMetrics(&size);
		const RECT box = {0, 0, side, side};
		if (SUCCEEDED(hr)) hr = target->BindDC(bitmap.dc, &box);
		if (SUCCEEDED(hr)) {
			const D2D1_COLOR_F color = D2D1::ColorF(GetRValue(ink) / 255.0f, GetGValue(ink) / 255.0f, GetBValue(ink) / 255.0f);
			hr = target->CreateSolidColorBrush(color, &brush);
		}
		if (SUCCEEDED(hr)) {
			// The font's own box is wider than a square: the emoji is made to fit it, in the middle.
			const float scale = std::min(side / std::max(1.0f, size.width), side / std::max(1.0f, size.height) * 1.12f);
			target->BeginDraw();
			target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
				D2D1::Matrix3x2F::Translation((side - size.width * scale) / 2, (side - size.height * scale) / 2));
			target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
			ID2D1DeviceContext *context = nullptr;
			ID2D1RenderTarget *on = target;
			if (SUCCEEDED(target->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void **>(&context))) && context) on = context;
			on->DrawTextLayout(D2D1::Point2F(0, 0), layout, brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
			Release(context);
			hr = target->EndDraw();
		}
		Release(brush);
		Release(layout);
		Release(format);
		if (FAILED(hr)) {
			Failed(hr);
			return false;
		}
		GdiFlush();
		out.assign(bitmap.bits, bitmap.bits + static_cast<size_t>(side) * side);
		return true;
	}
};

using EmojiKey = std::pair<std::wstring, int>;
const size_t kMostDrawn = 4000;
const int kDrawers = 3;

std::mutex g_lock;
std::condition_variable g_wanted;
// The ones drawn; with no pixels, those that could not be.
std::map<EmojiKey, std::vector<uint32_t>> g_drawn;
// The ones to draw, taken from the back, and every one asked for and not drawn yet.
std::deque<EmojiKey> g_queue;
std::set<EmojiKey> g_asked;
bool g_started = false;

std::mutex g_fontLock;
ColorText g_font;
LinePictures g_pictures;

void DrawEmojis()
{
	ColorText text;
	for (;;) {
		EmojiKey key;
		{
			std::unique_lock<std::mutex> lock(g_lock);
			g_wanted.wait(lock, [] { return !g_queue.empty(); });
			key = g_queue.back();
			g_queue.pop_back();
		}
		std::vector<uint32_t> pixels;
		text.Draw(nullptr, key.first, key.second, pal::text, pixels);
		std::lock_guard<std::mutex> lock(g_lock);
		if (g_drawn.size() >= kMostDrawn) g_drawn.clear();
		g_drawn[key] = std::move(pixels);
		g_asked.erase(key);
	}
}

// With the lock held.
void Ask(const EmojiKey &key, bool now)
{
	const bool fresh = g_asked.insert(key).second;
	if (!fresh && !now) return;
	if (!fresh) {
		// Asked for as it shows: before those left behind by the scrolling.
		const auto it = std::find(g_queue.begin(), g_queue.end(), key);
		if (it == g_queue.end() || it == std::prev(g_queue.end())) return;
		g_queue.erase(it);
	}
	if (now) g_queue.push_back(key);
	else g_queue.push_front(key);
	if (!g_started) {
		g_started = true;
		for (int i = 0; i < kDrawers; i++) std::thread(DrawEmojis).detach();
	}
	g_wanted.notify_one();
}

int LineHeight(HDC dc)
{
	TEXTMETRICW tm = {};
	GetTextMetricsW(dc, &tm);
	return std::max<int>(1, tm.tmHeight);
}

// How many times the height of the text a picture takes: a unit is narrower than an emoji, so a little taller it looks as large.
const float kPictureTall = 1.25f;
int PictureHeight(int side) { return static_cast<int>(side * kPictureTall); }

// The room an emoji, or a picture, takes along the line: its box and the gap to the next letter.
int Advance(const std::wstring &line, size_t at, int side)
{
	const int gap = std::max(1, side / 10), picture = emojitext::PictureAt(line, at);
	if (picture < 0) return side + gap;
	return g_pictures.width ? g_pictures.width(picture, PictureHeight(side)) + gap : 0;
}

// The line in pieces, each an emoji or the text between two.
template <class Piece> void Split(const std::wstring &line, Piece piece)
{
	size_t from = 0, i = 0;
	while (i < line.size()) {
		const size_t n = emojitext::LengthAt(line, i);
		if (!n) {
			i++;
			continue;
		}
		if (i > from) piece(from, i - from, false);
		piece(i, n, true);
		i += n;
		from = i;
	}
	if (from < line.size()) piece(from, line.size() - from, false);
}
}

void BlendPicture(HDC dc, int x, int y, int w, int h, const uint32_t *pixels)
{
	if (w <= 0 || h <= 0) return;
	Bitmap bitmap(dc, w, h);
	if (!bitmap.bits) return;
	memcpy(bitmap.bits, pixels, static_cast<size_t>(w) * h * 4);
	const BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
	GdiAlphaBlend(dc, x, y, w, h, bitmap.dc, 0, 0, w, h, blend);
}

void PaintEmoji(HDC dc, int x, int y, int side, const std::wstring &emoji, COLORREF ink)
{
	if (side <= 0) return;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const EmojiKey key(emoji, side);
		const auto it = g_drawn.find(key);
		if (it == g_drawn.end()) {
			Ask(key, true);
			return;
		}
		if (!it->second.empty()) {
			BlendPicture(dc, x, y, side, side, it->second.data());
			return;
		}
	}
	SetTextColor(dc, ink);
	RECT r = {x, y, x + side, y + side};
	DrawTextW(dc, emoji.c_str(), static_cast<int>(emoji.size()), &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
}

void WarmEmoji(const std::wstring &emoji, int side)
{
	if (side <= 0) return;
	std::lock_guard<std::mutex> lock(g_lock);
	const EmojiKey key(emoji, side);
	if (!g_drawn.count(key)) Ask(key, false);
}

bool CanPaintEmoji(const std::wstring &emoji)
{
	std::lock_guard<std::mutex> lock(g_fontLock);
	return g_font.Has(emoji);
}

void SetLinePictures(const LinePictures &pictures) { g_pictures = pictures; }

int LineTall(HDC dc, const std::wstring &line)
{
	const int side = LineHeight(dc);
	for (size_t i = 0; i < line.size(); i++) {
		if (emojitext::PictureAt(line, i) >= 0) return std::max(side, PictureHeight(side));
	}
	return side;
}

std::vector<int> LineEdges(HDC dc, const std::wstring &line)
{
	std::vector<int> edges(line.size(), 0);
	const int side = LineHeight(dc);
	int x = 0;
	Split(line, [&](size_t from, size_t n, bool emoji) {
		if (emoji) {
			x += Advance(line, from, side);
			std::fill(edges.begin() + from, edges.begin() + from + n, x);
			return;
		}
		SIZE sz = {};
		GetTextExtentExPointW(dc, line.c_str() + from, static_cast<int>(n), 0x7fffffff, nullptr, edges.data() + from, &sz);
		for (size_t k = from; k < from + n; k++) edges[k] += x;
		x += std::max<int>(sz.cx, edges[from + n - 1] - x);
	});
	return edges;
}

int LineWidth(HDC dc, const std::wstring &line)
{
	if (!emojitext::Any(line)) return TextExtent(dc, line).cx;
	const int side = LineHeight(dc);
	int x = 0;
	Split(line, [&](size_t from, size_t n, bool emoji) { x += emoji ? Advance(line, from, side) : TextExtent(dc, line.c_str() + from, static_cast<int>(n)).cx; });
	return x;
}

int LineFit(HDC dc, const std::wstring &line, int width)
{
	int count = 0;
	if (!emojitext::Any(line)) {
		SIZE sz = {};
		GetTextExtentExPointW(dc, line.c_str(), static_cast<int>(line.size()), width, &count, nullptr, &sz);
		return std::max(1, count);
	}
	const std::vector<int> edges = LineEdges(dc, line);
	for (size_t i = 0; i < line.size();) {
		const size_t n = std::max<size_t>(1, emojitext::LengthAt(line, i));
		if (edges[i + n - 1] > width) break;
		i += n;
		count = static_cast<int>(i);
	}
	return count ? count : static_cast<int>(std::max<size_t>(1, emojitext::LengthAt(line, 0)));
}

void DrawLine(HDC dc, const RECT &r, const std::wstring &line, COLORREF ink, bool lettersOnly)
{
	const int side = LineHeight(dc), height = LineTall(dc, line), top = r.top + (height - side) / 2;
	int x = r.left;
	Split(line, [&](size_t from, size_t n, bool emoji) {
		if (emoji) {
			const int room = Advance(line, from, side), picture = emojitext::PictureAt(line, from);
			if (lettersOnly) {
				x += room;
				return;
			}
			if (picture < 0) PaintEmoji(dc, x, top, side, line.substr(from, n), ink);
			else if (g_pictures.paint) g_pictures.paint(dc, {x, r.top, x + room, r.top + height}, picture);
			x += room;
			return;
		}
		SetTextColor(dc, ink);
		RECT at = {x, top, r.right, top + side};
		DrawTextW(dc, line.c_str() + from, static_cast<int>(n), &at, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
		x += TextExtent(dc, line.c_str() + from, static_cast<int>(n)).cx;
	});
}

}
