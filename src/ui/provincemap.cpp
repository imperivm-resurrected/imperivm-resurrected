// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <mutex>
#include <vector>

#include "ui/provincemap.h"
#include "ui/fullscreen.h"
#include "ui/provincemap_data.h"
#include "ui/uikit.h"

namespace ui {
namespace {

const int kLands = kProvinces + 1;

// The province of each pixel, from 1; 0 for the sea.
const std::vector<uint8_t> &Lands()
{
	static const std::vector<uint8_t> map = [] {
		std::vector<uint8_t> m;
		m.reserve(static_cast<size_t>(kWarMapW) * kWarMapH);
		for (const uint16_t run : kProvinceRuns) m.insert(m.end(), run & 0x7ff, static_cast<uint8_t>(run >> 11));
		m.resize(static_cast<size_t>(kWarMapW) * kWarMapH);
		return m;
	}();
	return map;
}

// What each pixel of the map on screen is made of, which only its size changes.
struct Dot {
	// The land that covers most of it and the one that covers the rest, with how much of 16 the first has.
	uint8_t land, other, most;
	// How bright the art is there, how close the edge of its province is (255 at it), and whether a border runs through: with another
	// province or with the sea.
	uint8_t relief, edge, border, shore;
};
struct Sheet {
	int w = 0, h = 0;
	double x = 0, y = 0, scale = 0;
	std::vector<Dot> dots;
	std::vector<uint32_t> art;
};

void Build(Sheet &s, int w, int h, double x, double y, double scale)
{
	s.w = w;
	s.h = h;
	s.x = x;
	s.y = y;
	s.scale = scale;
	const size_t n = static_cast<size_t>(w) * h;
	s.dots.assign(n, Dot());
	s.art.assign(n, 0);
	const std::vector<uint8_t> &lands = Lands();
	const Picture *pic = BackdropPicture();
	const auto land = [&](double mx, double my) {
		const int ix = std::max(0, std::min(kWarMapW - 1, static_cast<int>(mx))), iy = std::max(0, std::min(kWarMapH - 1, static_cast<int>(my)));
		return lands[static_cast<size_t>(iy) * kWarMapW + ix];
	};
	const double px = pic ? pic->w / static_cast<double>(kWarMapW) : 0, py = pic ? pic->h / static_cast<double>(kWarMapH) : 0;
	for (int row = 0; row < h; row++) {
		for (int col = 0; col < w; col++) {
			Dot &d = s.dots[static_cast<size_t>(row) * w + col];
			uint8_t found[2] = {}, count[2] = {};
			for (int i = 0; i < 16; i++) {
				const uint8_t l = land((col + (i % 4 + 0.5) / 4 - x) / scale, (row + (i / 4 + 0.5) / 4 - y) / scale);
				if (!count[0] || found[0] == l) found[0] = l, count[0]++;
				else if (!count[1] || found[1] == l) found[1] = l, count[1]++;
			}
			const int first = count[0] >= count[1] ? 0 : 1;
			d.land = found[first];
			d.other = count[1 - first] ? found[1 - first] : d.land;
			d.most = static_cast<uint8_t>(count[first] * 16 / std::max(1, count[0] + count[1]));
			if (!pic) continue;
			const int x0 = std::max(0, static_cast<int>((col - x) / scale * px)), x1 = std::min(pic->w, std::max(x0 + 1, static_cast<int>((col + 1 - x) / scale * px)));
			const int y0 = std::max(0, static_cast<int>((row - y) / scale * py)), y1 = std::min(pic->h, std::max(y0 + 1, static_cast<int>((row + 1 - y) / scale * py)));
			unsigned r = 0, g = 0, b = 0, k = 0;
			for (int sy = y0; sy < y1; sy++) {
				for (int sx = x0; sx < x1; sx++, k++) {
					const uint32_t c = pic->px[static_cast<size_t>(sy) * pic->w + sx];
					r += c >> 16 & 0xff;
					g += c >> 8 & 0xff;
					b += c & 0xff;
				}
			}
			if (!k) continue;
			r /= k, g /= k, b /= k;
			s.art[static_cast<size_t>(row) * w + col] = r << 16 | g << 8 | b;
			d.relief = static_cast<uint8_t>(std::min(255u, std::max(r, g * 3 / 2) * 2));
		}
	}
	// How far each pixel is from the edge of its land, in two passes, and where the borders run.
	std::vector<float> away(n, 1e6f);
	const auto at = [&](int cx, int cy) { return static_cast<size_t>(cy) * w + cx; };
	const int thick = std::max(1, static_cast<int>(scale * 1.6 + 0.5));
	for (int row = 0; row < h; row++) {
		for (int col = 0; col < w; col++) {
			Dot &d = s.dots[at(col, row)];
			const auto touch = [&](int cx, int cy) {
				if (cx < 0 || cy < 0 || cx >= w || cy >= h) return;
				const uint8_t l = s.dots[at(cx, cy)].land;
				if (l == d.land) return;
				if (l && d.land) d.border = 1;
				else d.shore = 1;
				away[at(col, row)] = 0;
			};
			for (int i = 1; i <= thick; i++) touch(col + i, row), touch(col, row + i), touch(col - i + 1, row), touch(col, row - i + 1);
		}
	}
	const float side = 1, cross = 1.4142f;
	for (int row = 0; row < h; row++) {
		for (int col = 0; col < w; col++) {
			float &f = away[at(col, row)];
			if (col) f = std::min(f, away[at(col - 1, row)] + side);
			if (row) f = std::min(f, away[at(col, row - 1)] + side);
			if (row && col) f = std::min(f, away[at(col - 1, row - 1)] + cross);
			if (row && col + 1 < w) f = std::min(f, away[at(col + 1, row - 1)] + cross);
		}
	}
	for (int row = h - 1; row >= 0; row--) {
		for (int col = w - 1; col >= 0; col--) {
			float &f = away[at(col, row)];
			if (col + 1 < w) f = std::min(f, away[at(col + 1, row)] + side);
			if (row + 1 < h) f = std::min(f, away[at(col, row + 1)] + side);
			if (row + 1 < h && col + 1 < w) f = std::min(f, away[at(col + 1, row + 1)] + cross);
			if (row + 1 < h && col) f = std::min(f, away[at(col - 1, row + 1)] + cross);
		}
	}
	for (size_t i = 0; i < n; i++) s.dots[i].edge = static_cast<uint8_t>(255 * std::exp(-away[i] / (scale * 20)) + 0.5);
}

struct Rgb {
	float r, g, b;
};
Rgb Of(uint32_t c) { return {static_cast<float>(c >> 16 & 0xff), static_cast<float>(c >> 8 & 0xff), static_cast<float>(c & 0xff)}; }
Rgb Mix(const Rgb &a, const Rgb &b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
uint32_t Packed(const Rgb &c)
{
	const auto one = [](float v) { return static_cast<uint32_t>(std::max(0.f, std::min(255.f, v + 0.5f))); };
	return 0xff000000u | one(c.r) << 16 | one(c.g) << 8 | one(c.b);
}
// A colour bright enough to be told from the dark land.
Rgb Lit(uint32_t c)
{
	Rgb v = Of(c);
	const float light = 0.3f * v.r + 0.55f * v.g + 0.15f * v.b;
	if (light < 62) v = Mix(v, {200, 194, 184}, (62 - light) / 150);
	if (light > 160) v = Mix({0, 0, 0}, v, 160 / light);
	return v;
}

std::mutex g_mx;
Sheet g_sheet;
std::vector<uint32_t> g_px;
ProvinceMapSpec g_made;

bool Same(const ProvinceMapSpec &a, const ProvinceMapSpec &b)
{
	return a.hot == b.hot && a.chosen == b.chosen && std::equal(std::begin(a.looks), std::end(a.looks), std::begin(b.looks), [](const ProvinceLook &l, const ProvinceLook &k) { return l.owner == k.owner && l.colour == k.colour; });
}

void Colour(const Sheet &s, const ProvinceMapSpec &spec, std::vector<uint32_t> &px)
{
	// By how bright the art is: the colour of each land in its middle and at its edge.
	struct Land {
		uint32_t inner[256], outer[256];
		int owner;
		Rgb line;
	};
	static std::vector<Land> lands(kLands);
	for (int i = 1; i < kLands; i++) {
		Land &l = lands[static_cast<size_t>(i)];
		const ProvinceLook &look = spec.looks[i - 1];
		const bool hot = spec.hot == i - 1, chosen = spec.chosen == i - 1;
		const Rgb c = look.owner ? Lit(look.colour) : Rgb{92, 84, 76};
		l.owner = look.owner;
		l.line = look.owner ? Mix(c, {255, 250, 240}, 0.35f) : Rgb{118, 108, 98};
		for (int v = 0; v < 256; v++) {
			const float relief = v / 255.f, base = (look.owner ? 0.36f : 0.24f) + (hot ? 0.14f : chosen ? 0.1f : 0);
			const float in = base + relief * (look.owner ? 0.5f : 0.42f), out = in + (look.owner ? 0.3f : 0.08f);
			l.inner[v] = Packed({c.r * in + 8, c.g * in + 7, c.b * in + 6});
			l.outer[v] = Packed({c.r * out + 8, c.g * out + 7, c.b * out + 6});
		}
	}
	px.resize(s.dots.size());
	const auto land = [&](const Dot &d, uint8_t which, uint32_t art) {
		if (!which) {
			// The sea: the art itself, darker, and a glow along the shore.
			const Rgb a = Of(art);
			const float shore = d.edge / 255.f * 16;
			return Rgb{a.r * 0.42f + 6 + shore, a.g * 0.42f + 7 + shore, a.b * 0.42f + 9 + shore};
		}
		const Land &l = lands[which];
		return Mix(Of(l.inner[d.relief]), Of(l.outer[d.relief]), d.edge / 255.f);
	};
	for (size_t i = 0; i < s.dots.size(); i++) {
		const Dot &d = s.dots[i];
		Rgb c = land(d, d.land, s.art[i]);
		if (d.most < 16) c = Mix(land(d, d.other, s.art[i]), c, d.most / 16.f);
		if (d.land && (d.border || d.shore)) {
			const Land &l = lands[d.land];
			const bool chosen = spec.chosen == d.land - 1, hot = spec.hot == d.land - 1;
			if (chosen) c = Mix(c, {255, 250, 240}, 0.92f);
			else if (hot) c = Mix(c, {255, 250, 240}, 0.55f);
			else if (d.shore) c = Mix(c, l.line, l.owner ? 0.6f : 0.35f);
			else {
				// Between two clans the border is dark, so both colours stop at it; inside one it is only told.
				const Land &o = lands[d.other];
				const bool other = d.other && d.other != d.land && o.owner != l.owner;
				c = Mix(c, {10, 8, 7}, other || !l.owner ? 0.62f : 0.4f);
			}
		}
		px[i] = Packed(c);
	}
}

}

ProvinceMapPlace ProvinceMapIn(int x, int y, int w, int h)
{
	ProvinceMapPlace m;
	m.scale = std::max(w / static_cast<double>(kWarMapW), h / static_cast<double>(kWarMapH));
	m.x = x + (w - kWarMapW * m.scale) / 2;
	m.y = y + (h - kWarMapH * m.scale) / 2;
	return m;
}

int ProvinceAt(double mapX, double mapY)
{
	if (mapX < 0 || mapY < 0 || mapX >= kWarMapW || mapY >= kWarMapH) return -1;
	return static_cast<int>(Lands()[static_cast<size_t>(mapY) * kWarMapW + static_cast<size_t>(mapX)]) - 1;
}

void PaintProvinceMap(Painter &p, const ProvinceMapSpec &spec)
{
	const RECT r = p.R(spec.x, spec.y, spec.w, spec.h);
	const int w = r.right - r.left, h = r.bottom - r.top;
	if (w <= 0 || h <= 0 || !RectVisible(p.dc, &r)) return;
	const ProvinceMapPlace at = ProvinceMapIn(0, 0, w, h);
	std::lock_guard<std::mutex> lock(g_mx);
	const bool fresh = g_sheet.w != w || g_sheet.h != h;
	if (fresh) Build(g_sheet, w, h, at.x, at.y, at.scale);
	if (fresh || !Same(g_made, spec)) {
		Colour(g_sheet, spec, g_px);
		g_made = spec;
	}
	BlendPixels(p.dc, r.left, r.top, g_px.data(), w, h);
}

}
