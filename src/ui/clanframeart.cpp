// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/clanframeart.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "core/clanemblem_data.h"

// The frames are decorations a Roman soldier could win: rivets, beads, a twisted torque, the stakes of a rampart and, for the conqueror,
// the battlements of the crown given to the first one over a wall. Everything is a height lit from the upper left, so all of it is of
// the same metal.
namespace {

const double kPi = 3.14159265358979;
const uint32_t kLine = 0x0d0a08;
// How far the border goes over the shield, and how wide the dark line around every piece is.
const double kInner = -2.6, kEdge = 1.0;
// The middle of the plate, under the foot of the shield.
const double kPlate = 3;

struct Vec {
	double x, y;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y}; }
Vec operator*(Vec a, double k) { return {a.x * k, a.y * k}; }
double Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y; }
double Length(Vec a) { return std::sqrt(Dot(a, a)); }

using Outline = std::vector<Vec>;

uint32_t Between(uint32_t a, uint32_t b, double t)
{
	t = std::max(0.0, std::min(1.0, t));
	uint32_t out = 0;
	for (int shift = 16; shift >= 0; shift -= 8) {
		const double u = (a >> shift) & 0xff, v = (b >> shift) & 0xff;
		out |= static_cast<uint32_t>(u + (v - u) * t + 0.5) << shift;
	}
	return out;
}

// A metal, from its darkest to its shine.
struct Ramp {
	uint32_t base, step[256];
	explicit Ramp(uint32_t metal) : base(metal)
	{
		const uint32_t dark = ClanShade(base, 0.24), light = ClanTint(base, 0.5), shine = ClanTint(base, 0.88);
		for (int i = 0; i < 256; i++) {
			const double t = i / 255.0;
			step[i] = t < 0.5 ? Between(dark, base, t * 2) : t < 0.78 ? Between(base, light, (t - 0.5) / 0.28) : Between(light, shine, (t - 0.78) / 0.22);
		}
	}
	// Where its surface leans by `tilt`: nothing on a flat one, towards where it goes down on the others.
	uint32_t At(Vec tilt, double y) const
	{
		const double lit = (-0.42 * tilt.x - 0.72 * tilt.y + 0.55) / std::sqrt(tilt.x * tilt.x + tilt.y * tilt.y + 1);
		return step[static_cast<int>(std::max(0.0, std::min(1.0, lit * 0.92 + (60 - y) * 0.0016)) * 255 + 0.5)];
	}
};

// The samples of the picture, n x n to a pixel, in the units of the emblem's box.
struct Sheet {
	int gw, gh;
	double k;
	std::vector<uint32_t> px;

	double X(int gx) const { return (gx + 0.5) / k - kClanFrameX; }
	double Y(int gy) const { return (gy + 0.5) / k - kClanFrameY; }
	void Over(size_t i, uint32_t colour, double alpha = 1)
	{
		if (alpha >= 1) {
			px[i] = 0xff000000u | colour;
			return;
		}
		uint32_t out = 0;
		for (int shift = 24; shift >= 0; shift -= 8) {
			const double under = (px[i] >> shift) & 0xff, over = shift == 24 ? 255 : (colour >> shift) & 0xff;
			out |= static_cast<uint32_t>(over * alpha + under * (1 - alpha) + 0.5) << shift;
		}
		px[i] = out;
	}
	template <class Each> void Around(Vec from, Vec to, Each each)
	{
		const int x0 = std::max(0, static_cast<int>((from.x + kClanFrameX) * k)), x1 = std::min(gw - 1, static_cast<int>((to.x + kClanFrameX) * k) + 1);
		const int y0 = std::max(0, static_cast<int>((from.y + kClanFrameY) * k)), y1 = std::min(gh - 1, static_cast<int>((to.y + kClanFrameY) * k) + 1);
		for (int y = y0; y <= y1; y++) {
			for (int x = x0; x <= x1; x++) each(static_cast<size_t>(y) * gw + x, Vec{X(x), Y(y)});
		}
	}
};

// ---------------------------------------------------------------------------------------------------------------
// Pieces

