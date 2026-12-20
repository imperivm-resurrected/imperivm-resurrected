// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <string>

#include "core/rlesprite.h"

static void U32(std::string &s, uint32_t v) { s.append(reinterpret_cast<const char *>(&v), 4); }

// 3x2 pixels: the entries 5 and 200 at the right of the first row, the entry 63 alone at the left of the second.
static const std::string kPixels("\x04\x00\x08\x00" "\x01\x02\x05\xc8" "\x00\x01\x3f\x02\x00", 13);

static void Head(std::string &s, uint32_t mode, uint32_t cols, uint32_t rows)
{
	s = "IMGRLE";
	U32(s, mode);
	U32(s, 0);
	U32(s, 0);
	U32(s, cols);
	U32(s, rows);
}

static void Cell(std::string &s, uint16_t format = 1)
{
	U32(s, 10);
	U32(s, static_cast<uint32_t>(-4));
	U32(s, 12);
	U32(s, static_cast<uint32_t>(-3));
	s += "RLE2";
	U32(s, 3);
	U32(s, 2);
	s.append(reinterpret_cast<const char *>(&format), 2);
	U32(s, static_cast<uint32_t>(kPixels.size()));
	U32(s, 0);
	U32(s, 0);
	U32(s, 0);
}

static bool Parse(const std::string &s, SpriteSheet &out) { return ParseSpriteSheet(reinterpret_cast<const uint8_t *>(s.data()), s.size(), out); }

int main()
{
	std::string file;
	Head(file, 2, 3, 1);
	Cell(file);
	file += kPixels;
	// An empty cell has its corners the other way round and no block; the last one keeps its pixels in rle.mmp.
	U32(file, 0);
	U32(file, 0);
	U32(file, static_cast<uint32_t>(-1));
	U32(file, static_cast<uint32_t>(-1));
	Cell(file);
	file += "pamm";
	U32(file, 123456);
	U32(file, 2);
	U32(file, 0x00112233);
	U32(file, 0x00445566);

	SpriteSheet sheet;
	CHECK(Parse(file, sheet));
	CHECK_EQ(sheet.cols, 3);
	CHECK_EQ(sheet.rows, 1);
	CHECK(sheet.playerColor);
	CHECK_EQ(sheet.cells.size(), size_t(3));
	CHECK_EQ(sheet.cells[0].x, 10);
	CHECK_EQ(sheet.cells[0].y, -4);
	CHECK(!sheet.cells[0].outside);
	CHECK(sheet.cells[1].Empty());
	CHECK(sheet.cells[2].outside);
	CHECK_EQ(sheet.cells[2].offset, 123456u);
	CHECK_EQ(sheet.palette.size(), size_t(2));

	SpritePixels px;
	const SpriteCell &c = sheet.cells[0];
	const auto *data = reinterpret_cast<const uint8_t *>(file.data()) + c.offset;
	CHECK(DecodeSprite(c, data, c.size, px));
	CHECK(px.index == std::vector<int16_t>({-1, 5, 200, 63, -1, -1}));
	for (size_t cut = 0; cut < c.size; cut++) CHECK(!DecodeSprite(c, data, cut, px));

	// The player's full colour is the last of its 64 entries; the rest of the palette is the sheet's own.
	CHECK_EQ(SpriteColor(sheet, 63, 0xc4161c), 0xc4161cu);
	CHECK_EQ(SpriteColor(sheet, 7, 0x804020), 0x201008u);
	sheet.playerColor = false;
	CHECK_EQ(SpriteColor(sheet, 1, 0xc4161c), 0x445566u);
	CHECK_EQ(SpriteColor(sheet, 200, 0xc4161c), 0u);

	for (size_t cut = 0; cut < file.size(); cut++) CHECK(!Parse(file.substr(0, cut), sheet));
	// A shadow: the same runs without the pixels, and no palette.
	Head(file, 4, 1, 1);
	Cell(file, 7);
	file += "pamm";
	U32(file, 77);
	U32(file, 0);
	CHECK(Parse(file, sheet));
	SpriteCell shape = sheet.cells[0];
	CHECK(shape.mask);
	const uint8_t runs[] = {4, 0, 6, 0, 1, 2, 0, 1, 2, 0};
	CHECK(DecodeSprite(shape, runs, sizeof(runs), px));
	CHECK(px.index == std::vector<int16_t>({-1, 0, 0, 0, -1, -1}));
	for (size_t cut = 0; cut < sizeof(runs); cut++) CHECK(!DecodeSprite(shape, runs, cut, px));
	Head(file, 3, 1, 1);
	Cell(file);
	file += kPixels;
	U32(file, 0);
	CHECK(!Parse(file, sheet));
	Head(file, 1, 1, 1);
	Cell(file, 3);
	file += kPixels;
	U32(file, 0);
	CHECK(!Parse(file, sheet));
	return test::Summary("rlesprite");
}
