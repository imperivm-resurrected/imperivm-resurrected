// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "ui/coverart.h"

namespace {

const double kPi = 3.14159265358979;

struct Ink {
	double r, g, b;
};
Ink Of(uint32_t c) { return {static_cast<double>((c >> 16) & 0xff), static_cast<double>((c >> 8) & 0xff), static_cast<double>(c & 0xff)}; }
Ink Between(const Ink &a, const Ink &b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
double Within(double v) { return std::max(0.0, std::min(1.0, v)); }

// A metal from its darkest to its shine.
struct Metal {
	uint32_t step[4];
	Ink At(double t) const
	{
		t = Within(t) * 3;
		const int i = std::min(2, static_cast<int>(t));
		return Between(Of(step[i]), Of(step[i + 1]), t - i);
	}
};
const Metal kMetals[] = {{{0x14171a, 0x4a5157, 0x9aa3aa, 0xdfe5e9}}, {{0x2a1208, 0x8a4a22, 0xd58c55, 0xffe2c2}}, {{0x1d2329, 0x7d8892, 0xd3dae0, 0xffffff}}, {{0x3a1f02, 0xa8741a, 0xf0c050, 0xfff4c4}}};
const Metal kPurple = {{0x1a0630, 0x5a2391, 0xb27be8, 0xf6e6ff}};

uint32_t Pack(const Ink &c, double alpha)
{
	const auto part = [&](double v) { return static_cast<uint32_t>(std::max(0.0, std::min(255.0, v)) * alpha + 0.5); };
	return static_cast<uint32_t>(alpha * 255 + 0.5) << 24 | part(c.r) << 16 | part(c.g) << 8 | part(c.b);
}

// A face in greys, 0 to 1, from its darkest to its lightest and a little sharper than it was painted.
std::vector<float> Greys(const BattleImage &art)
{
	const int w = art.w, h = art.h;
	std::vector<float> grey(static_cast<size_t>(w) * h);
	std::vector<int> many(256, 0);
	for (size_t i = 0; i < grey.size(); i++) {
		const Ink c = Of(art.bgra[i]);
		grey[i] = static_cast<float>(0.299 * c.r + 0.587 * c.g + 0.114 * c.b);
		many[static_cast<size_t>(std::min(255.0f, grey[i]))]++;
	}
	const int few = static_cast<int>(grey.size() / 50);
	int low = 0, high = 255;
	for (int n = 0; low < 255 && (n += many[static_cast<size_t>(low)]) < few;) low++;
	for (int n = 0; high > 0 && (n += many[static_cast<size_t>(high)]) < few;) high--;
	const float span = static_cast<float>(std::max(1, high - low));
	for (float &g : grey) g = (g - low) / span;
	std::vector<float> out = grey;
	for (int y = 1; y < h - 1; y++) {
		for (int x = 1; x < w - 1; x++) {
			const size_t i = static_cast<size_t>(y) * w + x;
			const float around = (grey[i - 1] + grey[i + 1] + grey[i - w] + grey[i + w] + 0.7f * (grey[i - w - 1] + grey[i - w + 1] + grey[i + w - 1] + grey[i + w + 1])) / 6.8f;
			out[i] = std::max(0.0f, std::min(1.0f, grey[i] + (grey[i] - around) * 0.8f));
		}
	}
	return out;
}

// The part of a line from `at` on, `size` wide, as the pixels it covers.
template <class Each> void Covered(double at, double size, int count, Each each)
{
	if (size <= 1) {
		// Larger than it was: between two of them.
		const double c = std::max(0.0, std::min(count - 1.0, at + size / 2 - 0.5));
		const int i = std::min(count - 1, static_cast<int>(c));
		each(i, 1 - (c - i));
		if (i + 1 < count) each(i + 1, c - i);
		return;
	}
	const double end = std::min(static_cast<double>(count), at + size);
	at = std::max(0.0, at);
	for (int i = static_cast<int>(at); i < count && i < end; i++) each(i, std::min(end, i + 1.0) - std::max(at, static_cast<double>(i)));
}

std::vector<float> Resized(const std::vector<float> &from, int w, int h, int n)
{
	std::vector<float> across(static_cast<size_t>(n) * h, 0.0f), out(static_cast<size_t>(n) * n, 0.0f);
	const double kx = static_cast<double>(w) / n, ky = static_cast<double>(h) / n;
	for (int x = 0; x < n; x++) {
		double all = 0;
		Covered(x * kx, kx, w, [&](int i, double part) {
			all += part;
			for (int y = 0; y < h; y++) across[static_cast<size_t>(y) * n + x] += static_cast<float>(from[static_cast<size_t>(y) * w + i] * part);
		});
		for (int y = 0; y < h; y++) across[static_cast<size_t>(y) * n + x] /= static_cast<float>(all);
	}
	for (int y = 0; y < n; y++) {
		double all = 0;
		Covered(y * ky, ky, h, [&](int i, double part) {
			all += part;
			for (int x = 0; x < n; x++) out[static_cast<size_t>(y) * n + x] += static_cast<float>(across[static_cast<size_t>(i) * n + x] * part);
		});
		for (int x = 0; x < n; x++) out[static_cast<size_t>(y) * n + x] /= static_cast<float>(all);
	}
	return out;
}

}

std::vector<uint32_t> CoinPixels(const BattleImage *face, int level, bool locked, int size)
{
	if (size <= 0) return {};
	const int n = size <= 48 ? 4 : size <= 130 ? 3 : 2, g = size * n;
	const Metal &metal = kMetals[std::max(0, std::min(3, level))], &rim = level >= 4 ? kPurple : metal;
	std::vector<float> grey;
	if (face && face->w > 0 && face->h > 0) grey = Resized(Greys(*face), face->w, face->h, g);
	// The beads of its edge: fewer on a small one, where they would melt together.
	const double beads = size < 30 ? 0 : size < 60 ? 28 : 44;
	std::vector<uint32_t> out(static_cast<size_t>(size) * size);
	for (int py = 0; py < size; py++) {
		for (int px = 0; px < size; px++) {
			Ink sum = {0, 0, 0};
			int count = 0;
			for (int j = 0; j < n * n; j++) {
				const int x = px * n + j % n, y = py * n + j / n;
				const double dx = (x + 0.5) * 2 / g - 1, dy = (y + 0.5) * 2 / g - 1, far = std::sqrt(dx * dx + dy * dy);
				if (far > 1) continue;
				const double lit = (-dx * 0.45 - dy * 0.8) / std::max(far, 0.01);
				Ink c;
				if (far > 0.93) c = rim.At(0.5 + lit * 0.38);
				else if (far > 0.89) c = rim.At(0.34 - lit * 0.25);
				else if (far > 0.80) {
					const double turn = std::atan2(dy, dx) / (2 * kPi) * beads, u = turn - std::floor(turn) - 0.5, v = (far - 0.845) / 0.045;
					const double high = beads > 0 ? 1 - std::min(1.0, std::sqrt(4.16 * u * u + v * v)) : 0.5;
					c = high > 0 ? metal.At(0.35 + high * 0.45 + lit * 0.1) : rim.At(0.14);
				}
				else {
					const double edge = Within((std::sqrt(dx * dx * 1.39 + dy * dy * 0.88) - 0.56) / 0.3), v = grey.empty() ? 0.45 : grey[static_cast<size_t>(y) * g + x];
					c = metal.At((v * 0.86 + 0.05) * (1 - edge * 0.72));
				}
				sum = {sum.r + c.r, sum.g + c.g, sum.b + c.b};
				count++;
			}
			if (!count) continue;
			const double dim = (locked ? 0.4 : 1.0) / count;
			out[static_cast<size_t>(py) * size + px] = Pack({sum.r * dim, sum.g * dim, sum.b * dim}, static_cast<double>(count) / (n * n));
		}
	}
	return out;
}

BattleImage CoinSymbol(const std::vector<uint32_t> &symbol, int size)
{
	const int n = size * 3 / 2, off = (n - size) / 2;
	const auto there = [&](int x, int y) {
		x -= off;
		y -= off;
		return x < 0 || y < 0 || x >= size || y >= size ? 0.0 : (symbol[static_cast<size_t>(y) * size + x] >> 24) / 255.0;
	};
	BattleImage out;
	out.w = out.h = n;
	out.bgra.resize(static_cast<size_t>(n) * n);
	const int lean = std::max(1, size / 60);
	for (int y = 0; y < n; y++) {
		for (int x = 0; x < n; x++) {
			const double v = 0.22 + there(x, y) * 0.42 + (there(x + lean, y + lean) - there(x - lean, y - lean)) * 0.34;
			out.bgra[static_cast<size_t>(y) * n + x] = 0xff000000u | static_cast<uint32_t>(Within(v) * 255) * 0x010101u;
		}
	}
	return out;
}

std::vector<uint32_t> LandscapePixels(const BattleImage &art, LandscapeLook look, int w, int h)
{
	if (w <= 0 || h <= 0 || art.w <= 0 || art.h <= 0) return {};
	// All of the frame filled, with what is over cut on both sides, or more at the foot than at the top.
	const double k = std::min(static_cast<double>(art.w) / w, static_cast<double>(art.h) / h);
	const double left = (art.w - w * k) / 2, top = (art.h - h * k) * 0.4;
	std::vector<Ink> across(static_cast<size_t>(w) * art.h, Ink{0, 0, 0});
	for (int x = 0; x < w; x++) {
		double all = 0;
		Covered(left + x * k, k, art.w, [&](int i, double part) {
			all += part;
			for (int y = 0; y < art.h; y++) {
				const Ink c = Of(art.bgra[static_cast<size_t>(y) * art.w + i]);
				Ink &to = across[static_cast<size_t>(y) * w + x];
				to = {to.r + c.r * part, to.g + c.g * part, to.b + c.b * part};
			}
		});
		for (int y = 0; y < art.h; y++) {
			Ink &to = across[static_cast<size_t>(y) * w + x];
			to = {to.r / all, to.g / all, to.b / all};
		}
	}
	std::vector<uint32_t> out(static_cast<size_t>(w) * h);
	std::vector<Ink> line(static_cast<size_t>(w));
	for (int y = 0; y < h; y++) {
		std::fill(line.begin(), line.end(), Ink{0, 0, 0});
		double all = 0;
		Covered(top + y * k, k, art.h, [&](int i, double part) {
			all += part;
			for (int x = 0; x < w; x++) {
				const Ink &c = across[static_cast<size_t>(i) * w + x];
				Ink &to = line[static_cast<size_t>(x)];
				to = {to.r + c.r * part, to.g + c.g * part, to.b + c.b * part};
			}
		});
		const double down = (y + 0.5) / h, from = look == LandscapeLook::Hall ? 0.6 : look == LandscapeLook::Faces ? 0.35 : 0.45;
		const double foot = look != LandscapeLook::Whole && look != LandscapeLook::Locked ? 1 - Within((down - from) / (0.99 - from)) : 1;
		for (int x = 0; x < w; x++) {
			Ink c = line[static_cast<size_t>(x)];
			c = {c.r / all, c.g / all, c.b / all};
			double alpha = foot;
			if (look == LandscapeLook::Locked) {
				const double grey = 0.299 * c.r + 0.587 * c.g + 0.114 * c.b;
				c = Between(c, {grey, grey, grey}, 0.75);
				c = {c.r * 0.42, c.g * 0.42, c.b * 0.42};
			}
			else if (look == LandscapeLook::Beside) alpha *= 1 - Within(((x + 0.5) / w - 0.2) / 0.35) * 0.84;
			else if (look == LandscapeLook::Hall) {
				const double across01 = (x + 0.5) / w;
				alpha *= across01 < 0.1 ? 0.04 : across01 < 0.6 ? 0.04 + (across01 - 0.1) / 0.5 * 0.46 : 0.5 + (across01 - 0.6) / 0.4 * 0.31;
			}
			else if (look == LandscapeLook::Faces) {
				const double aside = (x + 0.5) / w * 2 - 1;
				alpha *= 0.4 - 0.16 * aside * aside;
			}
			out[static_cast<size_t>(y) * w + x] = Pack(c, alpha);
		}
	}
	return out;
}
