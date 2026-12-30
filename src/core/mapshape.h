// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// The shape of a random map: the picture a template (data/RandomMap/*.rm.xml) gives the game's generator, where each colour stands for
// sea, land, a place for a settlement or a point of a mountain ridge.
constexpr int kMapShapeSide = 512;
enum MapShapeKind : uint8_t { kShapeSea, kShapeLand, kShapeSettlement, kShapeMountain };

struct MapShape {
	// kMapShapeSide by kMapShapeSide, top row first.
	std::vector<uint8_t> kind;
};

// What each colour (0xRRGGBB) of a template's pictures means: its <color-code> tags.
using MapShapeCodes = std::vector<std::pair<uint32_t, std::string>>;

// Reads an uncompressed BMP of 8, 16, 24 or 32 bits, each pixel by the nearest of `codes`, as the game does; false when it is not one.
bool MapShapeRead(const unsigned char *data, size_t size, const MapShapeCodes &codes, MapShape &out);

// The land of the shape seen from above in the colours of the game's minimap, as 0xAARRGGBB, `px` by `px`, top row first.
std::vector<uint32_t> MapShapeDraw(const MapShape &shape, int px);
