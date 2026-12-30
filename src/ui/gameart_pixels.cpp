// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/gameart.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <vector>

namespace {

const uint32_t kRed = 0x7a1a16, kGold = 0x8a6420, kBlue = 0x24466e, kGreen = 0x33582c, kStone = 0x4c4640, kPurple = 0x50285e;

const struct Art {
	const char *name, *file;
	uint32_t back;
} kArts[] = {
	{"play", "ICONS\\IBATTLEAXES.BMP", kStone},
	{"days", "INFOBAR\\SKILLS\\SURVIVAL.BMP", kStone},
	{"win", "INFOBAR\\SKILLS\\EUPHORIA.BMP", kStone},
	{"together", "INFOBAR\\SKILLS\\TEAMATTACK.BMP", kStone},
	{"battle", "INFOBAR\\SKILLS\\CHARGE.BMP", kStone},
	{"victory", "ICONS\\ITEMS\\SPOILS OF WAR.BMP", kRed},
	{"streak", "INFOBAR\\SKILLS\\FRENZY.BMP", kStone},
	{"defence", "INFOBAR\\SKILLS\\TEAMDEFENSE.BMP", kStone},
	{"assault", "INFOBAR\\SKILLS\\ASSAULT.BMP", kStone},
	{"campaign", "INFOBAR\\SKILLS\\LEADERSHIP.BMP", kStone},
	{"standard", "ICONS\\ITEMS\\NOBLE OFFENCE.BMP", kGold},
	{"experience", "ICONS\\ITEMS\\GLOWING DIAMOND.BMP", kGold},
	{"claim", "ICONS\\ITEMS\\NOBLE DEFENCE.BMP", kGreen},
	{"medal", "ICONS\\ITEMS\\VETERAN OFFENCE.BMP", kRed},
	{"cup", "ICONS\\ITEMS\\HORN OF VICTORY.BMP", kRed},
	{"scroll", "ICONS\\ITEMS\\SCROLL LARGE.BMP", kRed},
	{"skull", "ICONS\\ITEMS\\SKULL.BMP", kRed},
	{"throne", "ICONS\\LION THRONE.BMP", kStone},
	{"ruins", "ICONS\\RIB CAGE.BMP", kStone},
	{"wolf", "ICONS\\WOLF.BMP", kBlue},
	{"eagle", "ICONS\\EAGLE.BMP", kGold},
	{"lion", "ICONS\\LIONM.BMP", kRed},
	{"townhall", "ICONS\\RTOWNHALL.BMP", kStone},
	{"barracks", "ICONS\\RBARRACKS.BMP", kStone},
	{"tavern", "ICONS\\RTAVERN.BMP", kStone},
	{"arena", "ICONS\\RARENA.BMP", kStone},
	{"temple", "ICONS\\RTEMPLE.BMP", kStone},
	{"gates", "ICONS\\RGATES.BMP", kStone},
	{"caesar", "ICONS\\CAESAR.BMP", kRed},
	{"augustus", "ICONS\\AUGUSTO.BMP", kGold},
	{"officer", "ICONS\\RHERO1.BMP", kRed},
	{"gladiator", "ICONS\\RGLADIATOR.BMP", kRed},
	{"legionary", "ICONS\\RPRINCIPLE.BMP", kRed},
	{"praetorian", "ICONS\\RPRAETORIAN.BMP", kRed},
	{"tribune", "ICONS\\RTRIBUNE.BMP", kRed},
	{"scout", "ICONS\\RSCOUT.BMP", kRed},
	{"hannibal", "ICONS\\CHANIBAL.BMP", kBlue},
	{"noble", "ICONS\\CNOBLE.BMP", kBlue},
	{"maceman", "ICONS\\CMACEMAN.BMP", kBlue},
	{"numidian", "ICONS\\CNUMIDIANRIDER.BMP", kBlue},
	{"gaul", "ICONS\\VERCINGETORIX.BMP", kPurple},
	{"axeman", "ICONS\\GAXEMAN.BMP", kPurple},
	{"trident", "ICONS\\GTRIDENTWARRIOR.BMP", kPurple},
	{"valkyrie", "ICONS\\GWOMANWARRIOR.BMP", kPurple},
	{"anubis", "ICONS\\EANUBISWARRIOR.BMP", kGold},
	{"horus", "ICONS\\EHORUSWARRIOR.BMP", kGold},
	{"iberian", "ICONS\\IELITEGUARD.BMP", kGreen},
	{"defender", "ICONS\\IDEFENDER.BMP", kGreen},
	{"viriathus", "ICONS\\VIRIATO.BMP", kGreen},
	{"briton", "ICONS\\BSWORDSMAN.BMP", kStone},
	{"highlander", "ICONS\\BHIGHLANDER.BMP", kStone},
	{"viking", "ICONS\\BVIKINGLORD.BMP", kStone},
	{"german", "ICONS\\TMACEMAN.BMP", kGreen},
	{"huntress", "ICONS\\THUNTRESS.BMP", kGreen},
	{"arminius", "ICONS\\ARMINIUS.BMP", kGreen},
};

struct Colour {
	double b = 0, g = 0, r = 0, a = 0;
};

double Clamp(double v) { return std::max(0.0, std::min(1.0, v)); }

uint32_t Pack(const Colour &c)
{
	const auto part = [](double v) { return static_cast<uint32_t>(Clamp(v) * 255 + 0.5); };
	const uint32_t a = part(c.a);
	return a << 24 | std::min(a, part(c.r)) << 16 | std::min(a, part(c.g)) << 8 | std::min(a, part(c.b));
}

// `top` over `under`, both premultiplied.
Colour Over(const Colour &top, const Colour &under)
{
	const double k = 1 - top.a;
	return {top.b + under.b * k, top.g + under.g * k, top.r + under.r * k, top.a + under.a * k};
}

double Cubic(double x)
{
	x = std::fabs(x);
	if (x < 1) return (1.5 * x - 2.5) * x * x + 1;
	return x < 2 ? ((-0.5 * x + 2.5) * x - 4) * x + 2 : 0;
}

struct Weight {
	int from = 0;
	std::vector<double> of;
};

// What each of `to` pixels takes of the `n` between `at` and `at + span`: sharp both to grow and to shrink.
std::vector<Weight> Weights(int n, double at, double span, int to)
{
	std::vector<Weight> out(static_cast<size_t>(to));
	const double step = span / to, wide = std::max(1.0, step);
	for (int i = 0; i < to; i++) {
		const double mid = at + (i + 0.5) * step - 0.5;
		Weight &w = out[static_cast<size_t>(i)];
		w.from = static_cast<int>(std::ceil(mid - 2 * wide));
		double sum = 0;
		for (int k = w.from; k <= mid + 2 * wide; k++) {
			w.of.push_back(Cubic((k - mid) / wide));
			sum += w.of.back();
		}
		for (double &v : w.of) v /= sum;
		if (n <= 0) w.of.clear();
	}
	return out;
}

// The part of the picture that starts at (x, y) and is `sw` by `sh`, at w by h.
std::vector<Colour> Scaled(const BattleImage &art, double x, double y, double sw, double sh, int w, int h)
{
	const auto at = [&](int px, int py) {
		px = std::max(0, std::min(art.w - 1, px));
		py = std::max(0, std::min(art.h - 1, py));
		const uint32_t c = art.bgra[static_cast<size_t>(py) * art.w + px];
		const int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
		// The see-through green, and the pixels some pictures left almost of its colour.
		if (g > 200 && r < 70 && b < 70) return Colour();
		return Colour{b / 255.0, g / 255.0, r / 255.0, 1};
	};
	const std::vector<Weight> across = Weights(art.w, x, sw, w), down = Weights(art.h, y, sh, h);
	const int first = down.front().from, last = down.back().from + static_cast<int>(down.back().of.size());
	std::vector<Colour> rows(static_cast<size_t>(last - first) * w), out(static_cast<size_t>(w) * h);
	const auto add = [](Colour &to, const Colour &c, double k) {
		to.b += c.b * k;
		to.g += c.g * k;
		to.r += c.r * k;
		to.a += c.a * k;
	};
	for (int py = first; py < last; py++) {
		for (int i = 0; i < w; i++) {
			const Weight &k = across[static_cast<size_t>(i)];
			for (size_t n = 0; n < k.of.size(); n++) add(rows[static_cast<size_t>(py - first) * w + i], at(k.from + static_cast<int>(n), py), k.of[n]);
		}
	}
	for (int i = 0; i < h; i++) {
		const Weight &k = down[static_cast<size_t>(i)];
		for (int px = 0; px < w; px++) {
			Colour &c = out[static_cast<size_t>(i) * w + px];
			for (size_t n = 0; n < k.of.size(); n++) add(c, rows[static_cast<size_t>(k.from + static_cast<int>(n) - first) * w + px], k.of[n]);
			c.a = Clamp(c.a);
			c.b = std::max(0.0, std::min(c.a, c.b));
			c.g = std::max(0.0, std::min(c.a, c.g));
			c.r = std::max(0.0, std::min(c.a, c.r));
		}
	}
	return out;
}

void Fade(Colour &c)
{
	const double grey = (c.r * 0.3 + c.g * 0.59 + c.b * 0.11) * 0.5;
	c.r = grey * 1.03;
	c.g = grey;
	c.b = grey * 0.96;
}

// The metal of a frame: how lit it is, from 0 to 1.
Colour Metal(double lit, GameArtLook look)
{
	const Colour gold[] = {{0.05, 0.13, 0.20, 1}, {0.22, 0.52, 0.72, 1}, {0.66, 0.92, 1.0, 1}}, red[] = {{0.05, 0.04, 0.22, 1}, {0.16, 0.13, 0.74, 1}, {0.56, 0.55, 1.0, 1}},
				 iron[] = {{0.10, 0.11, 0.12, 1}, {0.26, 0.28, 0.30, 1}, {0.42, 0.44, 0.46, 1}};
	const Colour *ramp = look == GameArtLook::Faded ? iron : look == GameArtLook::CoinBad ? red : gold;
	lit = Clamp(lit) * 2;
	const int i = lit >= 1 ? 1 : 0;
	const double k = lit - i;
	return {ramp[i].b + (ramp[i + 1].b - ramp[i].b) * k, ramp[i].g + (ramp[i + 1].g - ramp[i].g) * k, ramp[i].r + (ramp[i + 1].r - ramp[i].r) * k, 1};
}

}

