// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cmath>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "core/clanemblem.h"
#include "core/clanemblem_data.h"
#include "ui/clanemblemart.h"
#include "ui/clanframeart.h"
#include "ui/coverart.h"

namespace {

int Symbol(const std::string &id)
{
	int i = 0;
	while (kClanSymbols[i].id != id) i++;
	return i;
}

const std::string kExample = "1|romano|banda|d9b04a|b3161b|6e1220|aguila,f1eee8,0,0,100,0,0";

void Codes()
{
	ClanEmblem e;
	CHECK(ParseClanEmblem(kExample, e));
	CHECK_EQ(ClanEmblemCode(e), kExample);
	CHECK_EQ(e.layers.size(), 1u);
	const std::string full = "1|punico|orla|000000|ffffff|0a0b0c|lobo,010203,-80,90,400,-180,1|cuadro,ffffff,80,-90,3,180,0|lnn,ffffff,0,0,20,0,0,400|n0,ffffff,0,0,20,0,0,20,5|gota,ffffff,0,0,20,0,0,20,100,2";
	CHECK(ParseClanEmblem(full, e));
	CHECK_EQ(ClanEmblemCode(e), full);
	CHECK(ParseClanEmblem(ClanEmblemCode(PlainClanEmblem()), e));
	CHECK_EQ(ClanEmblemCode(e), std::string("1|romano|liso|c3c9cd|4b5157|4b5157"));

	// Of what a layer may leave out, only what is not as usual is written.
	CHECK(ParseClanEmblem(kExample + ",100,100,0", e));
	CHECK_EQ(ClanEmblemCode(e), kExample);
	CHECK(ParseClanEmblem(kExample + ",3,40,1", e));
	CHECK(e.layers[0].wide == 100 && e.layers[0].high == 3 && e.layers[0].opacity == 40 && e.layers[0].style == ClanStyle::Flat);

	std::string many = "1|romano|liso|c3c9cd|4b5157|4b5157";
	for (int i = 0; i < kClanLayers; i++) many += "|sol,f1eee8,0,0,100,0,0";
	CHECK(ParseClanEmblem(many, e));
	ClanEmblem longest;
	size_t longestId = 0;
	for (int i = 0; i < kClanSymbolCount; i++) {
		if (strlen(kClanSymbols[i].id) <= longestId) continue;
		longestId = strlen(kClanSymbols[i].id);
		longest.layers.assign(kClanLayers, ClanLayer());
		for (ClanLayer &l : longest.layers) l = {i, 0xffffff, -kClanMaxX, -kClanMaxY, kClanMaxSize, kClanMaxSize - 1, -kClanMaxTurn, 99, true, ClanStyle::Cut};
	}
	CHECK(ParseClanEmblem(ClanEmblemCode(longest), e) && e == longest);
	const std::string layer = "1|romano|liso|c3c9cd|4b5157|4b5157|";
	const std::vector<std::string> bad = {"", "1", "||||||||", "2" + kExample.substr(1), many + "|sol,f1eee8,0,0,100,0,0", layer, layer + "gato,f1eee8,0,0,100,0,0",
		layer + "sol,F1EEE8,0,0,100,0,0", layer + "sol,f1eee8,81,0,100,0,0", layer + "sol,f1eee8,0,-91,100,0,0", layer + "sol,f1eee8,0,0,2,0,0",
		layer + "sol,f1eee8,0,0,401,0,0", layer + "sol,f1eee8,0,0,100,0,0,2", layer + "sol,f1eee8,0,0,100,0,0,100,4", layer + "sol,f1eee8,0,0,100,0,0,100,101",
		layer + "sol,f1eee8,0,0,100,0,0,100,100,3", layer + "sol,f1eee8,0,0,100,0,0,100,100,0,0", layer + "sol,f1eee8,0,0,100,0,0,",
		layer + "sol,f1eee8,0,0,100,181,0", layer + "sol,f1eee8,0,0,100,0,2", layer + "sol,f1eee8,0,0,100,0", layer + "sol,f1eee8,,0,100,0,0",
		layer + "sol,f1eee8,-,0,100,0,0", layer + "sol,f1eee8,99999999999,0,100,0,0", "1|romano|lunares|c3c9cd|4b5157|4b5157", std::string(kClanCodeSize + 1, '|')};
	for (const std::string &code : bad) {
		CHECK(!ParseClanEmblem(code, e));
		CHECK(e == PlainClanEmblem());
	}
}

// Any cut or change of a good code is read or refused, and what is read draws.
void Damage()
{
	unsigned seed = 7;
	const auto roll = [&](unsigned n) { return (seed = seed * 1103515245u + 12345u) / 65536u % n; };
	int read = 0;
	for (int i = 0; i < 20000; i++) {
		std::string code = ClanEmblemCode(RandomClanEmblem(static_cast<uint32_t>(i)));
		for (unsigned k = 0; k <= roll(3); k++) {
			const size_t at = roll(static_cast<unsigned>(code.size()));
			if (roll(3) == 0) code.erase(at, 1 + roll(9));
			else code[at] = "0123456789abcdef|,-xz\xc3"[roll(22)];
			if (code.empty()) code = "1";
		}
		ClanEmblem e;
		if (!ParseClanEmblem(code, e)) continue;
		read++;
		CHECK_EQ(ClanEmblemCode(e).empty(), false);
		if (i % 40 == 0) CHECK_EQ(ClanEmblemPixels(e, 17, 20).size(), 340u);
	}
	CHECK(read > 500);
}

int Alpha(uint32_t px) { return static_cast<int>(px >> 24); }

void Pieces()
{
	std::set<std::vector<uint32_t>> seen;
	for (int s = 0; s < kClanShapeCount; s++) {
		ClanEmblem e;
		e.shape = s;
		const std::vector<uint32_t> px = ClanEmblemPixels(e, 100, 120);
		CHECK_EQ(Alpha(px[0]), 0);
		CHECK_EQ(Alpha(px[99]), 0);
		CHECK_EQ(Alpha(px[60 * 100 + 50]), 255);
		CHECK(seen.insert(px).second);
		// Premultiplied: no colour goes over its alpha.
		for (const uint32_t c : px) CHECK(static_cast<int>((c >> 16) & 0xff) <= Alpha(c) && static_cast<int>((c >> 8) & 0xff) <= Alpha(c) && static_cast<int>(c & 0xff) <= Alpha(c));
	}
	seen.clear();
	for (int f = 0; f < kClanFieldCount; f++) {
		ClanEmblem e;
		e.field = f;
		e.b = 0xf1eee8;
		CHECK(seen.insert(ClanEmblemPixels(e, 50, 60)).second);
	}
	// Two symbols are told apart even at the size they have beside a name.
	std::vector<std::vector<uint32_t>> tiny;
	std::set<std::vector<uint32_t>> alones;
	for (int s = 0; s < kClanSymbolCount; s++) {
		ClanEmblem e;
		e.layers.push_back({});
		e.layers[0].symbol = s;
		if (kClanSymbols[s].group <= kClanFigures) tiny.push_back(ClanEmblemPixels(e, 17, 20));
		const std::vector<uint32_t> alone = ClanSymbolPixels(s, 0xffffff, 0, 48);
		int covered = 0;
		for (const uint32_t c : alone) covered += Alpha(c) > 128;
		CHECK(covered > 48 * 48 / 10);
		CHECK(alones.insert(alone).second);
	}
	for (size_t a = 0; a < tiny.size(); a++) {
		for (size_t b = 0; b < a; b++) {
			int differ = 0;
			for (size_t i = 0; i < tiny[a].size(); i++) {
				const int d = std::abs(static_cast<int>((tiny[a][i] >> 8) & 0xff) - static_cast<int>((tiny[b][i] >> 8) & 0xff));
				differ += d > 24;
			}
			if (differ * 100 < 340 * 6) printf("%s and %s look alike: %d pixels\n", kClanSymbols[a].id, kClanSymbols[b].id, differ);
			CHECK(differ * 100 >= 340 * 6);
		}
	}
}

void Lots()
{
	std::set<std::string> seen;
	for (uint32_t i = 0; i < 2000; i++) {
		const ClanEmblem e = RandomClanEmblem(i);
		ClanEmblem back;
		CHECK(ParseClanEmblem(ClanEmblemCode(e), back) && back == e);
		CHECK(e == RandomClanEmblem(i));
		CHECK(!e.layers.empty());
		for (const ClanLayer &l : e.layers) CHECK(ClanContrast(l.ink, e.a) >= 3 && ClanContrast(l.ink, e.b) >= 3);
		seen.insert(ClanEmblemCode(e));
	}
	CHECK(seen.size() > 1900);
}

// Where the middle of what is painted in the ink is, in the box's units.
void Middle(const ClanEmblem &e, double &x, double &y)
{
	const std::vector<uint32_t> px = ClanEmblemPixels(e, 100, 120);
	double sx = 0, sy = 0, n = 0;
	for (int j = 0; j < 120; j++) {
		for (int i = 0; i < 100; i++) {
			const uint32_t c = px[static_cast<size_t>(j) * 100 + i];
			if ((c & 0xffffff) != 0x00ff00) continue;
			sx += i;
			sy += j;
			n++;
		}
	}
	CHECK(n > 0);
	x = n ? sx / n : 0;
	y = n ? sy / n : 0;
}

void Placing()
{
	ClanEmblem e;
	e.layers.push_back({});
	ClanLayer &l = e.layers[0];
	l.symbol = Symbol("disco");
	l.ink = 0x00ff00;
	l.wide = l.high = 40;
	double x, y, x2, y2;
	Middle(e, x, y);
	CHECK(std::fabs(x - 49.5) < 1 && std::fabs(y - 59.5) < 1);
	l.x = 20;
	l.y = -15;
	Middle(e, x2, y2);
	CHECK(std::fabs(x2 - x - 20) < 1 && std::fabs(y2 - y + 15) < 1);
	CHECK_EQ(ClanLayerAt(e, 70, 45), 0);
	CHECK_EQ(ClanLayerAt(e, 30, 90), -1);

	// The one on top is the one taken; behind a hollow one, the one that shows.
	e.layers.push_back(l);
	CHECK_EQ(ClanLayerAt(e, 70, 45), 1);
	e.layers[1].symbol = Symbol("aro");
	e.layers[1].wide = e.layers[1].high = 100;
	CHECK_EQ(ClanLayerAt(e, 70, 45), 0);

	// A quarter turn takes a bar from lying to standing.
	ClanEmblem bar;
	bar.layers.push_back({});
	bar.layers[0].symbol = Symbol("barra");
	CHECK_EQ(ClanLayerAt(bar, 50, 60), 0);
	ClanSpot c[kClanHandles];
	ClanLayerHandles(bar, bar.layers[0], c);
	CHECK(c[0].x < c[1].x && std::fabs(c[0].y - c[1].y) < 1e-6 && c[kClanKnob].y < c[kClanSide].y);
	bar.layers[0].turn = 90;
	ClanLayerHandles(bar, bar.layers[0], c);
	CHECK(c[0].y < c[1].y && std::fabs(c[0].x - c[1].x) < 1e-6 && c[kClanKnob].x > c[kClanSide].x);
}

uint32_t At(const ClanEmblem &e, int x, int y) { return ClanEmblemPixels(e, 100, 120)[static_cast<size_t>(y) * 100 + x] & 0xffffff; }

ClanLayer Piece(const char *id, uint32_t ink, int x, int y, int wide, int high)
{
	ClanLayer l;
	l.symbol = Symbol(id);
	l.ink = ink;
	l.x = x;
	l.y = y;
	l.wide = wide;
	l.high = high;
	return l;
}

// Stretching, seeing through and cutting out.
void Building()
{
	ClanEmblem e;
	const uint32_t bare = At(e, 50, 60);
	e.layers.push_back(Piece("cuadro", 0x00ff00, 0, 0, 100, 10));
	CHECK_EQ(At(e, 30, 60), 0x00ff00u);
	CHECK(At(e, 50, 75) != 0x00ff00u);
	e.layers[0].turn = 90;
	CHECK_EQ(At(e, 50, 80), 0x00ff00u);
	CHECK(At(e, 30, 60) != 0x00ff00u);

	e.layers = {Piece("disco", 0x00ff00, 0, 0, 80, 80)};
	e.layers[0].opacity = 50;
	const int g = static_cast<int>(At(e, 50, 60) >> 8 & 0xff), under = static_cast<int>(bare >> 8 & 0xff);
	CHECK(std::abs(g - (under + 255) / 2) <= 2);

	// A hole goes down to the field, and only through what is below it.
	e.layers = {Piece("disco", 0x00ff00, 0, 0, 80, 80), Piece("disco", 0xff0000, 0, 0, 40, 40)};
	e.layers[1].style = ClanStyle::Cut;
	CHECK_EQ(At(e, 50, 60), bare);
	CHECK_EQ(At(e, 50, 40), 0x00ff00u);
	e.layers.push_back(Piece("disco", 0x0000ff, 0, 0, 20, 20));
	CHECK_EQ(At(e, 50, 60), 0x0000ffu);

	// Two pieces of one colour are one figure: no line of shadow between them. Of two colours, one lies over the other.
	const auto clean = [&] {
		const std::vector<uint32_t> px = ClanEmblemPixels(e, 100, 120);
		for (int y = 50; y < 70; y++) {
			for (int x = 35; x < 65; x++) {
				const uint32_t c = px[static_cast<size_t>(y) * 100 + x] & 0xffffff;
				if (c != 0x00ff00 && c != 0x00ee00) return false;
			}
		}
		return true;
	};
	e.layers = {Piece("cuadro", 0x00ff00, 0, 0, 100, 100), Piece("cuadro", 0x00ff00, 0, 0, 20, 20)};
	CHECK(clean());
	e.layers[1].ink = 0x00ee00;
	CHECK(!clean());
	e.layers[1].style = ClanStyle::Flat;
	CHECK(ClanEmblemPixels(e, 100, 120) != ClanEmblemPixels({e.shape, e.field, e.rim, e.a, e.b, {e.layers[0]}}, 100, 120));
}

}

