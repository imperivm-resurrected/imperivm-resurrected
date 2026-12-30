// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/clanemblemart.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/clanemblem_data.h"

namespace {

const double kPi = 3.14159265358979;
// Below this height the shadows and the inner line only dirty the picture, and the rim is thicker to be seen at all.
const int kSmall = 40;

struct Point {
	double x, y;
};
using Polygon = std::vector<Point>;

// a c e / b d f, as the pieces are placed.
struct Matrix {
	double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
	Point At(double x, double y) const { return {a * x + c * y + e, b * x + d * y + f}; }
	double Scale() const { return std::sqrt(std::fabs(a * d - b * c)); }
};

Matrix PlaceLayer(const ClanEmblem &e, const ClanLayer &l, double kx, double ky)
{
	const ClanPiece &shape = kClanShapes[e.shape];
	const double s = shape.scale / 10000.0, turn = l.turn * kPi / 180, c = std::cos(turn), n = std::sin(turn), sx = l.flip ? -s * l.wide : s * l.wide, sy = s * l.high;
	Matrix m;
	m.a = c * sx;
	m.b = n * sx;
	m.c = -n * sy;
	m.d = c * sy;
	m.e = 50 + l.x - m.a * 50 - m.c * 50;
	m.f = shape.middle + l.y - m.b * 50 - m.d * 50;
	m.a *= kx;
	m.c *= kx;
	m.e *= kx;
	m.b *= ky;
	m.d *= ky;
	m.f *= ky;
	return m;
}

// A grid of samples: a colour and whether something is there. Pieces are painted hard-edged on it and averaged afterwards, so two that
// share an edge leave no seam.
struct Grid {
	int w, h;
	std::vector<uint8_t> px;
	// What was painted lies within these, the last ones left out.
	int x0, y0, x1 = 0, y1 = 0;
	Grid(int width, int height) : w(width), h(height), px(static_cast<size_t>(width) * height, 0), x0(width), y0(height) {}
	void Clear()
	{
		for (int y = y0; y < y1; y++) std::fill(px.begin() + static_cast<ptrdiff_t>(y) * w + x0, px.begin() + static_cast<ptrdiff_t>(y) * w + x1, static_cast<uint8_t>(0));
		x0 = w;
		y0 = h;
		x1 = y1 = 0;
	}
};

struct Crossing {
	float x;
	int turn;
};

// Sets `value` in the samples inside the polygons, by the even-odd rule or, without it, by how many times they turn round the sample.
void Fill(Grid &g, const std::vector<Polygon> &polygons, bool evenOdd, uint8_t value)
{
	double top = 1e9, bottom = -1e9;
	for (const Polygon &p : polygons) {
		for (const Point &q : p) {
			top = std::min(top, q.y);
			bottom = std::max(bottom, q.y);
		}
	}
	const int y0 = std::max(0, static_cast<int>(std::ceil(top - 0.5))), y1 = std::min(g.h - 1, static_cast<int>(std::floor(bottom - 0.5)));
	if (y1 < y0) return;
	const auto each = [&](auto edge) {
		for (const Polygon &p : polygons) {
			for (size_t i = 0; i < p.size(); i++) {
				Point a = p[i], b = p[(i + 1) % p.size()];
				if (a.y == b.y) continue;
				const int turn = a.y < b.y ? 1 : -1;
				if (turn < 0) std::swap(a, b);
				edge(a, b, turn, std::max(y0, static_cast<int>(std::ceil(a.y - 0.5))), std::min(y1, static_cast<int>(std::ceil(b.y - 0.5)) - 1));
			}
		}
	};
	// The crossings of all the rows in one block, each row's from ends[y - y0]: counted first, then put in their place.
	std::vector<int> ends(static_cast<size_t>(y1 - y0 + 2), 0);
	each([&](const Point &, const Point &, int, int from, int to) {
		for (int y = from; y <= to; y++) ends[static_cast<size_t>(y - y0 + 1)]++;
	});
	for (size_t i = 1; i < ends.size(); i++) ends[i] += ends[i - 1];
	std::vector<Crossing> all(static_cast<size_t>(ends.back()));
	std::vector<int> next(ends.begin(), ends.end() - 1);
	each([&](const Point &a, const Point &b, int turn, int from, int to) {
		const double step = (b.x - a.x) / (b.y - a.y);
		for (int y = from; y <= to; y++) {
			const Crossing c = {static_cast<float>(a.x + (y + 0.5 - a.y) * step), turn};
			int at = next[static_cast<size_t>(y - y0)]++;
			for (; at > ends[static_cast<size_t>(y - y0)] && all[static_cast<size_t>(at - 1)].x > c.x; at--) all[static_cast<size_t>(at)] = all[static_cast<size_t>(at - 1)];
			all[static_cast<size_t>(at)] = c;
		}
	});
	for (int y = y0; y <= y1; y++) {
		const Crossing *row = all.data() + ends[static_cast<size_t>(y - y0)];
		const int crossings = ends[static_cast<size_t>(y - y0 + 1)] - ends[static_cast<size_t>(y - y0)];
		uint8_t *line = &g.px[static_cast<size_t>(y) * g.w];
		int inside = 0;
		for (int i = 0; i + 1 < crossings; i++) {
			inside += evenOdd ? 1 : row[i].turn;
			if (evenOdd ? !(inside & 1) : !inside) continue;
			const int x0 = std::max(0, static_cast<int>(std::ceil(row[i].x - 0.5f))), x1 = std::min(g.w, static_cast<int>(std::ceil(row[i + 1].x - 0.5f)));
			if (x1 <= x0) continue;
			std::fill(line + x0, line + x1, value);
			g.x0 = std::min(g.x0, x0);
			g.x1 = std::max(g.x1, x1);
			g.y0 = std::min(g.y0, y);
			g.y1 = std::max(g.y1, y + 1);
		}
	}
}

void AddTurned(std::vector<Polygon> &out, Polygon p)
{
	double area = 0;
	for (size_t i = 0; i < p.size(); i++) area += p[i].x * p[(i + 1) % p.size()].y - p[(i + 1) % p.size()].x * p[i].y;
	if (area < 0) std::reverse(p.begin(), p.end());
	out.push_back(std::move(p));
}

// A line `width` thick along the points, with round ends and corners, as polygons that all turn the same way so that they add up.
void Thicken(std::vector<Polygon> &out, const Polygon &line, bool closed, double width)
{
	const double r = width / 2;
	const int sides = std::max(8, std::min(24, static_cast<int>(r * 3)));
	const size_t n = line.size(), segments = closed ? n : n - 1;
	for (size_t i = 0; i < segments; i++) {
		const Point a = line[i], b = line[(i + 1) % n];
		const double dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
		if (len < 1e-6) continue;
		const double nx = -dy / len * r, ny = dx / len * r;
		AddTurned(out, {{a.x + nx, a.y + ny}, {b.x + nx, b.y + ny}, {b.x - nx, b.y - ny}, {a.x - nx, a.y - ny}});
	}
	for (size_t i = 0; i < n; i++) {
		// The corners of a flattened curve hardly turn: only the others show a gap.
		if (closed || (i > 0 && i + 1 < n)) {
			const Point a = line[(i + n - 1) % n], b = line[i], c = line[(i + 1) % n];
			const double u = std::atan2(b.y - a.y, b.x - a.x), v = std::atan2(c.y - b.y, c.x - b.x);
			double turn = std::fabs(v - u);
			if (turn > kPi) turn = 2 * kPi - turn;
			if (turn * r < 0.35) continue;
		}
		Polygon disc;
		for (int k = 0; k < sides; k++) disc.push_back({line[i].x + r * std::cos(2 * kPi * k / sides), line[i].y + r * std::sin(2 * kPi * k / sides)});
		AddTurned(out, std::move(disc));
	}
}

Polygon RunPoints(const ClanRun &run, const Matrix &m)
{
	Polygon p;
	p.reserve(static_cast<size_t>(run.count));
	for (int i = 0; i < run.count; i++) {
		const ClanPoint &q = kClanPoints[run.first + i];
		p.push_back(m.At(static_cast<double>(q.x) / kClanPointScale, static_cast<double>(q.y) / kClanPointScale));
	}
	return p;
}

std::vector<Polygon> OpPolygons(const ClanDraw &op, const Matrix &m)
{
	std::vector<Polygon> out;
	for (int r = 0; r < op.runs; r++) {
		const ClanRun &run = kClanRuns[op.firstRun + r];
		Polygon p = RunPoints(run, m);
		if (op.width) Thicken(out, p, run.closed != 0, static_cast<double>(op.width) / kClanPointScale * m.Scale());
		else out.push_back(std::move(p));
	}
	return out;
}

const uint8_t kInk = 1, kDetail = 2;

void DrawPiece(Grid &g, const ClanPiece &piece, const Matrix &m)
{
	for (int i = 0; i < piece.ops; i++) {
		const ClanDraw &op = kClanOps[piece.firstOp + i];
		Fill(g, OpPolygons(op, m), op.evenOdd != 0, op.detail ? kDetail : kInk);
	}
}

void Mix(uint32_t &c, uint32_t with, double part)
{
	uint32_t out = 0;
	for (int shift = 16; shift >= 0; shift -= 8) {
		const double u = (c >> shift) & 0xff, v = (with >> shift) & 0xff;
		out |= static_cast<uint32_t>(u + (v - u) * part + 0.5) << shift;
	}
	c = out;
}

int Samples(int h)
{
	return h < kSmall ? 6 : h <= 280 ? 4 : 3;
}

// How many of the n x n samples of each pixel have something.
std::vector<uint8_t> Cover(const std::vector<uint8_t> &on, int w, int h, int n)
{
	std::vector<uint8_t> out(static_cast<size_t>(w) * h, 0);
	for (int y = 0; y < h * n; y++) {
		const uint8_t *line = &on[static_cast<size_t>(y) * (static_cast<size_t>(w) * n)];
		uint8_t *to = &out[static_cast<size_t>(y / n) * w];
		for (int x = 0; x < w; x++) {
			for (int i = 0; i < n; i++) to[x] = static_cast<uint8_t>(to[x] + (*line++ != 0));
		}
	}
	return out;
}

// The samples averaged n x n to a pixel, premultiplied.
void Average(std::vector<uint32_t> &out, const std::vector<uint32_t> &colour, const std::vector<uint8_t> &on, const std::vector<uint8_t> &cover, int w, int h, int n)
{
	const int all = n * n;
	const size_t gw = static_cast<size_t>(w) * n;
	std::vector<uint8_t> part(static_cast<size_t>(all) * 255 + 1);
	for (size_t i = 0; i < part.size(); i++) part[i] = static_cast<uint8_t>((static_cast<int>(i) + all / 2) / all);
	out.assign(static_cast<size_t>(w) * h, 0);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			const size_t to = static_cast<size_t>(y) * w + x;
			const int count = cover[to];
			if (!count) continue;
			// Red and blue are added in the halves of one number: 36 samples of 255 fit in 16 bits.
			uint32_t rb = 0, g = 0;
			for (int j = 0; j < n; j++) {
				const size_t line = (static_cast<size_t>(y) * n + j) * gw + static_cast<size_t>(x) * n;
				for (int i = 0; i < n; i++) {
					if (count < all && !on[line + i]) continue;
					const uint32_t c = colour[line + i];
					rb += c & 0xff00ff;
					g += (c >> 8) & 0xff;
				}
			}
			out[to] = static_cast<uint32_t>(part[static_cast<size_t>(count) * 255]) << 24 | static_cast<uint32_t>(part[rb >> 16]) << 16 | static_cast<uint32_t>(part[g]) << 8 | part[rb & 0xffff];
		}
	}
}

