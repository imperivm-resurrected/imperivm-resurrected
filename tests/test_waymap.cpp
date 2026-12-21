// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <windows.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <queue>
#include <random>
#include <utility>
#include <vector>

#include "core/tilesearch.h"
#include "core/waymap.h"
#include "core/workers.h"

namespace {
typedef WayMap::Tile Tile;

struct Map {
	int width = 0, height = 0, row = 0;
	std::vector<uint32_t> bits;

	Map(int w, int h) : width(w), height(h), row((w + 31) / 32), bits(static_cast<size_t>(row) * h, 0) {}
	WayMap::Closed View() const { return {bits.data(), row, width, height}; }
	bool At(int x, int y) const { return View().At(x, y); }
	void Set(int x, int y, bool closed)
	{
		if (x < 0 || y < 0 || x >= width || y >= height) return;
		uint32_t &d = bits[static_cast<size_t>(y) * row + (x >> 5)];
		d = closed ? d | 1u << (x & 31) : d & ~(1u << (x & 31));
	}
	void Box(int x0, int y0, int w, int h, bool closed)
	{
		for (int y = y0; y < y0 + h; y++)
			for (int x = x0; x < x0 + w; x++) Set(x, y, closed);
	}
	void Wall(int x0, int y0, int w, int h)
	{
		Box(x0, y0, w, 2, true);
		Box(x0, y0 + h - 2, w, 2, true);
		Box(x0, y0, 2, h, true);
		Box(x0 + w - 2, y0, 2, h, true);
	}
	bool Step(Tile t, int d) const
	{
		const int x = t.x + WaySearch::kDx[d], y = t.y + WaySearch::kDy[d];
		return !At(x, y) && (d < 4 || !At(x, t.y) || !At(t.x, y));
	}
};

std::vector<uint32_t> Costs(const Map &m, Tile from)
{
	std::vector<uint32_t> cost(static_cast<size_t>(m.width) * m.height, 0xffffffffu);
	typedef std::pair<uint32_t, int> Open;
	std::priority_queue<Open, std::vector<Open>, std::greater<Open>> open;
	cost[static_cast<size_t>(from.y) * m.width + from.x] = 0;
	open.push({0, from.y * m.width + from.x});
	while (!open.empty()) {
		const auto [c, at] = open.top();
		open.pop();
		if (c != cost[at]) continue;
		const Tile t = {at % m.width, at / m.width};
		for (int d = 0; d < 8; d++) {
			if (!m.Step(t, d)) continue;
			const int to = at + WaySearch::kDy[d] * m.width + WaySearch::kDx[d];
			if (c + WaySearch::Cost(d) >= cost[to]) continue;
			cost[to] = c + WaySearch::Cost(d);
			open.push({cost[to], to});
		}
	}
	return cost;
}

// What a way costs from its start (its last tile), or 0xffffffff when some step of it cannot be given.
uint32_t CostOf(const Map &m, const std::vector<Tile> &path)
{
	uint32_t cost = 0;
	for (size_t i = path.size(); i-- > 1;) {
		int step = -1;
		for (int d = 0; d < 8; d++)
			if (path[i].x + WaySearch::kDx[d] == path[i - 1].x && path[i].y + WaySearch::kDy[d] == path[i - 1].y) step = d;
		if (step < 0 || !m.Step(path[i], step)) return 0xffffffffu;
		cost += WaySearch::Cost(step);
	}
	return cost;
}

Map Country(std::mt19937 &r, int w, int h, int woods)
{
	Map m(w, h);
	for (int i = 0; i < woods; i++) m.Box(r() % w, r() % h, 2 + r() % 12, 2 + r() % 12, true);
	for (int i = 0; i < w * h / 12000 + 1; i++) {
		const int x = r() % w, y = r() % h, side = 20 + r() % 40;
		m.Wall(x, y, side, side);
		if (r() % 3) m.Box(x + side / 2, y, 3, 2, false);
	}
	return m;
}

bool Same(const std::vector<Tile> &a, const std::vector<Tile> &b)
{
	return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](Tile p, Tile q) { return p.x == q.x && p.y == q.y; });
}

