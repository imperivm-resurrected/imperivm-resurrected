// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <random>

#include "core/frametiles.h"

static int Count(const FrameTiles &t)
{
	int pixels = 0;
	t.Runs([&](int l, int top, int r, int b) { pixels += (r - l) * (b - top); });
	return pixels;
}

static void Sets()
{
	FrameTiles t;
	CHECK(!t.Any());
	t.Add(0, 0, 10, 10);
	CHECK(!t.Any());
	t.Fit(150, 100);
	t.Add(-50, -50, 0, 0);
	t.Add(150, 0, 400, 100);
	t.Add(20, 20, 20, 40);
	CHECK(!t.Any());
	t.Add(63, 63, 65, 64);
	CHECK(Count(t) == 128 * 64);
	t.AddAll();
	CHECK(Count(t) == 150 * 100);
	t.Fit(150, 100);
	CHECK(t.Any());
	t.Fit(100, 150);
	CHECK(!t.Any());
}

static void OnlyWhatDiffers()
{
	std::vector<uint32_t> to(200 * 130, 7), from(to);
	FrameTiles where, changed;
	where.Fit(200, 130);
	changed.Fit(200, 130);
	where.AddAll();
	CopyChangedTiles(to, from, where, changed);
	CHECK(!changed.Any());
	from[129 * 200 + 199] = 9;
	CopyChangedTiles(to, from, where, changed);
	CHECK(to == from);
	CHECK(Count(changed) == 8 * 2);
}

// As the render thread keeps its picture: the game writes rectangles, the mod paints over a copy, and the card is sent the tiles. What the
// card ends with is what copying whole images gives.
static void AsWholeImages()
{
	std::mt19937 rnd(5);
	const int w = 333, h = 210;
	const auto upTo = [&](int n) { return static_cast<int>(rnd() % static_cast<unsigned>(n)); };
	std::vector<uint32_t> game(w * h, 1), clean(game), local(game), card(game);
	FrameTiles written, changed, painted, upload;
	for (FrameTiles *t : {&written, &changed, &painted, &upload}) t->Fit(w, h);
	bool same = true;
	for (int step = 0; step < 3000; step++) {
		for (int n = upTo(4); n > 0; n--) {
			const int l = upTo(w), t = upTo(h), r = l + 1 + upTo(w - l), b = t + 1 + upTo(h - t);
			const uint32_t v = static_cast<uint32_t>(upTo(3));
			for (int y = t; y < b; y++) std::fill(game.begin() + y * w + l, game.begin() + y * w + r, v);
			written.Add(l, t, r, b);
		}
		CopyChangedTiles(clean, game, written, changed);
		written.Clear();
		changed.Add(painted);
		CopyTiles(local, clean, changed);
		upload.Add(changed);
		changed.Clear();
		painted.Clear();
		std::vector<uint32_t> whole(game);
		if (upTo(2)) {
			const int l = upTo(w), t = upTo(h), r = (std::min)(w, l + 40), b = (std::min)(h, t + 30);
			for (int y = t; y < b; y++) {
				for (int x = l; x < r; x++) {
					local[y * w + x] += 100;
					whole[y * w + x] += 100;
				}
			}
			painted.Add(l, t, r, b);
			upload.Add(painted);
		}
		// Not every picture reaches the card.
		if (!upTo(4)) continue;
		CopyTiles(card, local, upload);
		upload.Clear();
		same = same && card == whole;
	}
	CHECK(same);
}

int main()
{
	Sets();
	OnlyWhatDiffers();
	AsWholeImages();
	return test::Summary("frametiles");
}
