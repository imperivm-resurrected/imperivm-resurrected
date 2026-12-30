// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <set>
#include <string>
#include <vector>

#include "core/clanlife.h"
#include "ui/gameart.h"

namespace {

// Half see-through green, half a flat colour, as the pictures of the game are cut out.
BattleImage HalfCut()
{
	BattleImage art;
	art.w = 65;
	art.h = 76;
	for (int y = 0; y < art.h; y++) {
		for (int x = 0; x < art.w; x++) art.bgra.push_back(x < art.w / 2 ? 0xff00ff00 : 0xffc04020);
	}
	return art;
}

bool Premultiplied(const std::vector<uint32_t> &px)
{
	for (const uint32_t c : px) {
		const uint32_t a = c >> 24;
		if ((c >> 16 & 255) > a || (c >> 8 & 255) > a || (c & 255) > a) return false;
	}
	return true;
}

void Names()
{
	std::set<std::string> names;
	int n = 0;
	for (; GameArtName(n); n++) {
		CHECK(GameArtFile(n) != nullptr);
		names.insert(GameArtName(n));
	}
	CHECK_EQ(static_cast<int>(names.size()), n);
	CHECK(!GameArtName(-1) && !GameArtFile(n));
	// A picture for each errand and each thing that happens to a clan.
	for (const char *kind : {"play", "days", "win", "together", "battle", "battle_win", "duo_play", "weekend", "civs", "win_civs", "duo_win", "captures", "rivals", "big_win", "battle_captures"}) CHECK(names.count(ClanErrandArt(kind)) == 1);
}

void Looks()
{
	const BattleImage art = HalfCut();
	const int w = 52, h = 61;
	for (const GameArtLook look : {GameArtLook::Tile, GameArtLook::Faded, GameArtLook::Coin, GameArtLook::CoinBad, GameArtLook::Cut, GameArtLook::CutFaded}) {
		const int at = GameArtWidth(h, look);
		const std::vector<uint32_t> px = GameArtPixels(art, 0x7a1a16, look, at, h);
		CHECK_EQ(static_cast<int>(px.size()), at * h);
		CHECK(Premultiplied(px));
	}
	CHECK_EQ(GameArtWidth(h), w);
	const auto of = [&](const std::vector<uint32_t> &px, int wide, int x, int y) { return px[static_cast<size_t>(y) * wide + x]; };
	// A tile is solid, with its light behind what was cut out and none of the green.
	const std::vector<uint32_t> tile = GameArtPixels(art, 0x7a1a16, GameArtLook::Tile, w, h);
	for (const uint32_t c : tile) CHECK_EQ(static_cast<int>(c >> 24), 255);
	const uint32_t wall = of(tile, w, w / 4, h / 2);
	CHECK((wall >> 16 & 255) > (wall >> 8 & 255));
	// Without its colour, no channel stands out.
	const uint32_t grey = of(GameArtPixels(art, 0x7a1a16, GameArtLook::Faded, w, h), w, w * 3 / 4, h / 2);
	CHECK((grey >> 16 & 255) - (grey & 255) < 12);
	// Cut out, what was green is empty; a coin has empty corners.
	const std::vector<uint32_t> cut = GameArtPixels(art, 0, GameArtLook::Cut, w, h);
	CHECK_EQ(static_cast<int>(of(cut, w, w / 4, h / 2) >> 24), 0);
	CHECK_EQ(static_cast<int>(of(cut, w, w * 3 / 4, h / 2) >> 24), 255);
	const std::vector<uint32_t> coin = GameArtPixels(art, 0, GameArtLook::Coin, h, h);
	CHECK_EQ(static_cast<int>(of(coin, h, 0, 0) >> 24), 0);
	CHECK_EQ(static_cast<int>(of(coin, h, h / 2, h / 2) >> 24), 255);
	// Nothing to read, or no room: empty, never a crash.
	for (const uint32_t c : GameArtPixels(BattleImage(), 0, GameArtLook::Tile, w, h)) CHECK_EQ(static_cast<int>(c), 0);
	CHECK(GameArtPixels(art, 0, GameArtLook::Tile, 0, 0).empty());
}

}

int main()
{
	Names();
	Looks();
	return test::Summary("gameart");
}
