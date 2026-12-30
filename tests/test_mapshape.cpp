// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/mapshape.h"

namespace {

const MapShapeCodes kCodes = {{0x000000, "sea"}, {0xffffff, "land"}, {0xff0000, "player-stronghold"}, {0xff00ff, "mountain"}};

// The BMP of a picture of 0xRRGGBB, bottom row first: 24 bits, 16 bits of 5-5-5, or 16 bits of 5-6-5 with its masks.
std::vector<unsigned char> Bmp(int side, int bits, bool masks, uint32_t (*color)(int x, int y))
{
	const size_t head = masks ? 66 : 54, stride = (static_cast<size_t>(side) * bits + 31) / 32 * 4;
	std::vector<unsigned char> b(head + stride * side, 0);
	const auto put = [&b](size_t at, uint32_t v, int bytes) {
		for (int i = 0; i < bytes; i++) b[at + i] = static_cast<unsigned char>(v >> (8 * i));
	};
	b[0] = 'B';
	b[1] = 'M';
	put(10, static_cast<uint32_t>(head), 4);
	put(14, 40, 4);
	put(18, static_cast<uint32_t>(side), 4);
	put(22, static_cast<uint32_t>(side), 4);
	put(26, 1, 2);
	put(28, static_cast<uint32_t>(bits), 2);
	if (masks) {
		put(30, 3, 4);
		put(54, 0xf800, 4);
		put(58, 0x7e0, 4);
		put(62, 0x1f, 4);
	}
	for (int y = 0; y < side; y++) {
		for (int x = 0; x < side; x++) {
			const uint32_t c = color(x, y), r = c >> 16 & 255, g = c >> 8 & 255, bl = c & 255;
			const size_t at = head + stride * (side - 1 - y) + static_cast<size_t>(x) * (bits / 8);
			if (bits == 24) put(at, c, 3);
			else put(at, masks ? (r >> 3) << 11 | (g >> 2) << 5 | bl >> 3 : (r >> 3) << 10 | (g >> 3) << 5 | bl >> 3, 2);
		}
	}
	return b;
}

// Quarters: sea and land above, a settlement and a mountain below, none of them in its exact colour.
uint32_t Quarters(int x, int y)
{
	return y < 8 ? (x < 8 ? 0x100808 : 0xf0f8f0) : (x < 8 ? 0xf01010 : 0xf808f0);
}

uint8_t At(const MapShape &s, double u, double v)
{
	return s.kind[static_cast<size_t>(v * kMapShapeSide) * kMapShapeSide + static_cast<size_t>(u * kMapShapeSide)];
}

void Reads()
{
	for (const auto &bmp : {Bmp(16, 24, false, &Quarters), Bmp(16, 16, false, &Quarters), Bmp(16, 16, true, &Quarters)}) {
		MapShape s;
		CHECK(MapShapeRead(bmp.data(), bmp.size(), kCodes, s));
		CHECK_EQ(static_cast<int>(At(s, 0.25, 0.25)), static_cast<int>(kShapeSea));
		CHECK_EQ(static_cast<int>(At(s, 0.75, 0.25)), static_cast<int>(kShapeLand));
		CHECK_EQ(static_cast<int>(At(s, 0.25, 0.75)), static_cast<int>(kShapeSettlement));
		CHECK_EQ(static_cast<int>(At(s, 0.75, 0.75)), static_cast<int>(kShapeMountain));
		// Cut short, it is refused instead of read past its end.
		for (size_t size = 0; size < bmp.size(); size += 7) CHECK(!MapShapeRead(bmp.data(), size, kCodes, s));
	}
	std::vector<unsigned char> bad = Bmp(16, 24, false, &Quarters);
	MapShape s;
	bad[28] = 4;
	CHECK(!MapShapeRead(bad.data(), bad.size(), kCodes, s));
	bad[28] = 24;
	bad[30] = 1;
	CHECK(!MapShapeRead(bad.data(), bad.size(), kCodes, s));
	bad[30] = 0;
	bad[13] = 0xff;
	CHECK(!MapShapeRead(bad.data(), bad.size(), kCodes, s));
}

// Water has more blue than red, and every ground of the drawing the other way round.
bool Water(uint32_t c)
{
	return (c & 255) > (c >> 16 & 255);
}

MapShape Shape(uint8_t (*kind)(int x, int y))
{
	MapShape s;
	for (int y = 0; y < kMapShapeSide; y++) {
		for (int x = 0; x < kMapShapeSide; x++) s.kind.push_back(kind(x, y));
	}
	return s;
}

void Draws()
{
	const int px = 64;
	const auto at = [px](const std::vector<uint32_t> &d, double u, double v) { return d[static_cast<size_t>(v * px) * px + static_cast<size_t>(u * px)]; };
	const std::vector<uint32_t> halves = MapShapeDraw(Shape([](int x, int) -> uint8_t { return x < 256 ? kShapeSea : kShapeLand; }), px);
	CHECK_EQ(static_cast<int>(halves.size()), px * px);
	for (uint32_t c : halves) CHECK_EQ(c >> 24, 0xffu);
	CHECK(Water(at(halves, 0.2, 0.5)));
	CHECK(!Water(at(halves, 0.8, 0.5)));
	// The places for settlements are land like the rest: hundreds of them are only where one could go.
	const std::vector<uint32_t> land = MapShapeDraw(Shape([](int, int) -> uint8_t { return kShapeLand; }), px);
	CHECK(land == MapShapeDraw(Shape([](int x, int y) -> uint8_t { return x % 20 == 0 && y % 20 == 0 ? kShapeSettlement : kShapeLand; }), px));
	// Two points of a mountain within reach are a ridge between them; far apart, nothing between them.
	const std::vector<uint32_t> ridge = MapShapeDraw(Shape([](int x, int y) -> uint8_t { return y == 256 && x % 28 == 0 ? kShapeMountain : kShapeLand; }), px);
	const std::vector<uint32_t> apart = MapShapeDraw(Shape([](int x, int y) -> uint8_t { return y == 256 && (x == 100 || x == 400) ? kShapeMountain : kShapeLand; }), px);
	CHECK(ridge != land);
	CHECK(apart == land);
	// An island of one cell for a settlement is big enough to be seen, without spilling over the sea.
	const std::vector<uint32_t> islet = MapShapeDraw(Shape([](int x, int y) -> uint8_t { return x == 256 && y == 256 ? kShapeSettlement : kShapeSea; }), px);
	CHECK(!Water(at(islet, 0.5, 0.5)));
	CHECK(Water(at(islet, 0.3, 0.5)));
	CHECK(MapShapeDraw(MapShape(), px).empty());
	CHECK(MapShapeDraw(Shape([](int, int) -> uint8_t { return kShapeLand; }), 0).empty());
}

}

int main()
{
	Reads();
	Draws();
	return test::Summary("mapshape");
}
