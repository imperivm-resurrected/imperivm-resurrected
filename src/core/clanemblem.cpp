// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/clanemblem.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/clanemblem_data.h"

namespace {

std::vector<std::string> Split(const std::string &s, char by)
{
	std::vector<std::string> out;
	size_t from = 0;
	for (size_t to; (to = s.find(by, from)) != std::string::npos; from = to + 1) out.push_back(s.substr(from, to - from));
	out.push_back(s.substr(from));
	return out;
}

int Find(const ClanPiece *list, int count, const std::string &id)
{
	for (int i = 0; i < count; i++) {
		if (id == list[i].id) return i;
	}
	return -1;
}

int FindSymbol(const char *id)
{
	return std::max(0, Find(kClanSymbols, kClanSymbolCount, id));
}

bool Colour(const std::string &s, uint32_t &out)
{
	if (s.size() != 6) return false;
	out = 0;
	for (const char c : s) {
		const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
		if (v < 0) return false;
		out = out << 4 | static_cast<uint32_t>(v);
	}
	return true;
}

bool Whole(const std::string &s, int low, int high, int &out)
{
	const size_t sign = !s.empty() && s[0] == '-' ? 1 : 0;
	if (s.size() == sign || s.size() > sign + 3) return false;
	out = 0;
	for (size_t i = sign; i < s.size(); i++) {
		if (s[i] < '0' || s[i] > '9') return false;
		out = out * 10 + (s[i] - '0');
	}
	if (sign) out = -out;
	return out >= low && out <= high;
}

double Luminance(uint32_t c)
{
	const auto part = [](uint32_t v) {
		const double x = (v & 0xff) / 255.0;
		return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * part(c >> 16) + 0.7152 * part(c >> 8) + 0.0722 * part(c);
}

uint32_t Channels(uint32_t c, double (*change)(double, double), double part)
{
	uint32_t out = 0;
	for (int shift = 16; shift >= 0; shift -= 8) {
		const double v = change((c >> shift) & 0xff, part);
		out |= static_cast<uint32_t>(std::lround(std::max(0.0, std::min(255.0, v)))) << shift;
	}
	return out;
}

}

bool operator==(const ClanLayer &a, const ClanLayer &b)
{
	return a.symbol == b.symbol && a.ink == b.ink && a.x == b.x && a.y == b.y && a.wide == b.wide && a.high == b.high && a.turn == b.turn && a.flip == b.flip &&
		a.opacity == b.opacity && a.style == b.style;
}

bool operator==(const ClanEmblem &a, const ClanEmblem &b)
{
	return a.shape == b.shape && a.field == b.field && a.rim == b.rim && a.a == b.a && a.b == b.b && a.metal == b.metal && a.layers == b.layers;
}

bool ParseClanEmblem(const std::string &code, ClanEmblem &out)
{
	out = PlainClanEmblem();
	if (code.size() > kClanCodeSize) return false;
	const size_t metal = code.find('~');
	const std::vector<std::string> parts = Split(code.substr(0, metal), '|');
	if (parts.size() < 6 || parts.size() > 6 + kClanLayers || parts[0] != "1") return false;
	ClanEmblem e;
	e.shape = Find(kClanShapes, kClanShapeCount, parts[1]);
	e.field = Find(kClanFields, kClanFieldCount, parts[2]);
	if (e.shape < 0 || e.field < 0 || !Colour(parts[3], e.rim) || !Colour(parts[4], e.a) || !Colour(parts[5], e.b)) return false;
	for (size_t i = 6; i < parts.size(); i++) {
		const std::vector<std::string> v = Split(parts[i], ',');
		ClanLayer l;
		int flip = 0, style = 0;
		if (v.size() < 7 || v.size() > 10 || (l.symbol = Find(kClanSymbols, kClanSymbolCount, v[0])) < 0 || !Colour(v[1], l.ink)) return false;
		if (!Whole(v[2], -kClanMaxX, kClanMaxX, l.x) || !Whole(v[3], -kClanMaxY, kClanMaxY, l.y) || !Whole(v[4], kClanMinSize, kClanMaxSize, l.wide)) return false;
		if (!Whole(v[5], -kClanMaxTurn, kClanMaxTurn, l.turn) || !Whole(v[6], 0, 1, flip)) return false;
		l.flip = flip != 0;
		l.high = l.wide;
		if (v.size() > 7 && !Whole(v[7], kClanMinSize, kClanMaxSize, l.high)) return false;
		if (v.size() > 8 && !Whole(v[8], kClanMinOpacity, 100, l.opacity)) return false;
		if (v.size() > 9 && !Whole(v[9], 0, 2, style)) return false;
		l.style = static_cast<ClanStyle>(style);
		e.layers.push_back(l);
	}
	int cast = 0;
	if (metal != std::string::npos && !Whole(code.substr(metal + 1), 0, static_cast<int>(ClanMetal::Purple), cast)) return false;
	e.metal = static_cast<ClanMetal>(cast);
	out = e;
	return true;
}

std::string ClanEmblemIn(const std::string &code, ClanMetal metal)
{
	return metal == ClanMetal::None ? code : code + "~" + std::to_string(static_cast<int>(metal));
}

std::string ClanEmblemCode(const ClanEmblem &e)
{
	char text[96];
	const auto piece = [](const ClanPiece *list, int count, int i) { return list[i >= 0 && i < count ? i : 0].id; };
	snprintf(text, sizeof(text), "1|%s|%s|%06x|%06x|%06x", piece(kClanShapes, kClanShapeCount, e.shape), piece(kClanFields, kClanFieldCount, e.field),
		e.rim & 0xffffff, e.a & 0xffffff, e.b & 0xffffff);
	std::string out = text;
	for (const ClanLayer &l : e.layers) {
		snprintf(text, sizeof(text), "|%s,%06x,%d,%d,%d,%d,%d", piece(kClanSymbols, kClanSymbolCount, l.symbol), l.ink & 0xffffff, l.x, l.y, l.wide, l.turn, l.flip ? 1 : 0);
		out += text;
		const int more[] = {l.high, l.opacity, static_cast<int>(l.style)}, usual[] = {l.wide, 100, 0};
		int last = 3;
		while (last > 0 && more[last - 1] == usual[last - 1]) last--;
		for (int i = 0; i < last; i++) out += "," + std::to_string(more[i]);
	}
	return out;
}

ClanEmblem PlainClanEmblem()
{
	return {};
}

double ClanContrast(uint32_t a, uint32_t b)
{
	const double x = Luminance(a), y = Luminance(b);
	return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

std::string ClanHexTyped(const std::string &typed)
{
	std::string out;
	for (const char c : typed) {
		if (out.size() == 6) break;
		if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')) out += c;
		else if (c >= 'a' && c <= 'f') out += static_cast<char>(c - 'a' + 'A');
	}
	return out;
}

bool ClanHexColour(const std::string &hex, uint32_t &rgb)
{
	if ((hex.size() != 6 && hex.size() != 3) || ClanHexTyped(hex) != hex) return false;
	uint32_t v = 0;
	for (const char c : hex) {
		const uint32_t digit = static_cast<uint32_t>(c <= '9' ? c - '0' : c - 'A' + 10);
		v = hex.size() == 3 ? v << 8 | digit * 17 : v << 4 | digit;
	}
	rgb = v;
	return true;
}

std::string ClanHexText(uint32_t rgb)
{
	std::string out;
	for (int shift = 20; shift >= 0; shift -= 4) out += "0123456789ABCDEF"[rgb >> shift & 15];
	return out;
}

uint32_t ClanShade(uint32_t c, double part)
{
	return Channels(c, [](double v, double p) { return v * p; }, part);
}

uint32_t ClanTint(uint32_t c, double part)
{
	return Channels(c, [](double v, double p) { return v + (255 - v) * p; }, part);
}

ClanEmblem RandomClanEmblem(uint32_t seed)
{
	uint32_t state = seed * 2654435761u ^ 0x9e3779b9u;
	const auto roll = [&](int n) {
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		return static_cast<int>(state % static_cast<uint32_t>(n));
	};
	for (int i = 0; i < 4; i++) roll(2);
	const auto pick = [&](auto fits, uint32_t otherwise) {
		std::vector<uint32_t> list;
		for (const uint32_t c : kClanInks) {
			if (fits(c)) list.push_back(c);
		}
		return list.empty() ? otherwise : list[static_cast<size_t>(roll(static_cast<int>(list.size())))];
	};

	ClanEmblem e;
	e.shape = roll(kClanShapeCount);
	e.field = roll(kClanFieldCount);
	e.rim = kClanRims[roll(4)];
	e.a = pick([](uint32_t) { return true; }, 0);
	const uint32_t a = e.a;
	const uint32_t ink = pick([&](uint32_t c) { return ClanContrast(c, a) >= 4; }, ClanContrast(0xf1eee8, a) > ClanContrast(0x171514, a) ? 0xf1eee8 : 0x171514);
	// The second colour is told from the first and leaves the symbol as clear; else it is the first, darker or lighter away from the symbol.
	const uint32_t near = Luminance(ink) > Luminance(a) ? ClanShade(a, 0.6) : ClanTint(a, 0.3);
	e.b = pick([&](uint32_t c) { return c != a && ClanContrast(c, a) >= 1.25 && ClanContrast(c, ink) >= 3; }, near);

	const auto layer = [&](int symbol, int x, int y, int size, bool flip) {
		ClanLayer l;
		l.symbol = symbol;
		l.ink = ink;
		l.x = x;
		l.y = y;
		l.wide = l.high = size;
		l.flip = flip;
		e.layers.push_back(l);
	};
	// The plain shapes and the letters are for building with: alone they say little.
	int figures = 0;
	while (figures < kClanSymbolCount && kClanSymbols[figures].group <= kClanFigures) figures++;
	int main = roll(figures);
	const int way = roll(100);
	// The wreath says something only round another symbol.
	if (main == FindSymbol("laurel")) main = FindSymbol("aguila");
	if (way < 50) layer(main, 0, 0, 100, false);
	else if (way < 70) {
		layer(FindSymbol("arofino"), 0, 0, 122, false);
		layer(main, 0, 0, 72, false);
	}
	else if (way < 85) {
		layer(main, 0, 9, 82, false);
		layer(FindSymbol("estrella"), 0, -32, 28, false);
	}
	else {
		layer(main, -18, -12, 50, false);
		layer(main, 18, -12, 50, true);
		layer(main, 0, 21, 50, false);
	}
	return e;
}

void ClanLayerHandles(const ClanEmblem &e, const ClanLayer &l, ClanSpot out[kClanHandles])
{
	const ClanPiece &shape = kClanShapes[e.shape];
	// A little outside the square, which some symbols go over.
	const double half = 0.54 * shape.scale / 100, w = std::max(5.0, half * l.wide), h = std::max(5.0, half * l.high);
	const double turn = l.turn * 3.14159265358979 / 180, c = std::cos(turn), n = std::sin(turn);
	const ClanSpot at[kClanHandles] = {{-w, -h}, {w, -h}, {w, h}, {-w, h}, {0, -h}, {w, 0}, {0, h}, {-w, 0}, {0, -h - 11}};
	for (int i = 0; i < kClanHandles; i++) out[i] = {50 + l.x + c * at[i].x - n * at[i].y, shape.middle + l.y + n * at[i].x + c * at[i].y};
}
