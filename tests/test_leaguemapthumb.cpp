// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstdint>
#include <string>
#include <vector>

#include "core/mapshape.h"
#include "ui/leaguemapthumb.h"

namespace {

MapShape Of(uint8_t kind)
{
	MapShape s;
	s.kind.assign(static_cast<size_t>(kMapShapeSide) * kMapShapeSide, kind);
	return s;
}

// The plain random map is four shapes, sea and land by turns; a mod's type, all sea; the rest cannot be read.
std::vector<MapShape> Shapes(const std::string &type)
{
	if (type == "randommap") return {Of(kShapeSea), Of(kShapeLand), Of(kShapeLand), Of(kShapeSea)};
	if (type == "m99_sea") return {Of(kShapeSea)};
	return {};
}

std::vector<MapShape> Nothing(const std::string &)
{
	return {};
}

bool Water(uint32_t c)
{
	return (c & 255) > (c >> 16 & 255);
}

}

int main()
{
	// Before anyone says how the shapes are read there is no picture.
	CHECK(LeagueMapThumbPixels("island", 32).empty());
	LeagueMapThumbSetSource(&Shapes);
	const int px = 40;
	const std::vector<uint32_t> any = LeagueMapThumbPixels("randommap", px), sea = LeagueMapThumbPixels("m99_sea", px);
	CHECK_EQ(static_cast<int>(any.size()), px * px);
	CHECK(Water(any[10 * px + 10]) && !Water(any[10 * px + 30]) && !Water(any[30 * px + 10]) && Water(any[30 * px + 30]));
	CHECK_EQ(static_cast<int>(sea.size()), px * px);
	for (uint32_t c : sea) CHECK(Water(c));
	// A type nobody here has, or none at all, is the plain random map.
	CHECK(LeagueMapThumbPixels("m03_other_mod", px) == any);
	CHECK(LeagueMapThumbPixels("", px) == any);
	CHECK(LeagueMapThumbPixels("m99_sea", 0).empty());
	LeagueMapThumbSetSource(&Nothing);
	CHECK(LeagueMapThumbPixels("m99_sea", px).empty());
	return test::Summary("leaguemapthumb");
}