// Mix for many samples with the same colour.
class Blend {
public:
	Blend(uint32_t with, double part)
	{
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i * 0x010101;
			Mix(c, with, part);
			for (int k = 0; k < 3; k++) to_[k][i] = static_cast<uint8_t>(c >> (8 * k));
		}
	}
	uint32_t operator()(uint32_t c) const { return static_cast<uint32_t>(to_[2][(c >> 16) & 0xff]) << 16 | static_cast<uint32_t>(to_[1][(c >> 8) & 0xff]) << 8 | to_[0][c & 0xff]; }

private:
	uint8_t to_[3][256];
};

// Samples in a row with the same value.
struct Span {
	size_t from, to;
	uint8_t value;
};

template <class Value> std::vector<Span> SpansOf(int w, int x0, int y0, int x1, int y1, Value value)
{
	std::vector<Span> out;
	for (int y = y0; y < y1; y++) {
		const size_t line = static_cast<size_t>(y) * w;
		for (int x = x0; x < x1;) {
			const uint8_t v = value(x, y);
			const int from = x++;
			while (x < x1 && value(x, y) == v) x++;
			if (v) out.push_back({line + from, line + x, v});
		}
	}
	return out;
}

std::vector<Span> SpansOf(const Grid &g)
{
	return SpansOf(g.w, g.x0, g.y0, g.x1, g.y1, [&](int x, int y) { return g.px[static_cast<size_t>(y) * g.w + x]; });
}

