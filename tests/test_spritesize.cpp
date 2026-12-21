// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/diagcap.h"
#include "mods/spritesize.h"

namespace {

void Sizes()
{
	CHECK(!SpriteIsBig(400, 400));
	CHECK(SpriteIsBig(401, 10));
	CHECK(SpriteIsBig(10, 401));
	CHECK(!SpriteIsThin(120, 10));
	CHECK(SpriteIsThin(121, 10));
	CHECK(SpriteIsThin(2, 42));
	CHECK(!SpriteIsThin(56, 5));
	// unreadable sizes are neither
	CHECK(!SpriteIsThin(0, 500));
	CHECK(!SpriteIsThin(-5, 500));
	CHECK(!SpriteSizeReadable(100000, 5));
	CHECK(SpriteSizeReadable(1939, 1427));
}

void Folders()
{
	CHECK_EQ(SpriteFolder("buildings/kwalls_g42/gatenw/layer05.rle.mmp"), std::string("buildings/kwalls_g42/gatenw"));
	CHECK_EQ(SpriteEntityFolder("Buildings\\KWalls_g42\\GateNW\\GateNW.ent.xml"), std::string("buildings/kwalls_g42/gatenw"));
	CHECK_EQ(SpriteFolder("layer.rle"), std::string());
}

void Put32(std::string &s, uint32_t v)
{
	for (int i = 0; i < 4; i++) s += static_cast<char>(v >> (8 * i));
}

// A descriptor of one row of cells {w, h}; `pamm` cells have no pixels, the others carry `dataSize` bytes.
std::string Descriptor(const std::vector<std::pair<int, int>> &cells, bool pamm, uint32_t dataSize = 3)
{
	std::string s = "IMGRLE";
	Put32(s, 2), Put32(s, 0), Put32(s, 0), Put32(s, static_cast<uint32_t>(cells.size())), Put32(s, 1);
	for (const auto &c : cells) {
		Put32(s, 0), Put32(s, 0), Put32(s, c.first - 1), Put32(s, c.second - 1);
		s += "RLE2";
		Put32(s, c.first), Put32(s, c.second);
		s += std::string(2, '\1');
		Put32(s, pamm ? 100 : dataSize), Put32(s, 0), Put32(s, 0), Put32(s, 64);
		if (pamm) s += "pamm", Put32(s, 12345);
		else s += std::string(dataSize, 'x');
	}
	return s;
}

SpriteScan Scan(const std::string &s)
{
	return SpriteScanDescriptor([&s](uint64_t at, void *out, size_t n) {
		if (at + n > s.size()) return false;
		memcpy(out, s.data() + at, n);
		return true;
	}, s.size());
}

void Descriptors()
{
	SpriteScan a = Scan(Descriptor({{646, 121}, {20, 20}, {512, 28}}, true));
	CHECK(a.descriptor);
	CHECK(!a.damaged);
	CHECK_EQ(a.cells, 3u);
	CHECK_EQ(a.big, 2u);
	CHECK_EQ(a.bigW, 646);
	CHECK_EQ(a.thin, 1u);
	CHECK_EQ(a.thinW, 512);
	CHECK_EQ(a.thinH, 28);
	CHECK_EQ(a.mismatch, 0u);
	// pixels inside the file are skipped, not read
	SpriteScan b = Scan(Descriptor({{10, 10}, {1000, 3}}, false, 500));
	CHECK(!b.damaged);
	CHECK_EQ(b.cells, 2u);
	CHECK_EQ(b.thin, 1u);
	CHECK(!Scan("not a sprite at all, not at all").descriptor);
	CHECK(!Scan("IMG").descriptor);
}

void Damaged()
{
	std::string cut = Descriptor({{10, 10}, {20, 20}}, false, 500);
	cut.resize(cut.size() - 100);
	SpriteScan c = Scan(cut);
	CHECK(c.descriptor);
	CHECK(c.damaged != nullptr);
	std::string absurd = "IMGRLE";
	Put32(absurd, 2), Put32(absurd, 0), Put32(absurd, 0), Put32(absurd, 100000), Put32(absurd, 100000);
	CHECK(Scan(absurd).damaged != nullptr);
	// a rectangle that is not the size in the RLE2 header
	std::string wrong = Descriptor({{10, 10}}, true);
	wrong[26 + 8] = 40;
	CHECK_EQ(Scan(wrong).mismatch, 1u);
}

void Cap()
{
	DiagCapReset();
	unsigned thin = 0;
	for (int i = 0; i < 100; i++) thin += DiagCapTake(kDiagThinSprite, "content") ? 1 : 0;
	CHECK_EQ(thin, 24u);
	// another group still has its room
	CHECK(DiagCapTake(kDiagMatch, "game"));
	CHECK(DiagCapUsed() <= kDiagLineCap);
	for (int i = 0; i < 100; i++) {
		DiagCapTake(kDiagBigSprite, "content");
		DiagCapTake(kDiagMatch, "game");
	}
	CHECK_EQ(DiagCapUsed(), kDiagLineCap);
	DiagCapReset();
}

}

int main()
{
	Sizes();
	Folders();
	Descriptors();
	Damaged();
	Cap();
	return test::Summary("spritesize");
}