// A solid shape whose edges go down over `bevel`; a large one leaves it all ridges, as a blade.
void Solid(Sheet &s, const Outline &p, uint32_t colour, double bevel, double slope = 1.1)
{
	const Ramp metal(colour);
	Vec from = p[0], to = p[0];
	for (const Vec &q : p) {
		from = {std::min(from.x, q.x), std::min(from.y, q.y)};
		to = {std::max(to.x, q.x), std::max(to.y, q.y)};
	}
	const Vec room = {kEdge, kEdge};
	s.Around(from - room, to + room, [&](size_t i, Vec at) {
		bool inside = false;
		double best = 1e9;
		Vec away = {0, 0};
		for (size_t j = 0; j < p.size(); j++) {
			const Vec a = p[j], b = p[(j + 1) % p.size()], ab = b - a, ap = at - a;
			if ((a.y <= at.y) != (b.y <= at.y) && a.x + (at.y - a.y) * ab.x / ab.y > at.x) inside = !inside;
			const double t = std::max(0.0, std::min(1.0, Dot(ap, ab) / std::max(1e-9, Dot(ab, ab))));
			const Vec d = a + ab * t - at;
			const double far = Dot(d, d);
			if (far < best) {
				best = far;
				away = d;
			}
		}
		best = std::sqrt(best);
		if (!inside && best > kEdge) return;
		if (!inside) return s.Over(i, kLine);
		s.Over(i, metal.At(best < bevel && best > 1e-6 ? away * (slope / best) : Vec{0, 0}, at.y));
	});
}

void Dome(Sheet &s, Vec c, double r, uint32_t colour)
{
	const Ramp metal(colour);
	const double all = r + kEdge * 0.8;
	s.Around(c - Vec{all, all}, c + Vec{all, all}, [&](size_t i, Vec at) {
		const Vec d = at - c;
		const double far = Length(d);
		if (far > all) return;
		if (far >= r) return s.Over(i, kLine);
		s.Over(i, metal.At(d * (1 / std::sqrt(std::max(r * r * 0.06, r * r - far * far))), at.y));
	});
}

// A cut stone in its setting.
void Gem(Sheet &s, Vec c, double r, uint32_t stone, uint32_t metal)
{
	Dome(s, c, r * 1.45, metal);
	const Ramp cut(stone);
	const double all = r * 1.12;
	s.Around(c - Vec{all, all}, c + Vec{all, all}, [&](size_t i, Vec at) {
		const Vec d = at - c;
		const double side = std::floor((std::atan2(d.y, d.x) + kPi / 8) / (kPi / 4)) * (kPi / 4);
		const double far = d.x * std::cos(side) + d.y * std::sin(side);
		if (far > all) return;
		if (far > r) return s.Over(i, kLine);
		const Vec down = {std::cos(side), std::sin(side)};
		uint32_t colour = cut.At(down * (far > r * 0.55 ? 0.95 : 0.0), 60);
		if (far <= r * 0.55) colour = ClanTint(stone, 0.22 - 0.2 * (d.x + d.y) / r);
		s.Over(i, colour);
	});
}

Outline Leaf(Vec root, double angle, double length, double wide, double belly = 0.42)
{
	// Two curves from the root to the point, `belly` along the way at their widest.
	const Vec along = {std::sin(angle), -std::cos(angle)}, across = {std::cos(angle), std::sin(angle)};
	Outline p;
	const int n = 12;
	const auto side = [&](double t) { return wide * std::pow(std::sin(kPi * std::pow(t, std::log(0.5) / std::log(belly))), 0.85) / 2; };
	for (int i = 0; i <= n; i++) p.push_back(root + along * (length * i / n) + across * side(static_cast<double>(i) / n));
	for (int i = n - 1; i > 0; i--) p.push_back(root + along * (length * i / n) - across * side(static_cast<double>(i) / n));
	return p;
}

Outline Mirrored(Outline p)
{
	for (Vec &q : p) q.x = 100 - q.x;
	return p;
}

// ---------------------------------------------------------------------------------------------------------------
// The border

// The edge of a shield, from the middle of its top on clockwise.
struct Edge {
	Outline points;
	std::vector<double> at;
	double length = 0;