bool SamePlace(const ClanLayer &a, const ClanLayer &b)
{
	return a.symbol == b.symbol && a.x == b.x && a.y == b.y && a.wide == b.wide && a.high == b.high && a.turn == b.turn && a.flip == b.flip;
}

bool Inside(const std::vector<Polygon> &polygons, bool evenOdd, double x, double y)
{
	int turns = 0;
	for (const Polygon &p : polygons) {
		for (size_t i = 0; i < p.size(); i++) {
			const Point &a = p[i], &b = p[(i + 1) % p.size()];
			if ((a.y <= y) == (b.y <= y)) continue;
			if (a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y) > x) turns += evenOdd ? 1 : a.y < b.y ? 1 : -1;
		}
	}
	return evenOdd ? (turns & 1) != 0 : turns != 0;
}

}

struct ClanEmblemSheet::Work {
	// A layer's samples, and those its shadow reaches beyond them.
	struct Art {
		ClanLayer place;
		std::vector<Span> ink, shadow;
	};
	// The emblem samples of one state: the colours, and the ink on top of each, since one symbol casts no shadow on another of its colour,
	// so that several make one figure.
	struct Samples {
		std::vector<uint32_t> colour, top;
	};

	ClanEmblem drawn;
	int w = 0, h = 0, n = 0, gw = 0, gh = 0;
	double kx = 1, ky = 1;
	bool small = false;
	Grid mark{0, 0};
	// Of the shape and the field, whatever their colours.
	std::vector<uint8_t> shape, field, on, cover;
	std::vector<Span> inner, rim;
	std::vector<float> rimPart;
	// In the colours of the emblem: the bare field, which is also what a hole shows, and the rim.
	std::vector<uint32_t> bare, rimInk;
	std::vector<Art> arts;
	// The emblem up to the layer that changed last, to go on from there.
	Samples under, all;
	std::vector<ClanLayer> underLayers;
	std::vector<uint32_t> px;