// Ways that can be walked, little longer than the shortest, to the nearest tile there is when the goal cannot be reached; and the same
// whatever was searched before, with the gates opening and shutting meanwhile.
void Ways()
{
	std::mt19937 r(20261218);
	int wrong = 0, missed = 0, notNearest = 0, remembered = 0, found = 0, closedStart = 0;
	double extra = 0, worst = 0;
	for (int round = 0; round < 12; round++) {
		Map m = Country(r, 90 + r() % 200, 90 + r() % 200, 60);
		WayMap kept;
		for (int i = 0; i < 60; i++) {
			if (r() % 4 == 0) m.Box(r() % m.width, r() % m.height, 1 + r() % 4, 1 + r() % 4, r() % 2 == 0);
			kept.Changed();
			const Tile start = {static_cast<int>(r() % m.width), static_cast<int>(r() % m.height)}, middle = {static_cast<int>(r() % m.width), static_cast<int>(r() % m.height)};
			std::vector<Tile> goals;
			if (!m.At(middle.x, middle.y)) goals.push_back(middle);
			const auto visit = [&](int x, int y) { return !goals.empty() && x == middle.x && y == middle.y ? 1 : 0; };
			WaySearch::End end, again;
			WayMap fresh;
			const bool left = kept.Run(start, middle, goals, m.View(), visit, end), leftAgain = fresh.Run(start, middle, goals, m.View(), visit, again);
			remembered += left != leftAgain || (left && (end != again || !Same(kept.Path(), fresh.Path())));
			if (!left) continue;
			const std::vector<Tile> &path = kept.Path();
			const uint32_t cost = CostOf(m, path);
			if (cost == 0xffffffffu || path.back().x != start.x || path.back().y != start.y) {
				wrong++;
				continue;
			}
			if (m.At(start.x, start.y)) {
				closedStart++;
				continue;
			}
			const std::vector<uint32_t> costs = Costs(m, start);
			const uint32_t least = goals.empty() ? 0xffffffffu : costs[static_cast<size_t>(middle.y) * m.width + middle.x];
			missed += (end == WaySearch::End::kFound) != (least != 0xffffffffu);
			if (end == WaySearch::End::kFound) {
				wrong += path[0].x != middle.x || path[0].y != middle.y;
				found++;
				const double more = least ? static_cast<double>(cost) / least - 1 : 0;
				extra += more;
				worst = (std::max)(worst, least > 300 ? more : 0);
				continue;
			}
			int64_t best = INT64_MAX;
			for (int at = 0; at < m.width * m.height; at++) {
				if (costs[at] == 0xffffffffu) continue;
				const int64_t dx = at % m.width - middle.x, dy = at / m.width - middle.y;
				best = (std::min)(best, dx * dx + dy * dy);
			}
			const int64_t dx = path[0].x - middle.x, dy = path[0].y - middle.y;
			notNearest += dx * dx + dy * dy != best;
		}
	}
	printf("ways: %d found, %.2f%% longer than the shortest, the worst of the long ones %.1f%%; %d from a closed tile\n", found, 100 * extra / found, 100 * worst, closedStart);
	CHECK_EQ(wrong, 0);
	CHECK_EQ(missed, 0);
	CHECK_EQ(notNearest, 0);
	CHECK_EQ(remembered, 0);
	CHECK(found > 200 && closedStart > 20);
	CHECK(extra / found < 0.03);
}

// Of several goals the nearest it can get to; and the way ends at the first tile that is one.
void Goals()
{
	Map m(200, 200);
	m.Wall(100, 80, 40, 40);
	WayMap ways;
	WaySearch::End end;
	const std::vector<Tile> ring = {{120, 100}, {150, 100}, {99, 100}, {120, 60}};
	const auto visit = [&](int x, int y) { return std::any_of(ring.begin(), ring.end(), [&](Tile t) { return t.x == x && t.y == y; }) ? 1 : 0; };
	CHECK(ways.Run({10, 100}, {120, 100}, ring, m.View(), visit, end));
	CHECK(end == WaySearch::End::kFound && ways.Path().front().x == 99);
	CHECK(ways.Run({10, 100}, {120, 100}, {{120, 100}}, m.View(), visit, end) && end == WaySearch::End::kNotFound);
	const auto inside = [](int x, int y) { return x == 120 && y == 100 ? 1 : 0; };
	CHECK(ways.Run({10, 100}, {120, 100}, {{120, 100}}, m.View(), inside, end));
	CHECK(end == WaySearch::End::kNotFound && ways.Path().front().x == 120 && ways.Path().front().y == 120);
	// On a closed tile between a hole that leads nowhere and the open: by the open, whichever is looked at first.
	m.Box(60, 60, 5, 5, true);
	m.Set(62, 63, false);
	m.Box(60, 62, 2, 1, false);
	ways.Changed();
	CHECK(ways.Run({62, 62}, {120, 100}, {{120, 100}}, m.View(), inside, end));
	CHECK(end == WaySearch::End::kNotFound && ways.Path().front().x == 120 && ways.Path().front().y == 120);
	// A start with nothing open around it.
	m.Box(20, 20, 5, 5, true);
	ways.Changed();
	CHECK(!ways.Run({22, 22}, {120, 100}, {{150, 100}}, m.View(), inside, end));
}