// Changed bit by bit, an emblem ends up as if it had been drawn whole.
static void SheetFollowsTheChanges()
{
	ClanEmblemSheet sheet;
	ClanEmblem e = RandomClanEmblem(3);
	const auto same = [&](int w, int h, bool quick) { return sheet.Paint(e, w, h, quick) == ClanEmblemPixels(e, w, h, quick); };
	CHECK(same(100, 120, false));
	for (int i = 0; i < 6; i++) {
		ClanLayer l;
		l.symbol = i * 31;
		l.x = i * 5 - 12;
		l.style = i == 4 ? ClanStyle::Cut : ClanStyle::Raised;
		l.opacity = i == 3 ? 50 : 100;
		e.layers.push_back(l);
		CHECK(same(100, 120, false));
	}
	for (int i = 0; i < 12; i++) {
		e.layers[static_cast<size_t>(i / 2)].turn += 15;
		e.layers[static_cast<size_t>(i / 2)].y += 3;
		CHECK(same(100, 120, true));
	}
	std::swap(e.layers[1], e.layers[5]);
	CHECK(same(100, 120, true));
	e.a = 0x1b2c54;
	CHECK(same(100, 120, true));
	e.shape = (e.shape + 1) % kClanShapeCount;
	CHECK(same(100, 120, true));
	e.layers.erase(e.layers.begin() + 2);
	CHECK(same(100, 120, true));
	CHECK(same(25, 30, false));
	e.layers.clear();
	CHECK(same(25, 30, false));
	sheet.Drop();
	CHECK(same(25, 30, false));
}