	void Outline(const ClanEmblem &e)
	{
		Matrix box;
		box.a = kx;
		box.d = ky;
		const std::vector<Polygon> outline = OpPolygons(kClanOps[kClanShapes[e.shape].firstOp], box);
		const auto along = [&](double units) {
			std::vector<Polygon> line;
			for (const Polygon &p : outline) Thicken(line, p, true, units * box.Scale());
			return line;
		};
		mark = Grid(gw, gh);
		Fill(mark, outline, false, 1);
		shape = mark.px;
		mark.Clear();
		const ClanPiece &piece = kClanFields[e.field];
		DrawPiece(mark, piece, box);
		if (!piece.ops && e.field) Fill(mark, along(27), false, 1);
		field = mark.px;
		inner.clear();
		if (!small) {
			mark.Clear();
			Fill(mark, along(8), false, 1);
			inner = SpansOf(mark);
		}
		mark.Clear();
		Fill(mark, along(small ? 7 : 4.6), false, 1);
		rim = SpansOf(mark);
		on = shape;
		double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
		for (const Point &p : outline[0]) {
			x0 = std::min(x0, p.x);
			x1 = std::max(x1, p.x);
			y0 = std::min(y0, p.y);
			y1 = std::max(y1, p.y);
		}
		rimPart.clear();
		for (const Span &r : rim) {
			for (size_t i = r.from; i < r.to; i++) {
				const double t = ((static_cast<double>(i % gw) - x0) / (x1 - x0) + (static_cast<double>(i / gw) - y0) / (y1 - y0)) / 2;
				rimPart.push_back(static_cast<float>(std::max(0.0, std::min(1.0, t))));
				on[i] = 1;
			}
		}
		cover = Cover(on, w, h, n);
		mark.Clear();
	}

