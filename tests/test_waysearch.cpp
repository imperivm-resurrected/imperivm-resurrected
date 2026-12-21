// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <queue>
#include <random>
#include <utility>
#include <vector>

#include "core/tilesearch.h"
#include "core/waysearch.h"

namespace {
const int kMost = 8000;
uint32_t None(int, int) { return 0; }

struct Map {
	int side = 0;
	std::vector<uint8_t> closed;
	bool Closed(int x, int y) const { return closed[static_cast<size_t>(y) * side + x] != 0; }
};

Map Make(std::mt19937 &r, int side)
{
	Map m;
	m.side = side;
	m.closed.assign(static_cast<size_t>(side) * side, 0);
	const int style = r() % 4;
	for (int y = 0; y < side; y++)
		for (int x = 0; x < side; x++) {
			uint8_t &at = m.closed[static_cast<size_t>(y) * side + x];
			if (!x || !y || x == side - 1 || y == side - 1) at = 1;
			else if (style == 1) at = r() % 100 < 28;
			else if (style == 2) at = y % 9 == 4 && r() % 40 != 0;
		}
	for (int i = 0; style == 3 && i < side / 2; i++) {
		const int x0 = r() % side, y0 = r() % side, w = 1 + r() % 14, h = 1 + r() % 14;
		for (int y = y0; y < y0 + h && y < side; y++)
			for (int x = x0; x < x0 + w && x < side; x++) m.closed[static_cast<size_t>(y) * side + x] = 1;
	}
	return m;
}

bool Step(const Map &m, int x, int y, int dx, int dy)
{
	if (m.Closed(x + dx, y + dy)) return false;
	return !dx || !dy || !m.Closed(x + dx, y) || !m.Closed(x, y + dy);
}

// The least cost from the start to each tile, by Dijkstra.
std::vector<uint32_t> Costs(const Map &m, int sx, int sy)
{
	std::vector<uint32_t> cost(m.closed.size(), 0xffffffffu);
	std::priority_queue<std::pair<uint32_t, int>, std::vector<std::pair<uint32_t, int>>, std::greater<std::pair<uint32_t, int>>> open;
	cost[static_cast<size_t>(sy) * m.side + sx] = 0;
	open.push({0, sy * m.side + sx});
	while (!open.empty()) {
		const auto [c, at] = open.top();
		open.pop();
		if (c != cost[at]) continue;
		const int x = at % m.side, y = at / m.side;
		if (!x || !y || x == m.side - 1 || y == m.side - 1) continue;
		for (int dy = -1; dy <= 1; dy++)
			for (int dx = -1; dx <= 1; dx++) {
				if ((!dx && !dy) || !Step(m, x, y, dx, dy)) continue;
				const uint32_t next = c + (dx && dy ? WaySearch::kDiagonal : WaySearch::kStraight);
				const int to = at + dy * m.side + dx;
				if (next < cost[to]) {
					cost[to] = next;
					open.push({next, to});
				}
			}
	}
	return cost;
}

// Every way found is open all along and as short as there is; not found only when there is none within reach.
void Shortest()
{
	std::mt19937 r(20261218);
	WaySearch search;
	int found = 0, broken = 0, longer = 0, missed = 0, farther = 0;
	for (int i = 0; i < 1500; i++) {
		const Map m = Make(r, i % 10 == 0 ? 200 : 24 + r() % 60);
		const int sx = 1 + r() % (m.side - 2), sy = 1 + r() % (m.side - 2), gx = 1 + r() % (m.side - 2), gy = 1 + r() % (m.side - 2);
		const WaySearch::End end = search.Run({sx, sy}, {gx, gy}, m.side, kMost, [&](int x, int y) { return m.Closed(x, y); },
			[&](int x, int y) { return x == gx && y == gy ? 1 : 0; }, None);
		const std::vector<uint32_t> cost = Costs(m, sx, sy);
		const std::vector<WaySearch::Tile> &path = search.Path();
		const uint32_t least = cost[static_cast<size_t>(gy) * m.side + gx];
		if (end == WaySearch::End::kOutside || path.empty() || path.back().x != sx || path.back().y != sy) {
			broken++;
			continue;
		}
		uint32_t took = 0;
		for (size_t k = 0; k + 1 < path.size(); k++) {
			const int dx = path[k].x - path[k + 1].x, dy = path[k].y - path[k + 1].y;
			if (std::abs(dx) > 1 || std::abs(dy) > 1 || (!dx && !dy) || !Step(m, path[k + 1].x, path[k + 1].y, dx, dy)) broken++;
			took += dx && dy ? WaySearch::kDiagonal : WaySearch::kStraight;
		}
		if (end == WaySearch::End::kFound) {
			found++;
			if (took != least || path[0].x != gx || path[0].y != gy) longer++;
			continue;
		}
		if (least != 0xffffffffu && search.Taken() < kMost) missed++;
		// The nearest of those it could get to.
		if (least == 0xffffffffu && search.Taken() < kMost) {
			int64_t best = INT64_MAX;
			for (int at = 0; at < m.side * m.side; at++) {
				if (cost[at] == 0xffffffffu) continue;
				const int64_t dx = at % m.side - gx, dy = at / m.side - gy;
				best = (std::min)(best, dx * dx + dy * dy);
			}
			const int64_t dx = path[0].x - gx, dy = path[0].y - gy;
			farther += dx * dx + dy * dy != best;
		}
	}
	CHECK_EQ(broken, 0);
	CHECK_EQ(longer, 0);
	CHECK_EQ(missed, 0);
	CHECK_EQ(farther, 0);
	CHECK(found > 600);
}

void Ends()
{
	WaySearch search;
	// Without a closed border the search leaves the map and says so.
	CHECK(search.Run({1, 1}, {500, 500}, 8, kMost, [](int, int) { return false; }, [](int, int) { return 0; }, None) == WaySearch::End::kOutside);
	CHECK(search.Path().empty());
	CHECK(search.Run({9, 1}, {5, 5}, 8, kMost, [](int, int) { return false; }, [](int, int) { return 0; }, None) == WaySearch::End::kOutside);
	// No goals at all.
	CHECK(search.Run({4, 4}, {6, 6}, 16, kMost, [](int, int) { return false; }, [](int, int) { return -1; }, None) == WaySearch::End::kNotFound);
	CHECK(search.Path().size() == 1);
	// It gives up after as many tiles as it was told.
	CHECK(search.Run({200, 200}, {250, 250}, 400, kMost, [](int, int) { return false; }, [](int, int) { return 0; }, None) == WaySearch::End::kTooFar);
	CHECK_EQ(search.Taken(), kMost);
	CHECK(search.Path().front().x == 250 && search.Path().front().y == 250);
}

// How farther the straightened way goes: from each corner to the farthest tile with nothing closed between, as the game's SmoothPath looks.
template <class T> double Straightened(const Map &m, std::vector<T> path)
{
	std::reverse(path.begin(), path.end());
	const auto clear = [&](T a, T b) {
		const int n = (std::max)(std::abs(b.x - a.x), std::abs(b.y - a.y));
		int px = a.x, py = a.y;
		for (int i = 1; i <= n; i++) {
			const int x = a.x + static_cast<int>(std::lround(static_cast<double>(b.x - a.x) * i / n)), y = a.y + static_cast<int>(std::lround(static_cast<double>(b.y - a.y) * i / n));
			if (!Step(m, px, py, x - px, y - py)) return false;
			px = x;
			py = y;
		}
		return true;
	};
	double length = 0;
	for (size_t at = 0; at + 1 < path.size();) {
		size_t to = path.size() - 1;
		while (to > at + 1 && !clear(path[at], path[to])) to--;
		length += std::hypot(path[to].x - path[at].x, path[to].y - path[at].y);
		at = to;
	}
	return length;
}

double Ms()
{
	LARGE_INTEGER t, f;
	QueryPerformanceCounter(&t);
	QueryPerformanceFrequency(&f);
	return t.QuadPart * 1000.0 / f.QuadPart;
}

// A thousand units sent across a country of woods, hills and a walled town, with the game's search and with this one.
void Army()
{
	std::mt19937 r(7);
	Map m;
	m.side = 512;
	m.closed.assign(512 * 512, 0);
	for (int i = 0; i < 512; i++) m.closed[i] = m.closed[511 * 512 + i] = m.closed[i * 512] = m.closed[i * 512 + 511] = 1;
	for (int i = 0; i < 420; i++) {
		const int x0 = r() % 500, y0 = r() % 500, w = 2 + r() % 12, h = 2 + r() % 12;
		for (int y = y0; y < y0 + h && y < 512; y++)
			for (int x = x0; x < x0 + w && x < 512; x++) m.closed[y * 512 + x] = 1;
	}
	TileSearch game;
	WaySearch ours;
	double gameMs = 0, ourMs = 0, gameFar = 0, ourFar = 0;
	int both = 0, taken = 0, lost = 0;
	for (int order = 0; order < 8; order++) {
		const int cx = 80 + r() % 350, cy = 80 + r() % 350, tx = cx + static_cast<int>(r() % 140) - 70, ty = cy + static_cast<int>(r() % 140) - 70;
		for (int u = 0; u < 1000; u++) {
			const int ox = static_cast<int>(r() % 40) - 20, oy = static_cast<int>(r() % 40) - 20;
			const int sx = cx + ox, sy = cy + oy, gx = std::clamp(tx + ox, 1, 510), gy = std::clamp(ty + oy, 1, 510);
			if (m.Closed(sx, sy) || m.Closed(gx, gy)) continue;
			const auto blocked = [&](int x, int y) { return m.Closed(x, y); };
			const auto visit = [&](int x, int y) { return x == gx && y == gy ? 1 : 0; };
			const double t0 = Ms();
			const bool a = game.Run({sx, sy}, {gx, gy}, 512, blocked, visit) == TileSearch::End::kFound;
			const double t1 = Ms();
			const bool b = ours.Run({sx, sy}, {gx, gy}, 512, kMost, blocked, visit, None) == WaySearch::End::kFound;
			const double t2 = Ms();
			gameMs += t1 - t0;
			ourMs += t2 - t1;
			taken += ours.Taken();
			lost += a && !b;
			if (!a || !b) continue;
			both++;
			gameFar += Straightened(m, game.Path());
			ourFar += Straightened(m, ours.Path());
		}
	}
	printf("army: %d ways; the game's search %.1f ms, this one %.1f ms, %d tiles each; straightened %.1f and %.1f tiles\n", both, gameMs, ourMs,
		taken / (std::max)(both, 1), gameFar / both, ourFar / both);
	CHECK_EQ(lost, 0);
	CHECK(ourFar <= gameFar * 1.005);
}
}

int main()
{
	Shortest();
	Ends();
	Army();
	return test::Summary("waysearch");
}