// Every frame on every shield: it leaves the emblem to be seen, stays within its picture and has its plate where the level is written.
static void Frames()
{
	std::set<std::vector<uint32_t>> seen;
	CHECK(ClanFramePixels(0, ClanFrame::None, kClanFrameW, kClanFrameH).empty());
	CHECK(ClanFramePixels(kClanShapeCount, ClanFrame::Gold, kClanFrameW, kClanFrameH).empty());
	for (int shape = 0; shape < kClanShapeCount; shape++) {
		const int plate = static_cast<int>(ClanPlateY(shape));
		CHECK(plate > kClanFrameY + kClanBoxH / 2 && plate < kClanFrameH - 10);
		for (int i = 1; i < kClanFrames; i++) {
			const std::vector<uint32_t> px = ClanFramePixels(shape, static_cast<ClanFrame>(i), kClanFrameW, kClanFrameH);
			CHECK_EQ(px.size(), static_cast<size_t>(kClanFrameW * kClanFrameH));
			const auto alpha = [&](int x, int y) { return px[static_cast<size_t>(y) * kClanFrameW + x] >> 24; };
			CHECK_EQ(alpha(kClanFrameX + 50, kClanFrameY + 60), 0u);
			CHECK_EQ(alpha(kClanFrameX + 50, plate), 255u);
			for (int x = 0; x < kClanFrameW; x++) CHECK(!alpha(x, 0) && !alpha(x, kClanFrameH - 1));
			for (int y = 0; y < kClanFrameH; y++) CHECK(!alpha(0, y) && !alpha(kClanFrameW - 1, y));
			CHECK(seen.insert(px).second);
		}
	}
}