	void Colours(const ClanEmblem &e)
	{
		bare.resize(shape.size());
		std::vector<uint32_t> lit[2] = {std::vector<uint32_t>(static_cast<size_t>(gw), e.a), std::vector<uint32_t>(static_cast<size_t>(gw), e.b)};
		// Light from the upper left: dark at both sides, a soft gleam at a third of the width.
		for (int x = 0; x < gw; x++) {
			const double u = (x + 0.5) / gw, t = u < 0.38 ? u / 0.38 : (u - 0.38) / 0.62;
			const double from = u < 0.38 ? 0.3 : 0.07, to = u < 0.38 ? 0.07 : 0.36, grey = u < 0.38 ? t : 1 - t;
			for (std::vector<uint32_t> &c : lit) Mix(c[static_cast<size_t>(x)], static_cast<uint32_t>(255 * grey) * 0x010101u, from + (to - from) * t);
		}
		size_t i = 0;
		for (int y = 0; y < gh; y++) {
			for (int x = 0; x < gw; x++, i++) bare[i] = shape[i] ? lit[field[i] != 0][static_cast<size_t>(x)] : field[i] ? e.b : e.a;
		}
		const uint32_t light = ClanTint(e.rim, 0.5), dark = ClanShade(e.rim, 0.58);
		rimInk.assign(rimPart.size(), light);
		for (size_t k = 0; k < rimInk.size(); k++) Mix(rimInk[k], dark, rimPart[k]);
	}

	Art Draw(const ClanEmblem &e, const ClanLayer &l)
	{
		Art art;
		art.place = l;
		mark.Clear();
		DrawPiece(mark, kClanSymbols[l.symbol], PlaceLayer(e, l, kx, ky));
		art.ink = SpansOf(mark);
		if (small) return art;
		const int sx = static_cast<int>(std::lround(1.0 * kx)), sy = static_cast<int>(std::lround(1.6 * ky));
		art.shadow = SpansOf(gw, mark.x0 + sx, mark.y0 + sy, std::min(mark.x1 + sx, gw), std::min(mark.y1 + sy, gh), [&](int x, int y) {
			return static_cast<uint8_t>(mark.px[static_cast<size_t>(y - sy) * gw + (x - sx)] && !mark.px[static_cast<size_t>(y) * gw + x]);
		});
		return art;
	}

	void Lay(Samples &s, const ClanLayer &l, const Art &art, uint32_t details) const
	{
		uint32_t *colour = s.colour.data(), *top = s.top.data();
		if (l.style == ClanStyle::Cut) {
			for (const Span &r : art.ink) {
				std::copy(bare.begin() + static_cast<ptrdiff_t>(r.from), bare.begin() + static_cast<ptrdiff_t>(r.to), colour + r.from);
				std::fill(top + r.from, top + r.to, kNoInk);
			}
			return;
		}
		const double part = l.opacity / 100.0;
		if (l.style == ClanStyle::Raised) {
			const Blend dim(0, 0.38 * part);
			for (const Span &r : art.shadow) {
				for (size_t i = r.from; i < r.to; i++) {
					if (top[i] != l.ink) colour[i] = dim(colour[i]);
				}
			}
		}
		if (part >= 1) {
			for (const Span &r : art.ink) {
				std::fill(colour + r.from, colour + r.to, r.value == kDetail ? details : l.ink);
				std::fill(top + r.from, top + r.to, l.ink);
			}
			return;
		}
		const Blend ink(l.ink, part), detail(details, part);
		for (const Span &r : art.ink) {
			const Blend &mix = r.value == kDetail ? detail : ink;
			for (size_t i = r.from; i < r.to; i++) colour[i] = mix(colour[i]);
		}
	}

