// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "core/clanemblem.h"

// The clans' emblems drawn from their pieces, smooth at any size. Pictures only: nothing here draws on the screen. An emblem is a box
// of kClanBoxW x kClanBoxH; all are premultiplied BGRA, top row first.
constexpr int kClanBoxW = 100, kClanBoxH = 120;

// `quick` smooths it less, for one that changes while it is held.
std::vector<uint32_t> ClanEmblemPixels(const ClanEmblem &e, int w, int h, bool quick = false);

// An emblem drawn again and again while it changes, as in the editor: what stays the same is kept from one time to the next, so moving a
// symbol costs that symbol and the ones over it. The same pixels as ClanEmblemPixels.
class ClanEmblemSheet {
public:
	ClanEmblemSheet();
	~ClanEmblemSheet();
	const std::vector<uint32_t> &Paint(const ClanEmblem &e, int w, int h, bool quick = false);
	// Frees what is kept, tens of megabytes on a large one.
	void Drop();

private:
	struct Work;
	std::unique_ptr<Work> work_;
};

// One symbol alone in its colours over nothing, for the editor's tiles; `under` is what it lies on, which its details take after.
std::vector<uint32_t> ClanSymbolPixels(int symbol, uint32_t ink, uint32_t under, int size);

// The layer under a point of the box (in its units), the topmost first: one whose drawing is there, else one whose square is. -1: none.
int ClanLayerAt(const ClanEmblem &e, double x, double y);