// The first part of a way too long for the game.
void Cut()
{
	std::vector<Tile> way;
	for (int i = 30; i >= 0; i--) way.push_back({i, (std::max)(0, i - 20)});
	const std::vector<Tile> whole = way;
	CHECK(!WayMap::Cut(way, 35) && Same(way, whole));
	CHECK(WayMap::Cut(way, 34) && way.back().x == 0 && way.front().x == 29);
	way = whole;
	CHECK(WayMap::Cut(way, 10) && way.size() == 11 && way.back().x == 0 && way.front().x == 10);
}

double Ms()
{
	LARGE_INTEGER t, f;
	QueryPerformanceCounter(&t);
	QueryPerformanceFrequency(&f);
	return t.QuadPart * 1000.0 / f.QuadPart;
}

// A thousand units across a map as big as the game's biggest, with walled towns: each one's own search, as it was, and these ways.
void Army()
{
	std::mt19937 r(11);
	Map m = Country(r, 2046, 2046, 9000);
	m.Box(0, 0, 2046, 1, true);
	m.Box(0, 2045, 2046, 1, true);
	m.Box(0, 0, 1, 2046, true);
	m.Box(2045, 0, 1, 2046, true);
	WayMap ways;
	WaySearch own;
	for (int distance : {60, 120, 250, 500}) {
		for (int shut = 0; shut < 2; shut++) {
			const Tile c = {900, 1000}, to = {900 + distance, 1000 + distance / 2};
			Map now = m;
			if (shut) {
				now.Box(to.x - 34, to.y - 34, 68, 68, false);
				now.Wall(to.x - 34, to.y - 34, 68, 68);
			}
			ways.Changed();
			double ownMs = 0, waysMs = 0, first = 0;
			int n = 0, gaveUp = 0;
			int64_t tiles = 0;
			for (int u = 0; u < 1000; u++) {
				const int ox = static_cast<int>(r() % 40) - 20, oy = static_cast<int>(r() % 40) - 20;
				const Tile s = {c.x + ox, c.y + oy}, g = {to.x + ox, to.y + oy};
				if (now.At(s.x, s.y) || now.At(g.x, g.y)) continue;
				const auto visit = [&](int x, int y) { return x == g.x && y == g.y ? 1 : 0; };
				const double t0 = Ms();
				const WaySearch::End alone = own.Run(s, g, 2046, 8000, [&](int x, int y) { return now.At(x, y); }, visit, [](int, int) { return 0u; });
				const double t1 = Ms();
				WaySearch::End end;
				const bool left = ways.Run(s, g, {g}, now.View(), visit, end);
				const double t2 = Ms();
				gaveUp += alone == WaySearch::End::kTooFar;
				if (alone != WaySearch::End::kTooFar) CHECK(left ? end == alone : alone == WaySearch::End::kNotFound);
				ownMs += t1 - t0;
				waysMs += t2 - t1;
				if (!n++) first = t2 - t1;
				tiles += own.Taken();
			}
			printf("army: %d units to %d tiles away%s: on their own %.1f ms (%d tiles each, %d gave up), together %.1f ms (the first %.1f)\n", n, distance,
				shut ? ", behind a wall" : "", ownMs, static_cast<int>(tiles / n), gaveUp, waysMs, first);
		}
	}
	printf("army: %u states, %u ways between posts, %llu tiles\n", ways.Total().states, ways.Total().trunks, ways.Total().tiles);
}