	explicit Edge(int shape)
	{
		const ClanRun &run = kClanRuns[kClanOps[kClanShapes[shape].firstOp].firstRun];
		Outline p;
		double area = 0;
		for (int i = 0; i < run.count; i++) {
			const ClanPoint &q = kClanPoints[run.first + i];
			const Vec v = {static_cast<double>(q.x) / kClanPointScale, static_cast<double>(q.y) / kClanPointScale};
			if (p.empty() || Length(v - p.back()) > 1e-3) p.push_back(v);
		}
		if (Length(p.front() - p.back()) < 1e-3) p.pop_back();
		for (size_t i = 0; i < p.size(); i++) area += p[i].x * p[(i + 1) % p.size()].y - p[(i + 1) % p.size()].x * p[i].y;
		if (area < 0) std::reverse(p.begin(), p.end());
		size_t first = 0;
		Vec top = {50, 1e9};
		for (size_t i = 0; i < p.size(); i++) {
			const Vec a = p[i], b = p[(i + 1) % p.size()];
			if ((a.x <= 50) == (b.x <= 50)) continue;
			const double y = a.y + (50 - a.x) * (b.y - a.y) / (b.x - a.x);
			if (y < top.y) {
				top.y = y;
				first = i;
			}
		}
		points.push_back(top);
		for (size_t i = 1; i <= p.size(); i++) {
			const Vec q = p[(first + i) % p.size()];
			if (Length(q - points.back()) > 1e-3) points.push_back(q);
		}
		if (Length(points.back() - top) < 1e-3) points.pop_back();
		for (size_t i = 0; i < points.size(); i++) {
			at.push_back(length);
			length += Length(points[(i + 1) % points.size()] - points[i]);
		}
	}
	// The place `part` of the way round and the way out from it, soft at the corners.
	void Place(double part, Vec &where, Vec &out) const
	{
		const auto on = [&](double s) {
			s = std::fmod(s + length, length);
			const size_t i = static_cast<size_t>(std::upper_bound(at.begin(), at.end(), s) - at.begin()) - 1;
			const Vec a = points[i], b = points[(i + 1) % points.size()];
			return a + (b - a) * ((s - at[i]) / Length(b - a));
		};
		const double s = part * length;
		where = on(s);
		const Vec along = on(s + 2.5) - on(s - 2.5);
		out = Vec{along.y, -along.x} * (1 / Length(along));
	}
	double Bottom() const
	{
		double y = 0;
		for (size_t i = 0; i < points.size(); i++) {
			const Vec a = points[i], b = points[(i + 1) % points.size()];
			if ((a.x <= 50) != (b.x <= 50)) y = std::max(y, a.y + (50 - a.x) * (b.y - a.y) / (b.x - a.x));
		}
		return y;
	}
};

// A point near the edge: how far out it is, which way is out, and how far round.
struct Spot {
	double d;
	Vec out, at;
	double s;
};

// Paints what is from `kInner` to `width` out of the edge, and its shade on the shield.
template <class Paint> void Border(Sheet &s, const Edge &e, double width, Paint paint)
{
	const double reach = std::max(width + kEdge, 8.0) + 0.5;
	std::vector<float> near(s.px.size(), 1e9f);
	std::vector<uint16_t> which(s.px.size(), 0);
	std::vector<uint8_t> inside(s.px.size(), 0);
	const size_t n = e.points.size();
	for (size_t j = 0; j < n; j++) {
		const Vec a = e.points[j], b = e.points[(j + 1) % n], ab = b - a;
		const double whole = Dot(ab, ab);
		s.Around({std::min(a.x, b.x) - reach, std::min(a.y, b.y) - reach}, {std::max(a.x, b.x) + reach, std::max(a.y, b.y) + reach}, [&](size_t i, Vec at) {
			const Vec ap = at - a;
			const double t = std::max(0.0, std::min(1.0, Dot(ap, ab) / whole));
			const Vec off = ap - ab * t;
			const double far = Dot(off, off);
			if (far < near[i]) {
				near[i] = static_cast<float>(far);
				which[i] = static_cast<uint16_t>(j);
			}
		});
	}
	for (int y = 0; y < s.gh; y++) {
		std::vector<double> cuts;
		const double v = s.Y(y);
		for (size_t j = 0; j < n; j++) {
			const Vec a = e.points[j], b = e.points[(j + 1) % n];
			if ((a.y <= v) != (b.y <= v)) cuts.push_back(a.x + (v - a.y) * (b.x - a.x) / (b.y - a.y));
		}
		std::sort(cuts.begin(), cuts.end());
		for (size_t c = 0; c + 1 < cuts.size(); c += 2) {
			for (int x = std::max(0, static_cast<int>((cuts[c] + kClanFrameX) * s.k)); x < s.gw && s.X(x) < cuts[c + 1]; x++) {
				if (s.X(x) >= cuts[c]) inside[static_cast<size_t>(y) * s.gw + x] = 1;
			}
		}
	}
	for (int y = 0; y < s.gh; y++) {
		for (int x = 0; x < s.gw; x++) {
			const size_t i = static_cast<size_t>(y) * s.gw + x;
			if (near[i] > reach * reach) continue;
			const double away = std::sqrt(static_cast<double>(near[i])), d = inside[i] ? -away : away;
			if (d > width + kEdge) continue;
			if (d < kInner) {
				// The border stands over the shield, which it darkens, more under its top.
				const double t = (kInner - d) / 5.4;
				if (t < 1) s.Over(i, 0, (t < 0.15 ? 0.9 : 0.55 * (1 - t) * (1 - t)));
				continue;
			}
			if (d > width) {
				s.Over(i, kLine);
				continue;
			}
			const size_t j = which[i];
			const Vec at = {s.X(x), s.Y(y)}, a = e.points[j], b = e.points[(j + 1) % n], ab = b - a;
			const double t = std::max(0.0, std::min(1.0, Dot(at - a, ab) / Dot(ab, ab)));
			Spot spot = {d, {0, 0}, at, e.at[j] + t * Length(ab)};
			const Vec off = at - (a + ab * t);
			const double far = Length(off);
			spot.out = far > 0.05 ? off * ((inside[i] ? -1 : 1) / far) : Vec{ab.y, -ab.x} * (1 / Length(ab));
			s.Over(i, paint(spot));
		}
	}
}