// The metal of the symbols goes with a code only to be drawn: it changes their paint and never the code of the emblem.
static void Metals()
{
	ClanEmblem plain;
	CHECK(ParseClanEmblem(kExample, plain) && plain.metal == ClanMetal::None && ClanEmblemIn(kExample, ClanMetal::None) == kExample);
	std::set<std::vector<uint32_t>> seen = {ClanEmblemPixels(plain, 100, 120)};
	for (const ClanMetal metal : {ClanMetal::Silver, ClanMetal::Gold, ClanMetal::Purple}) {
		ClanEmblem e;
		CHECK(ParseClanEmblem(ClanEmblemIn(kExample, metal), e) && e.metal == metal);
		CHECK_EQ(ClanEmblemCode(e), ClanEmblemCode(plain));
		CHECK(seen.insert(ClanEmblemPixels(e, 100, 120)).second);
	}
}

// A coin is round, has the metal of its level and its own face, and a locked one is darker; a landscape fades where it is written over.
static void Coins()
{
	BattleImage face;
	face.w = face.h = 40;
	for (int i = 0; i < 1600; i++) face.bgra.push_back(0xff000000u | static_cast<uint32_t>(i % 40 * 6) * 0x010101u);
	const auto light = [](const std::vector<uint32_t> &px) {
		uint64_t sum = 0;
		for (const uint32_t c : px) sum += (c >> 16 & 0xff) + (c >> 8 & 0xff) + (c & 0xff);
		return sum;
	};
	std::set<std::vector<uint32_t>> seen;
	for (const int size : {20, 56, 140}) {
		for (int level = 0; level < 5; level++) {
			const std::vector<uint32_t> px = CoinPixels(&face, level, false, size);
			CHECK_EQ(px.size(), static_cast<size_t>(size * size));
			CHECK(px[0] == 0 && px.back() == 0 && px[static_cast<size_t>(size / 2 * size + size / 2)] >> 24 == 255);
			CHECK(seen.insert(px).second && seen.insert(CoinPixels(nullptr, level, false, size)).second);
			CHECK(light(CoinPixels(&face, level, true, size)) < light(px) / 2);
		}
	}
	CHECK(CoinPixels(&face, 0, false, 0).empty());
	const std::vector<uint32_t> whole = LandscapePixels(face, LandscapeLook::Whole, 30, 20), card = LandscapePixels(face, LandscapeLook::Card, 30, 20);
	CHECK(whole.size() == 600 && whole.back() >> 24 == 255 && card[0] >> 24 == 255 && card.back() >> 24 < 20);
	CHECK(LandscapePixels(face, LandscapeLook::Hall, 30, 20)[0] >> 24 < 20 && light(LandscapePixels(face, LandscapeLook::Locked, 30, 20)) < light(whole));
	// Under a room's players it is dark from its first row, darker at the sides, and gone at its foot.
	const std::vector<uint32_t> faces = LandscapePixels(face, LandscapeLook::Faces, 30, 20);
	CHECK(faces[15] >> 24 > 60 && faces[15] >> 24 < 120 && faces[0] >> 24 < faces[15] >> 24 && faces[19 * 30 + 15] >> 24 < 10);
	CHECK(LandscapePixels(BattleImage(), LandscapeLook::Whole, 30, 20).empty());
}

int main()
{
	Metals();
	Coins();
	Frames();
	SheetFollowsTheChanges();
	Codes();
	Damage();
	Pieces();
	Lots();
	Placing();
	Building();
	return test::Summary("clanemblem");
}