// The armies of the other players: a few units, each somewhere, sent to the other end of the biggest map, and sent again as they go.
void Scattered()
{
	std::mt19937 r(5);
	Map m = Country(r, 2046, 2046, 9000);
	Workers workers(7);
	WayMap alone, ways;
	ways.SetShare([&](int parts, const std::function<void(int)> &part) { workers.Run(parts, [&](int i) { part(i); }); });
	double at = Ms();
	alone.Prepare(m.View());
	const double aloneMs = Ms() - at;
	at = Ms();
	ways.Prepare(m.View());
	printf("scattered: the map gone through in %.1f ms by one thread and %.1f ms by eight\n", aloneMs, Ms() - at);
	WaySearch own;
	std::vector<Tile> units;
	while (units.size() < 40) {
		const Tile t = {100 + static_cast<int>(r() % 900), 100 + static_cast<int>(r() % 900)};
		if (!m.At(t.x, t.y)) units.push_back(t);
	}
	Tile goal = {1700, 1800};
	while (m.At(goal.x, goal.y)) goal.x++;
	const auto visit = [&](int x, int y) { return x == goal.x && y == goal.y ? 1 : 0; };
	for (int round = 0; round < 4; round++) {
		double all = 0, worst = 0, longer = 0;
		int n = 0;
		for (Tile &u : units) {
			const double t0 = Ms();
			WaySearch::End end;
			if (!ways.Run(u, goal, {goal}, m.View(), visit, end) || end != WaySearch::End::kFound) continue;
			const double ms = Ms() - t0;
			all += ms;
			worst = (std::max)(worst, ms);
			CHECK(alone.Run(u, goal, {goal}, m.View(), visit, end) && Same(alone.Path(), ways.Path()));
			own.Run({u.x + 1, u.y + 1}, {goal.x + 1, goal.y + 1}, 2048, INT_MAX, [&](int x, int y) { return m.At(x - 1, y - 1); },
				[&](int x, int y) { return visit(x - 1, y - 1); }, [](int, int) { return 0u; });
			longer += static_cast<double>(CostOf(m, ways.Path())) / CostOf(m, [&] {
				std::vector<Tile> p = own.Path();
				for (Tile &t : p) t = {t.x - 1, t.y - 1};
				return p;
			}()) - 1;
			n++;
			u = ways.Path()[ways.Path().size() - 1 - (std::min)(ways.Path().size() - 1, static_cast<size_t>(12))];
		}
		printf("scattered: %d units, %.1f ms, the slowest %.2f ms, %.2f%% longer than the shortest\n", n, all, worst, 100 * longer / (std::max)(n, 1));
	}
}

// An army sent back to its town from afar while the gate opens and shuts: what each change costs, and the same ways as with nothing kept.
void Gates()
{
	std::mt19937 r(23);
	Map m = Country(r, 2046, 2046, 9000);
	const Tile town = {1500, 1300};
	m.Box(town.x - 40, town.y - 40, 80, 80, false);
	m.Wall(town.x - 40, town.y - 40, 80, 80);
	m.Box(town.x - 2, town.y - 40, 6, 2, false);
	Workers workers(7);
	const auto share = [&](int parts, const std::function<void(int)> &part) { workers.Run(parts, [&](int i) { part(i); }); };
	WayMap ways;
	ways.SetShare(share);
	ways.Prepare(m.View());
	std::vector<Tile> units;
	while (units.size() < 800) {
		const Tile t = {600 + static_cast<int>(r() % 60), 700 + static_cast<int>(r() % 60)};
		if (!m.At(t.x, t.y)) units.push_back(t);
	}
	int other = 0;
	for (int round = 0; round < 10; round++) {
		// Every two rounds another gate too, as those of the other players.
		const bool open = round % 2 != 0;
		m.Box(town.x - 2, town.y - 40, 6, 2, !open);
		if (round % 4 == 3) m.Box(100 + 70 * round, 300, 6, 6, true);
		ways.Changed();
		double at = Ms();
		ways.Prepare(m.View());
		const double state = Ms() - at;
		double all = 0, worst = 0;
		for (size_t i = 0; i < units.size(); i++) {
			const Tile u = units[i], goal = {town.x + static_cast<int>(i % 30) - 15, town.y + static_cast<int>(i / 30) - 13};
			const auto visit = [&](int x, int y) { return x == goal.x && y == goal.y ? 1 : 0; };
			WaySearch::End end;
			at = Ms();
			ways.Run(u, goal, {goal}, m.View(), visit, end);
			const double ms = Ms() - at;
			all += ms;
			worst = (std::max)(worst, ms);
			if (i % 100) continue;
			WayMap fresh;
			fresh.SetShare(share);
			WaySearch::End again;
			fresh.Run(u, goal, {goal}, m.View(), visit, again);
			other += end != again || !Same(ways.Path(), fresh.Path());
			CHECK((end == WaySearch::End::kFound) == open);
		}
		printf("gates: %s: the change %.2f ms, 800 ways %.1f ms, the slowest %.2f ms\n", open ? "open" : "shut", state, all, worst);
	}
	CHECK_EQ(other, 0);
}
}

int main()
{
	Ways();
	Goals();
	Cut();
	Army();
	Scattered();
	Gates();
	return test::Summary("waymap");
}