// How much a rod of radius `r` with its middle at `c` leans at `d`.
double Rod(double d, double c, double r)
{
	const double u = (d - c) / r;
	return u / std::sqrt(std::max(0.12, 1 - u * u));
}

// `each` place of `count` all round, the first at half a step from the top; those under the crest and the plate are left out.
void AllRound(const Edge &e, int count, double top, double bottom, const std::function<void(Vec, Vec)> &each)
{
	for (int i = 0; i < count; i++) {
		const double part = (i + 0.5) / count, s = part * e.length;
		Vec at, out;
		e.Place(part, at, out);
		if (std::min(s, e.length - s) < top || (std::fabs(at.x - 50) < bottom && at.y > 60)) continue;
		each(at, out);
	}
}

struct Look {
	uint32_t metal, inlay, plate, ink;
};
const Look &LookOf(ClanFrame frame)
{
	static const Look kLooks[kClanFrames] = {
		{0, 0, 0, 0},
		{0xb0703c, 0, 0x26170d, 0xf0c79a},
		{0xb9c2cb, 0x20262c, 0x1b2026, 0xf3f6f8},
		{0xdba83c, 0, 0x2a1c08, 0xffe3a0},
		{0x5f6a75, 0, 0x14181c, 0xd5dde4},
		{0xdba83c, 0x5a2391, 0x35105c, 0xffe9b8},
		{0xe3b045, 0x9c1218, 0x6d0a10, 0xfff0cf},
		{0xe6b84a, 0xe9e4d8, 0x16264a, 0xffeebc},
	};
	return kLooks[std::max(0, std::min(kClanFrames - 1, static_cast<int>(frame)))];
}

void Plate(Sheet &s, const Look &look, double y)
{
	const auto six = [&](double w, double h) { return Outline{{50 - w, y}, {50 - w + h * 0.55, y - h}, {50 + w - h * 0.55, y - h}, {50 + w, y}, {50 + w - h * 0.55, y + h}, {50 - w + h * 0.55, y + h}}; };
	Solid(s, six(23, 11.5), look.metal, 2.6);
	Solid(s, six(18, 8), look.plate, 1.2, -0.7);
}

void Bronze(Sheet &s, const Edge &e, const Look &look)
{
	const Ramp metal(look.metal);
	Border(s, e, 5.6, [&](const Spot &p) { return metal.At(p.out * (p.d < -0.9 ? -1.1 : p.d > 3.9 ? 1.1 : 0.0), p.at.y); });
	AllRound(e, 16, 0, 20, [&](Vec at, Vec out) { Dome(s, at + out * 1.5, 1.7, look.metal); });
}

