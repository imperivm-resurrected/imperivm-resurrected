// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "core/gifanim.h"
#include "net/animavatar.h"

#include <map>

namespace {

std::string Word(int n) { return {static_cast<char>(n & 255), static_cast<char>(n >> 8)}; }

// The colours as a GIF packs them, with the table growing up to its limit and starting again.
std::string Pack(const std::vector<uint8_t> &pixels, int minBits)
{
	std::string raw;
	uint32_t hold = 0;
	int held = 0, bits = minBits + 1, codes = (1 << minBits) + 2;
	auto put = [&](int code) {
		hold |= static_cast<uint32_t>(code) << held;
		held += bits;
		while (held >= 8) {
			raw += static_cast<char>(hold & 255);
			hold >>= 8;
			held -= 8;
		}
	};
	std::map<std::pair<int, int>, int> table;
	put(1 << minBits);
	int run = pixels[0];
	for (size_t i = 1; i < pixels.size(); i++) {
		const auto it = table.find({run, pixels[i]});
		if (it != table.end()) {
			run = it->second;
			continue;
		}
		put(run);
		if (codes < 4096) {
			table[{run, pixels[i]}] = codes++;
			if (codes > 1 << bits && bits < 12) bits++;
		}
		else {
			put(1 << minBits);
			table.clear();
			codes = (1 << minBits) + 2;
			bits = minBits + 1;
		}
		run = pixels[i];
	}
	put(run);
	put((1 << minBits) + 1);
	if (held > 0) raw += static_cast<char>(hold & 255);
	std::string out(1, static_cast<char>(minBits));
	for (size_t at = 0; at < raw.size(); at += 255) {
		const std::string block = raw.substr(at, 255);
		out += static_cast<char>(block.size()) + block;
	}
	return out + '\0';
}

std::string Head(int w, int h, int bits)
{
	std::string out = "GIF89a" + Word(w) + Word(h) + static_cast<char>(0x80 | (bits - 1)) + std::string(2, '\0');
	for (int i = 0; i < 1 << bits; i++) out += std::string{static_cast<char>(i), static_cast<char>(i * 2), static_cast<char>(255 - i)};
	return out;
}

uint32_t Colour(int i) { return 0xff000000u | (i & 255) << 16 | (i * 2 & 255) << 8 | (255 - i); }

std::string Picture(int x, int y, int w, int h, const std::vector<uint8_t> &pixels, int bits, int delay, int disposal = 0, int transparent = -1, bool interlaced = false)
{
	std::string out = "\x21\xf9\x04";
	out += static_cast<char>(disposal << 2 | (transparent >= 0 ? 1 : 0));
	out += Word(delay) + static_cast<char>(transparent >= 0 ? transparent : 0) + '\0';
	return out + "\x2c" + Word(x) + Word(y) + Word(w) + Word(h) + static_cast<char>(interlaced ? 0x40 : 0) + Pack(pixels, bits);
}

}

int main()
{
	// A big one, whose table fills up, and the same one with its rows in the order of a slow line.
	const int side = 184;
	std::vector<uint8_t> noise(side * side), woven;
	unsigned seed = 7;
	for (uint8_t &c : noise) c = static_cast<uint8_t>((seed = seed * 1103515245 + 12345) >> 20 & 255);
	for (int pass = 0; pass < 4; pass++) {
		const int start[] = {0, 4, 2, 1}, step[] = {8, 8, 4, 2};
		for (int y = start[pass]; y < side; y += step[pass]) woven.insert(woven.end(), noise.begin() + y * side, noise.begin() + (y + 1) * side);
	}
	const std::string big = Head(side, side, 8) + Picture(0, 0, side, side, noise, 8, 3) + Picture(0, 0, side, side, woven, 8, 0, 0, -1, true) + ";";
	GifAnim g;
	CHECK(g.Open(big));
	CHECK_EQ(g.Count(), size_t(2));
	CHECK_EQ(g.Width(), side);
	for (int i = 0; i < 4; i++) {
		g.Next();
		CHECK_EQ(g.DelayMs(), i % 2 ? 100 : 30);
		bool same = true;
		for (size_t k = 0; k < noise.size(); k++) same = same && g.Picture()[k] == Colour(noise[k]);
		CHECK(same);
	}

	// What each picture leaves for the next one: itself, its hole, or what there was before it.
	const std::string parts = Head(2, 2, 2) + Picture(0, 0, 2, 2, {1, 1, 1, 1}, 2, 5) + Picture(1, 0, 1, 2, {2, 0}, 2, 5, 3, 0) + Picture(0, 0, 1, 1, {3}, 2, 5, 2) +
		Picture(1, 1, 1, 1, {2}, 2, 5) + ";";
	CHECK(g.Open(parts));
	const uint32_t a = Colour(1), b = Colour(2), c = Colour(3);
	const std::vector<std::vector<uint32_t>> want = {{a, a, a, a}, {a, b, a, a}, {c, a, a, a}, {0, a, a, b}};
	for (int round = 0; round < 2; round++) {
		for (const auto &w : want) {
			g.Next();
			CHECK(g.Picture() == w);
		}
	}

	// Nothing that is cut short, still or out of its box; and nothing breaks with what is written wrong.
	CHECK(!g.Open(""));
	CHECK(!g.Open("GIF89a"));
	CHECK(!g.Open(Head(2, 2, 2) + Picture(0, 0, 2, 2, {1, 1, 1, 1}, 2, 5) + ";"));
	CHECK(!g.Open(parts.substr(0, parts.size() - 1)));
	CHECK(!g.Open(Head(2, 2, 2) + Picture(1, 0, 2, 2, {1, 1, 1, 1}, 2, 5) + Picture(0, 0, 1, 1, {1}, 2, 5) + ";"));
	CHECK(!g.Open(Head(4000, 2, 2) + Picture(0, 0, 1, 1, {1}, 2, 5) + Picture(0, 0, 1, 1, {1}, 2, 5) + ";"));
	int opened = 0;
	for (int i = 0; i < 3000; i++) {
		std::string bad = i % 2 ? parts : big.substr(0, 3000) + big.substr(big.size() - 3000);
		for (int k = 0; k < 4; k++) bad[(seed = seed * 1103515245 + 12345) / 65536 % bad.size()] = static_cast<char>(seed >> 9);
		if (!g.Open(bad)) continue;
		opened++;
		for (size_t k = 0; k < std::min<size_t>(g.Count(), 6); k++) g.Next();
	}
	CHECK(opened > 0);

	const std::string item = "items/1276790/ce86cb00f0a516fe1d51018476773eefd3041b43.gif";
	CHECK(SteamItemGif(item));
	for (const std::string &no : {std::string(), std::string("items/"), std::string("items//ce86cb00f0a516fe1d51018476773eefd3041b43.gif"), item + "?", item.substr(1),
			std::string("items/1/../../../../../../../../../../../../evil.gif"), std::string("items/12a/ce86cb00f0a516fe1d51018476773eefd3041b43.gif"),
			std::string("items/1276790/ca9aeaca092068e6c1828d3bdc74fb839e706cc3.jpg"), std::string("items/1276790/ca9aeaca092068e6c182\\d3bdc74fb839e706cc3.gif")}) {
		CHECK(!SteamItemGif(no));
	}
	CHECK(SteamPersonId(76561198000000001ull));
	CHECK(!SteamPersonId(0) && !SteamPersonId(7) && !SteamPersonId(109775244876971981ull));
	return test::Summary("gifanim");
}