	// The symbols of `s` as one relief of metal: lit from the upper left where its edges go down, softly over the whole of it and sharply
	// at the border, and darker where they were painted darker.
	void Cast(Samples &s, ClanMetal metal) const
	{
		static const uint32_t kRamps[][4] = {{0x3a4249, 0xa9b4bd, 0xeef2f5, 0xffffff}, {0x5a3204, 0xc8922c, 0xf7d777, 0xfff6cf}, {0x250844, 0x7a35c0, 0xc795f5, 0xfbeeff}};
		const uint32_t *ramp = kRamps[static_cast<int>(metal) - 1];
		uint32_t step[256];
		for (int i = 0; i < 256; i++) {
			const double t = i / 255.0 * 3;
			const int from = std::min(2, static_cast<int>(t));
			step[i] = ramp[from];
			Mix(step[i], ramp[from + 1], t - from);
		}
		const auto light = [](uint32_t c) { return (0.3 * ((c >> 16) & 0xff) + 0.59 * ((c >> 8) & 0xff) + 0.11 * (c & 0xff)) / 255; };
		std::vector<float> on(s.top.size(), 0.0f);
		double lights = 0;
		size_t count = 0;
		for (size_t i = 0; i < on.size(); i++) {
			if (s.top[i] == kNoInk) continue;
			on[i] = 1;
			lights += light(s.top[i]);
			count++;
		}
		if (!count) return;
		const double usual = lights / static_cast<double>(count);
		const int wideR = std::max(1, static_cast<int>(gw * 0.0125 + 0.5)), thinR = std::max(1, static_cast<int>(gw * 0.004 + 0.5));
		const std::vector<float> wide = Soft(on, wideR), thin = Soft(on, thinR);
		for (int y = 1; y < gh - 1; y++) {
			for (int x = 1; x < gw - 1; x++) {
				const size_t i = static_cast<size_t>(y) * gw + x;
				if (s.top[i] == kNoInk) continue;
				const auto slope = [&](const std::vector<float> &f, int r) { return ((f[i + 1] - f[i - 1]) * 0.45 + (f[i + gw] - f[i - gw]) * 0.85) * r; };
				const double t = 0.56 - (static_cast<double>(y) / gh - 0.5) * 0.45 + slope(wide, wideR) * 2.1 + slope(thin, thinR) * 1.1 + (light(s.colour[i]) - usual) * 0.8;
				s.colour[i] = step[static_cast<int>(std::max(0.0, std::min(1.0, t)) * 255 + 0.5)];
			}
		}
	}
	// Averaged over 2r + 1 samples each way, twice.
	std::vector<float> Soft(std::vector<float> f, int r) const
	{
		std::vector<float> line(static_cast<size_t>(std::max(gw, gh)));
		const auto run = [&](size_t from, size_t step, int n) {
			for (int i = 0; i < n; i++) line[static_cast<size_t>(i)] = f[from + step * i];
			double sum = 0;
			for (int i = -r; i < n; i++) {
				if (i + r < n) sum += line[static_cast<size_t>(i + r)];
				if (i - r - 1 >= 0) sum -= line[static_cast<size_t>(i - r - 1)];
				if (i >= 0) f[from + step * i] = static_cast<float>(sum / (2 * r + 1));
			}
		};
		for (int pass = 0; pass < 2; pass++) {
			for (int y = 0; y < gh; y++) run(static_cast<size_t>(y) * gw, 1, gw);
			for (int x = 0; x < gw; x++) run(static_cast<size_t>(x), static_cast<size_t>(gw), gh);
		}
		return f;
	}

	static constexpr uint32_t kNoInk = 0xffffffff;
};

ClanEmblemSheet::ClanEmblemSheet() = default;
ClanEmblemSheet::~ClanEmblemSheet() = default;

void ClanEmblemSheet::Drop() { work_.reset(); }