void Silver(Sheet &s, const Edge &e, const Look &look)
{
	const Ramp metal(look.metal);
	Border(s, e, 9, [&](const Spot &p) {
		if (p.d < 1.8) return metal.At(p.out * Rod(p.d, -0.4, 2.3), p.at.y);
		if (p.d > 7) return metal.At(p.out * Rod(p.d, 8, 1.1), p.at.y);
		return look.inlay;
	});
	AllRound(e, static_cast<int>(e.length / 5.1) / 2 * 2, 4, 20, [&](Vec at, Vec out) { Dome(s, at + out * 4.4, 1.9, look.metal); });
	const auto disc = [&](Vec c, double r) {
		Dome(s, c, r, look.metal);
		Dome(s, c, r * 0.72, ClanShade(look.metal, 0.62));
		Dome(s, c, r * 0.4, look.metal);
	};
	Vec at, out;
	e.Place(0, at, out);
	disc(at + out * 4, 9);
	for (const double part : {0.25, 0.75}) {
		e.Place(part, at, out);
		disc(at + out * 3.4, 6.4);
	}
}

// A torque: strands twisted round each other.
uint32_t Twist(const Ramp &metal, const Spot &p, double c, double r, double step)
{
	const double turn = (p.s + (p.d - c) * 1.15) / step, u = turn - std::floor(turn) - 0.5;
	const Vec along = {-p.out.y, p.out.x};
	const uint32_t lit = metal.At(p.out * (Rod(p.d, c, r) * 0.75) + (along + p.out * 0.9) * (u * 2.1), p.at.y);
	return std::fabs(u) > 0.42 ? ClanShade(lit, 0.4) : lit;
}

void Gold(Sheet &s, const Edge &e, const Look &look)
{
	const Ramp metal(look.metal);
	const double step = e.length / std::round(e.length / 7.5);
	Border(s, e, 9.4, [&](const Spot &p) { return p.d < 0 ? metal.At(p.out * Rod(p.d, -1.3, 1.35), p.at.y) : Twist(metal, p, 4.7, 4.7, step); });
	// A palm of five leaves on top.
	const Vec root = e.points[0] + Vec{0, -2};
	for (const double turn : {1.15, 0.6}) {
		const Outline leaf = Leaf(root, turn, turn > 1 ? 17 : 20, 8);
		Solid(s, leaf, look.metal, 99, 0.8);
		Solid(s, Mirrored(leaf), look.metal, 99, 0.8);
	}
	Solid(s, Leaf(root, 0, 24, 9), look.metal, 99, 0.8);
	Dome(s, root + Vec{0, 0.5}, 5, look.metal);
}

void Iron(Sheet &s, const Edge &e, const Look &look)
{
	const Ramp metal(look.metal);
	AllRound(e, static_cast<int>(e.length / 15) / 2 * 2, 13, 22, [&](Vec at, Vec out) {
		const Vec along = {-out.y, out.x}, foot = at + out * 4;
		Solid(s, {foot - along * 4.4, foot + out * 11.5, foot + along * 4.4}, ClanTint(look.metal, 0.15), 99);
	});
	Border(s, e, 7.4, [&](const Spot &p) { return metal.At(p.out * (p.d < -0.6 ? -1.1 : p.d > 5.2 ? 1.1 : 0.0), p.at.y); });
	AllRound(e, static_cast<int>(e.length / 15) / 2 * 2, 13, 22, [&](Vec at, Vec out) { Dome(s, at + out * 2.4, 2.1, ClanTint(look.metal, 0.3)); });
	const Vec top = e.points[0];
	const Outline side = Leaf(top + Vec{5, 0}, 0.62, 22, 8.5, 0.35);
	Solid(s, side, ClanTint(look.metal, 0.15), 99);
	Solid(s, Mirrored(side), ClanTint(look.metal, 0.15), 99);
	Solid(s, Leaf(top + Vec{0, 1}, 0, 31, 12, 0.38), ClanTint(look.metal, 0.3), 99);
	Solid(s, {{38, top.y + 2.5}, {41, top.y - 5}, {59, top.y - 5}, {62, top.y + 2.5}}, look.metal, 1.8);
}

// Two rods with enamel between them.
void Enamelled(Sheet &s, const Edge &e, const Look &look)
{
	const Ramp metal(look.metal), enamel(look.inlay);
	Border(s, e, 10, [&](const Spot &p) {
		if (p.d < 0.6) return metal.At(p.out * Rod(p.d, -1, 1.65), p.at.y);
		if (p.d > 6.4) return metal.At(p.out * Rod(p.d, 8.2, 1.85), p.at.y);
		return enamel.At(p.out * ((3.5 - p.d) * 0.22), p.at.y);
	});
}