int GameArtWidth(int h, GameArtLook look) { return look == GameArtLook::Coin || look == GameArtLook::CoinBad ? h : h * 65 / 76; }

std::vector<uint32_t> GameArtPixels(const BattleImage &art, uint32_t back, GameArtLook look, int w, int h)
{
	std::vector<uint32_t> out(static_cast<size_t>(std::max(0, w)) * std::max(0, h), 0);
	if (w < 4 || h < 4 || art.w < 2 || art.h < 2 || art.bgra.size() < static_cast<size_t>(art.w) * art.h) return out;
	const bool cut = look == GameArtLook::Cut || look == GameArtLook::CutFaded, round = look == GameArtLook::Coin || look == GameArtLook::CoinBad;
	const bool faded = look == GameArtLook::Faded || look == GameArtLook::CutFaded;
	// A coin shows the upper part of the picture, where the faces are.
	double sx = 0, sy = 0, sw = art.w, sh = art.h;
	if (round) {
		sw = sh = std::min(art.w, art.h);
		sx = (art.w - sw) / 2.0;
		sy = (art.h - sh) * 0.3;
	}
	const std::vector<Colour> px = Scaled(art, sx, sy, sw, sh, w, h);
	const double rim = cut ? 0 : std::max(2.0, h * (round ? 0.055 : 0.042)), radius = w / 2.0;
	const Colour light = {(back & 255) / 255.0, (back >> 8 & 255) / 255.0, (back >> 16 & 255) / 255.0, 1};
	const int drop = std::max(1, h / 40);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			Colour c = px[static_cast<size_t>(y) * w + x];
			if (cut) {
				if (faded) Fade(c);
				out[static_cast<size_t>(y) * w + x] = Pack(c);
				continue;
			}
			const double u = (x + 0.5) / w * 2 - 1, v = (y + 0.5) / h * 2 - 1;
			// Behind what is cut out: a light of its colour, brighter behind the head, and the shadow of the thing on it.
			const double glow = std::max(0.0, 1.35 - 0.95 * std::sqrt(u * u + (v + 0.25) * (v + 0.25)));
			Colour wall = {light.b * glow, light.g * glow, light.r * glow, 1};
			if (x >= drop && y >= drop) {
				const double shade = 1 - 0.55 * px[static_cast<size_t>(y - drop) * w + x - drop].a;
				wall.b *= shade;
				wall.g *= shade;
				wall.r *= shade;
			}
			c = Over(c, wall);
			if (faded) Fade(c);
			// How far inside the edge, and where the edge there looks.
			double in, nx, ny;
			if (round) {
				const double dx = x + 0.5 - radius, dy = y + 0.5 - h / 2.0, d = std::max(0.001, std::sqrt(dx * dx + dy * dy));
				in = radius - d;
				nx = dx / d;
				ny = dy / d;
			}
			else {
				const double l = x + 0.5, r = w - l, t = y + 0.5, b = h - t;
				in = std::min(std::min(l, r), std::min(t, b));
				nx = in == l ? -1 : in == r ? 1 : 0;
				ny = nx != 0 ? 0 : in == t ? -1 : 1;
			}
			// The frame leaves a shadow on the picture.
			const double shadow = 1 - 0.6 * Clamp(1 - (in - rim) / (rim * 1.8));
			c.b *= shadow;
			c.g *= shadow;
			c.r *= shadow;
			const double facing = -(nx * 0.55 + ny * 0.83);
			const double across = Clamp(in / rim) * 2 - 1;
			// A rounded bar: lit on the side that looks up, dark lines at both edges.
			const double edge = std::max(0.0, std::fabs(across) - 0.62) / 0.38;
			Colour bar = Metal(0.5 - facing * across * 0.55 + 0.18 * (1 - across * across) - edge * 0.45, look);
			const double cover = Clamp(rim - in + 0.5);
			bar.b *= cover;
			bar.g *= cover;
			bar.r *= cover;
			bar.a = cover;
			c = Over(bar, c);
			const double inside = round ? Clamp(in + 0.5) : 1;
			c.b *= inside;
			c.g *= inside;
			c.r *= inside;
			c.a *= inside;
			out[static_cast<size_t>(y) * w + x] = Pack(c);
		}
	}
	return out;
}

const char *GameArtName(int i) { return i >= 0 && i < static_cast<int>(std::size(kArts)) ? kArts[i].name : nullptr; }
const char *GameArtFile(int i) { return i >= 0 && i < static_cast<int>(std::size(kArts)) ? kArts[i].file : nullptr; }
uint32_t GameArtBack(int i) { return GameArtFile(i) ? kArts[i].back : 0; }