const std::vector<uint32_t> &ClanEmblemSheet::Paint(const ClanEmblem &e, int w, int h, bool quick)
{
	static const std::vector<uint32_t> none;
	if (w <= 0 || h <= 0) return none;
	const int n = quick ? 2 : Samples(h);
	const bool fresh = !work_ || work_->w != w || work_->h != h || work_->n != n;
	if (fresh) work_ = std::make_unique<Work>();
	Work &k = *work_;
	if (!fresh && k.drawn == e) return k.px;
	k.w = w;
	k.h = h;
	k.n = n;
	k.gw = w * n;
	k.gh = h * n;
	k.kx = static_cast<double>(k.gw) / kClanBoxW;
	k.ky = static_cast<double>(k.gh) / kClanBoxH;
	k.small = h < kSmall;
	const bool outline = fresh || k.drawn.shape != e.shape || k.drawn.field != e.field;
	const bool colours = outline || k.drawn.a != e.a || k.drawn.b != e.b || k.drawn.rim != e.rim;
	if (fresh || k.drawn.shape != e.shape) k.arts.clear();
	if (outline) k.Outline(e);
	if (colours) k.Colours(e);

	// Only the symbols that moved are drawn again.
	const size_t count = e.layers.size();
	std::vector<Work::Art> arts(count);
	std::vector<bool> used(k.arts.size(), false);
	std::vector<size_t> missing;
	for (size_t i = 0; i < count; i++) {
		size_t from = i;
		if (from >= k.arts.size() || used[from] || !SamePlace(k.arts[from].place, e.layers[i])) {
			for (from = 0; from < k.arts.size() && (used[from] || !SamePlace(k.arts[from].place, e.layers[i])); from++) {}
		}
		if (from < k.arts.size()) {
			used[from] = true;
			arts[i] = std::move(k.arts[from]);
		}
		else missing.push_back(i);
	}
	for (const size_t i : missing) arts[i] = k.Draw(e, e.layers[i]);
	k.arts = std::move(arts);

	size_t same = 0;
	while (same < count && same < k.drawn.layers.size() && k.drawn.layers[same] == e.layers[same]) same++;
	if (colours || k.underLayers.size() > same || !std::equal(k.underLayers.begin(), k.underLayers.end(), e.layers.begin())) {
		k.under.colour = k.bare;
		k.under.top.assign(k.bare.size(), Work::kNoInk);
		k.underLayers.clear();
	}
	const uint32_t details = ClanShade(e.a, 0.42);
	for (size_t i = k.underLayers.size(); i < same; i++) {
		k.Lay(k.under, e.layers[i], k.arts[i], details);
		k.underLayers.push_back(e.layers[i]);
	}
	k.all = k.under;
	for (size_t i = same; i < count; i++) k.Lay(k.all, e.layers[i], k.arts[i], details);
	if (e.metal != ClanMetal::None) k.Cast(k.all, e.metal);

	const Blend line(0, 0.55);
	for (const Span &r : k.inner) {
		for (size_t i = r.from; i < r.to; i++) k.all.colour[i] = line(k.all.colour[i]);
	}
	size_t at = 0;
	for (const Span &r : k.rim) {
		std::copy(k.rimInk.begin() + static_cast<ptrdiff_t>(at), k.rimInk.begin() + static_cast<ptrdiff_t>(at + r.to - r.from), k.all.colour.begin() + static_cast<ptrdiff_t>(r.from));
		at += r.to - r.from;
	}
	Average(k.px, k.all.colour, k.on, k.cover, w, h, n);
	k.drawn = e;
	return k.px;
}

std::vector<uint32_t> ClanEmblemPixels(const ClanEmblem &e, int w, int h, bool quick)
{
	ClanEmblemSheet sheet;
	return sheet.Paint(e, w, h, quick);
}

std::vector<uint32_t> ClanSymbolPixels(int symbol, uint32_t ink, uint32_t under, int size)
{
	if (size <= 0 || symbol < 0 || symbol >= kClanSymbolCount) return {};
	const int n = Samples(size), g = size * n;
	Matrix m;
	// The horns, blades and wings of a few symbols go a little over their square.
	m.a = m.d = g / 108.0;
	m.e = m.f = m.a * 4;
	m.f *= 1.4;
	Grid mark(g, g);
	DrawPiece(mark, kClanSymbols[symbol], m);
	std::vector<uint32_t> colour(mark.px.size(), 0);
	const uint32_t details = ClanShade(under, 0.42);
	for (size_t i = 0; i < colour.size(); i++) colour[i] = mark.px[i] == kDetail ? details : ink;
	std::vector<uint32_t> out;
	Average(out, colour, mark.px, Cover(mark.px, size, size, n), size, size, n);
	return out;
}

int ClanLayerAt(const ClanEmblem &e, double x, double y)
{
	const double near = 2.5;
	const Point around[] = {{0, 0}, {near, 0}, {-near, 0}, {0, near}, {0, -near}};
	for (int i = static_cast<int>(e.layers.size()) - 1; i >= 0; i--) {
		const ClanLayer &l = e.layers[static_cast<size_t>(i)];
		const Matrix m = PlaceLayer(e, l, 1, 1);
		const ClanPiece &piece = kClanSymbols[l.symbol];
		for (int o = 0; o < piece.ops; o++) {
			const ClanDraw &op = kClanOps[piece.firstOp + o];
			const std::vector<Polygon> polygons = OpPolygons(op, m);
			for (const Point &d : around) {
				if (Inside(polygons, op.evenOdd != 0, x + d.x, y + d.y)) return i;
			}
		}
	}
	for (int i = static_cast<int>(e.layers.size()) - 1; i >= 0; i--) {
		ClanSpot c[kClanHandles];
		ClanLayerHandles(e, e.layers[static_cast<size_t>(i)], c);
		if (Inside({{{c[0].x, c[0].y}, {c[1].x, c[1].y}, {c[2].x, c[2].y}, {c[3].x, c[3].y}}}, false, x, y)) return i;
	}
	return -1;
}