void Purple(Sheet &s, const Edge &e, const Look &look)
{
	const uint32_t stone = 0x9b3be0;
	Enamelled(s, e, look);
	AllRound(e, static_cast<int>(e.length / 9) / 2 * 2, 12, 22, [&](Vec at, Vec out) {
		const Vec c = at + out * 3.5, along = {-out.y, out.x};
		Solid(s, {c - along * 2.6, c - out * 1.9, c + along * 2.6, c + out * 1.9}, look.metal, 99, 0.7);
	});
	Vec at, out;
	for (const double part : {0.25, 0.75}) {
		e.Place(part, at, out);
		Gem(s, at + out * 3.6, 4.6, stone, look.metal);
	}
	// The wings of an eagle, from the longest feather to the shortest.
	const Vec root = e.points[0] + Vec{3, -4};
	const double turns[] = {1.7, 1.42, 1.14, 0.84, 0.5}, lengths[] = {37, 39, 35, 28, 20};
	for (int i = 0; i < 5; i++) {
		const Outline feather = Leaf(root, turns[i], lengths[i], 7.4, 0.62);
		Solid(s, feather, look.metal, 99, 0.8);
		Solid(s, Mirrored(feather), look.metal, 99, 0.8);
	}
	Gem(s, e.points[0] + Vec{0, -5}, 6.2, stone, look.metal);
}

void Eagle(Sheet &s, const Edge &e, const Look &look)
{
	const uint32_t stone = 0x2f62d8;
	Enamelled(s, e, look);
	AllRound(e, static_cast<int>(e.length / 13) / 2 * 2, 12, 22, [&](Vec at, Vec out) { Gem(s, at + out * 3.5, 1.5, stone, look.metal); });
	Vec at, out;
	for (const double part : {0.25, 0.75}) {
		e.Place(part, at, out);
		for (const double side : {-1.0, 1.0}) Solid(s, Leaf(at + out * 3, std::atan2(out.x, -out.y) + side * 0.95, 13, 6), look.metal, 99, 0.8);
		Gem(s, at + out * 3.6, 5, stone, look.metal);
	}
	const double y = e.points[0].y;
	// Two rows of feathers a side, the long ones behind, raised as on a legion's standard.
	const double turns[] = {1.78, 1.55, 1.32, 1.09, 0.86, 0.62}, lengths[] = {38, 45, 48, 46, 40, 31};
	for (int i = 0; i < 6; i++) {
		const Outline f = Leaf({54, y - 7}, turns[i], lengths[i], 8.4, 0.66);
		Solid(s, f, ClanShade(look.metal, 0.86), 99, 0.85);
		Solid(s, Mirrored(f), ClanShade(look.metal, 0.86), 99, 0.85);
	}
	const double small[] = {1.62, 1.32, 1.02, 0.7}, reach[] = {25, 28, 27, 22};
	for (int i = 0; i < 4; i++) {
		const Outline f = Leaf({53, y - 8}, small[i], reach[i], 8, 0.6);
		Solid(s, f, ClanTint(look.metal, 0.16), 99, 0.85);
		Solid(s, Mirrored(f), ClanTint(look.metal, 0.16), 99, 0.85);
	}
	for (const double turn : {2.62, 3.66, 2.88, 3.4, 3.1416}) Solid(s, Leaf({50, y - 7}, turn, 19, 6.5, 0.75), ClanShade(look.metal, 0.9), 99, 0.85);
	Solid(s, {{45.5, y - 21}, {43, y - 11}, {45.5, y - 2}, {50, y + 3}, {54.5, y - 2}, {57, y - 11}, {54, y - 21}}, ClanTint(look.metal, 0.1), 99, 0.9);
	// The head looks to its left, with the brow over the eye and the beak hooked.
	Solid(s, {{45, y - 19}, {44.6, y - 26}, {47.5, y - 30.5}, {52.5, y - 31.5}, {56.5, y - 29.6}, {61, y - 27.6}, {62.4, y - 24.4}, {61.4, y - 20.6}, {59.4, y - 23.2}, {56, y - 22.4}, {54.5, y - 19}, {50, y - 16.5}}, ClanTint(look.metal, 0.2), 99, 0.9);
	Solid(s, {{51.6, y - 27.6}, {56.4, y - 26.2}, {53.2, y - 25.2}}, 0x20150a, 99, 0.2);
}

