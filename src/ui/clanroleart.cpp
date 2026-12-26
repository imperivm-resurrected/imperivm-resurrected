// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/clanroleart.h"

#include <algorithm>
#include <cmath>

namespace {

struct Point {
	double x, y;
};

struct Rgb {
	double r, g, b;
};

Rgb Hex(uint32_t c) { return {static_cast<double>(c >> 16 & 0xff), static_cast<double>(c >> 8 & 0xff), static_cast<double>(c & 0xff)}; }
Rgb Mix(const Rgb &a, const Rgb &b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
double Clamp(double v) { return std::max(0.0, std::min(1.0, v)); }

// The left half of a shape in a box of 100 x 100, closed along the middle; the right one mirrors it.
class Half {
public:
	Half(double x, double y) { line_.push_back({x, y}); }
	Half &To(double x, double y)
	{
		line_.push_back({x, y});
		return *this;
	}
	Half &Bend(double cx, double cy, double x, double y)
	{
		const Point a = line_.back();
		for (int i = 1; i <= 8; i++) {
			const double t = i / 8.0, u = 1 - t;
			line_.push_back({u * u * a.x + 2 * u * t * cx + t * t * x, u * u * a.y + 2 * u * t * cy + t * t * y});
		}
		return *this;
	}
	bool Has(Point q) const
	{
		bool in = false;
		for (size_t i = 0, j = line_.size() - 1; i < line_.size(); j = i++) {
			const Point &a = line_[i], &b = line_[j];
			if ((a.y > q.y) != (b.y > q.y) && q.x < (b.x - a.x) * (q.y - a.y) / (b.y - a.y) + a.x) in = !in;
		}
		return in;
	}
	// How far the outline is; the side along the middle is not part of it.
	double Edge(Point q) const
	{
		double best = 1e9;
		for (size_t i = 0, j = line_.size() - 1; i < line_.size(); j = i++) {
			const Point &a = line_[i], &b = line_[j];
			if (a.x >= 50 && b.x >= 50) continue;
			const double dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy;
			const double t = len > 0 ? Clamp(((q.x - a.x) * dx + (q.y - a.y) * dy) / len) : 0;
			best = std::min(best, std::hypot(q.x - a.x - dx * t, q.y - a.y - dy * t));
		}
		return best;
	}

private:
	std::vector<Point> line_;
};

double Far(Point q, double x, double y) { return std::hypot(q.x - x, q.y - y); }

struct Metal {
	Rgb dark, mid, light;
};

// Polished and round, lit from the left: `x` goes from side to side of the box.
Rgb Shine(const Metal &m, double x, double turn)
{
	const double v = 0.5 + 0.5 * std::cos((x - 36) / 100 * turn);
	return v < 0.5 ? Mix(m.dark, m.mid, v * 2) : Mix(m.mid, m.light, (v - 0.5) * 2);
}

// A jewel or a pearl, with its spark.
bool Bead(Rgb &c, Point q, double x, double y, double r, uint32_t deep, uint32_t bright)
{
	const double d = Far(q, x, y);
	if (d > r) return false;
	c = Mix(Hex(bright), Hex(deep), Clamp(Far(q, x - r * 0.3, y - r * 0.35) / r));
	if (Far(q, x - r * 0.35, y - r * 0.4) < r * 0.28) c = Hex(0xffffff);
	return true;
}

const double kOutline = 4;

// The colour at a point of the box; false outside. `q` is the point, `h` the same one in the left half.
bool Crown(Point q, Point h, Rgb &c)
{
	static const Half cap = Half(17, 72).Bend(18, 36, 50, 34).To(50, 72);
	static const Half body = Half(14, 80).To(5, 32).Bend(17, 52, 28, 56).Bend(42, 44, 50, 17).To(50, 84).Bend(28, 84, 14, 80);
	static const Half band = Half(12, 74).Bend(28, 80, 50, 80).To(50, 96).Bend(30, 96, 14, 90);
	static const Metal gold = {Hex(0x8a4f0c), Hex(0xeeb02e), Hex(0xfff3b8)};
	if (Bead(c, q, 50, 13, 7, 0xd9901c, 0xffe9a0) || Bead(c, q, 6, 28, 6, 0xd9901c, 0xffe9a0) || Bead(c, q, 94, 28, 6, 0xb8740f, 0xffdf88)) return true;
	if (Bead(c, q, 50, 88, 5.6, 0x9c0d14, 0xff5a4c) || Bead(c, q, 28, 85.6, 4, 0xc9d3dc, 0xffffff) || Bead(c, q, 72, 85.6, 4, 0xb4bfca, 0xffffff)) return true;
	if (band.Has(h)) {
		c = Shine(gold, q.x, 5.2);
		// Its two rims, over a darker middle.
		if (band.Edge(h) > 3.2) c = Mix(c, gold.dark, 0.5);
		return true;
	}
	if (body.Has(h)) {
		c = Mix(Shine(gold, q.x, 5.2), gold.dark, Clamp((q.y - 58) / 40));
		if (body.Edge(h) < 3) c = Mix(c, gold.light, 0.65);
		// The ruby of the middle point.
		const double d = Far({50 + (q.x - 50) * 1.5, q.y}, 50, 58);
		if (d < 10) c = d > 7.4 ? Mix(gold.dark, Hex(0x2a1204), 0.4) : Mix(Hex(0xff6a58), Hex(0xa00f18), Clamp(Far(q, 47, 54) / 9));
		return true;
	}
	if (cap.Has(h)) {
		c = Mix(Hex(0xb3202a), Hex(0x4f0a12), Clamp((q.y - 36) / 26 + std::fabs(q.x - 42) / 140));
		return true;
	}
	if (cap.Edge(h) < kOutline || body.Edge(h) < kOutline || band.Edge(h) < kOutline || Far(h, 50, 13) < 7 + kOutline || Far(h, 6, 28) < 6 + kOutline) {
		c = Hex(0x2c1606);
		return true;
	}
	return false;
}

bool Helmet(Point q, Point h, Rgb &c)
{
	static const Half crest = Half(13, 52).Bend(4, 4, 50, 3).To(50, 24).Bend(27, 25, 27, 47);
	static const Half steel = Half(24, 52).Bend(22, 20, 50, 20).To(50, 90).To(45, 90).To(40, 97).Bend(25, 88, 24, 74);
	static const Half face = Half(31, 54).Bend(38, 53, 45.5, 58).To(45.5, 77).To(50, 79).To(50, 92).To(44, 92).Bend(46, 78, 43, 69).Bend(33, 66, 31, 54);
	static const Half brow = Half(23.5, 51).Bend(32, 40, 50, 40).To(50, 48).Bend(37, 48, 24, 58);
	static const Metal iron = {Hex(0x4a525e), Hex(0xaab4c0), Hex(0xffffff)}, gold = {Hex(0x8a4f0c), Hex(0xe9ab2c), Hex(0xfff0ac)};
	if (Bead(c, h, 30, 80, 3.4, 0xb8740f, 0xffe9a0)) return true;
	if (brow.Has(h)) {
		c = Shine(gold, q.x, 6);
		return true;
	}
	if (face.Has(h)) {
		c = Mix(Hex(0x080506), Hex(0x30201a), Clamp((q.y - 60) / 40));
		return true;
	}
	if (steel.Has(h)) {
		c = Mix(Shine(iron, q.x, 7), iron.dark, Clamp((q.y - 66) / 60));
		// The nose guard and the ridge of the bowl stand out.
		if (h.x > 46.5 && (q.y < 40 || q.y > 48)) c = Mix(q.y < 40 ? gold.mid : iron.light, c, 0.25);
		else if (steel.Edge(h) < 2.4) c = Mix(c, iron.dark, 0.6);
		return true;
	}
	if (crest.Has(h)) {
		// Tufts from the middle of the helmet outwards, darker between them and towards their root.
		const double a = std::atan2(h.y - 56, h.x - 50), tuft = 0.5 + 0.5 * std::cos(a * 22), out = Clamp((Far(h, 50, 52) - 28) / 22);
		c = Mix(Mix(Hex(0x7a0d12), Hex(0xd8242a), out), Hex(0xff6b52), tuft * out * 0.55);
		c = Mix(c, Hex(0x4c060a), (1 - tuft) * 0.35 + Clamp((q.x - 60) / 100));
		return true;
	}
	if (crest.Edge(h) < kOutline || steel.Edge(h) < kOutline) {
		c = Hex(0x17100e);
		return true;
	}
	return false;
}

}

std::vector<uint32_t> ClanRolePixels(ClanRole role, int size)
{
	if (size <= 0 || (role != ClanRole::Leader && role != ClanRole::Officer)) return {};
	const int n = size < 64 ? 6 : 3, all = n * n;
	std::vector<uint32_t> out(static_cast<size_t>(size) * size, 0);
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			Rgb sum = {0, 0, 0};
			int hits = 0;
			for (int i = 0; i < all; i++) {
				// The outline goes a little over the box.
				const Point q = {(x + (i % n + 0.5) / n) / size * 108 - 4, (y + (i / n + 0.5) / n) / size * 108 - 4};
				Rgb c;
				if (!(role == ClanRole::Leader ? Crown : Helmet)(q, {q.x > 50 ? 100 - q.x : q.x, q.y}, c)) continue;
				hits++;
				sum = {sum.r + c.r, sum.g + c.g, sum.b + c.b};
			}
			const auto part = [&](double v) { return static_cast<uint32_t>(v / all + 0.5); };
			out[static_cast<size_t>(y) * size + x] = part(hits * 255.0) << 24 | part(sum.r) << 16 | part(sum.g) << 8 | part(sum.b);
		}
	}
	return out;
}