void Conqueror(Sheet &s, const Edge &e, const Look &look)
{
	const uint32_t stone = 0xd9202a;
	AllRound(e, static_cast<int>(e.length / 11.5) / 2 * 2, 21, 24, [&](Vec at, Vec out) {
		const Vec along = {-out.y, out.x}, foot = at + out * 8, head = at + out * 15;
		Solid(s, {foot - along * 3.7, head - along * 3.7, head + along * 3.7, foot + along * 3.7}, look.metal, 1.5);
	});
	Enamelled(s, e, look);
	AllRound(e, static_cast<int>(e.length / 11.5) / 2 * 2, 21, 24, [&](Vec at, Vec out) { Dome(s, at + out * 3.5, 1.7, look.metal); });
	Vec at, out;
	for (const double part : {0.25, 0.75}) {
		e.Place(part, at, out);
		Gem(s, at + out * 3.6, 5, stone, look.metal);
	}
	// The crown.
	const double y = e.points[0].y - 5;
	Solid(s, {{31, y}, {25, y - 21}, {37, y - 11}, {42, y - 24}, {50, y - 13}, {58, y - 24}, {63, y - 11}, {75, y - 21}, {69, y}}, look.metal, 2.2);
	for (const Vec &tip : {Vec{25, y - 21}, Vec{42, y - 24}, Vec{58, y - 24}, Vec{75, y - 21}}) Dome(s, tip, 2.5, look.metal);
	Solid(s, {{29, y - 3}, {71, y - 3}, {69, y + 6}, {31, y + 6}}, look.metal, 1.8);
	Gem(s, {50, y + 1}, 4.2, stone, look.metal);
	for (const double x : {37.5, 62.5}) Dome(s, {x, y + 1.5}, 2, stone);
}

}

double ClanPlateY(int shape)
{
	static const std::vector<double> all = [] {
		std::vector<double> y;
		for (int i = 0; i < kClanShapeCount; i++) y.push_back(kClanFrameY + Edge(i).Bottom() + kPlate);
		return y;
	}();
	return all[static_cast<size_t>(std::max(0, std::min(kClanShapeCount - 1, shape)))];
}

uint32_t ClanPlateInk(ClanFrame frame) { return LookOf(frame).ink; }

std::vector<uint32_t> ClanFramePixels(int shape, ClanFrame frame, int w, int h)
{
	if (w <= 0 || h <= 0 || frame == ClanFrame::None || shape < 0 || shape >= kClanShapeCount) return {};
	const int n = h <= 160 ? 4 : 3;
	Sheet s;
	s.gw = w * n;
	s.gh = h * n;
	s.k = static_cast<double>(s.gh) / kClanFrameH;
	s.px.assign(static_cast<size_t>(s.gw) * s.gh, 0);
	const Edge e(shape);
	const Look &look = LookOf(frame);
	switch (frame) {
	case ClanFrame::Bronze: Bronze(s, e, look); break;
	case ClanFrame::Silver: Silver(s, e, look); break;
	case ClanFrame::Gold: Gold(s, e, look); break;
	case ClanFrame::Iron: Iron(s, e, look); break;
	case ClanFrame::Purple: Purple(s, e, look); break;
	case ClanFrame::Eagle: Eagle(s, e, look); break;
	default: Conqueror(s, e, look); break;
	}
	Plate(s, look, e.Bottom() + kPlate);

	std::vector<uint32_t> out(static_cast<size_t>(w) * h);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			uint32_t sum[4] = {0, 0, 0, 0};
			for (int j = 0; j < n; j++) {
				const uint32_t *line = &s.px[(static_cast<size_t>(y) * n + j) * s.gw + static_cast<size_t>(x) * n];
				for (int i = 0; i < n; i++) {
					for (int c = 0; c < 4; c++) sum[c] += (line[i] >> (8 * c)) & 0xff;
				}
			}
			uint32_t px = 0;
			for (int c = 0; c < 4; c++) px |= (sum[c] + n * n / 2) / (n * n) << (8 * c);
			out[static_cast<size_t>(y) * w + x] = px;
		}
	}
	return out;
}
