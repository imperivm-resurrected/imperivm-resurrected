// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "core/tilesearch.h"

namespace {
typedef TileSearch::Tile Tile;

// CTileAStar::Search 0041b140 as it is compiled: nodes compared through their pointers, so with the costs they have at that moment.
struct Game {
	struct Node {
		int x, y;
		uint32_t h, g;
		Node *parent;
	};
	std::vector<Node> nodes;
	std::vector<Node *> heap;
	std::vector<Tile> path;

	static uint32_t Cost(const Node *n) { return n->h + n->g; }

	void PushHeap(int hole, int top, Node *value)
	{
		int parent = (hole - 1) / 2;
		while (top < hole && Cost(heap[parent]) > Cost(value)) {
			heap[hole] = heap[parent];
			hole = parent;
			parent = (hole - 1) / 2;
		}
		heap[hole] = value;
	}
	void Push(Node *n)
	{
		heap.push_back(n);
		const int last = static_cast<int>(heap.size()) - 1;
		if (last > 0) PushHeap(last, 0, heap[last]);
	}
	Node *Pop()
	{
		if (heap.empty()) return nullptr;
		Node *top = heap[0];
		if (heap.size() > 1) {
			const int bottom = static_cast<int>(heap.size()) - 1;
			Node *value = heap[bottom];
			heap[bottom] = top;
			int hole = 0, child = 2;
			while (child < bottom) {
				if (Cost(heap[child]) > Cost(heap[child - 1])) child--;
				heap[hole] = heap[child];
				hole = child;
				child = 2 * child + 2;
			}
			if (child == bottom) {
				heap[hole] = heap[bottom - 1];
				hole = bottom - 1;
			}
			PushHeap(hole, 0, value);
		}
		heap.pop_back();
		return top;
	}

	template <class B, class V> bool Run(Tile start, Tile goal, int side, B &&blocked, V &&visit)
	{
		nodes.assign(static_cast<size_t>(side) * side, Node{0, 0, 0, 0xffffffffu, nullptr});
		heap.clear();
		path.clear();
		const auto at = [&](int x, int y) { return &nodes[static_cast<size_t>(y) * side + x]; };
		Node *s = at(start.x, start.y);
		*s = {start.x, start.y, TileSearch::Estimate(start.x - goal.x, start.y - goal.y), 0, nullptr};
		Push(s);
		Node *best = s, *n = nullptr;
		uint32_t bestH = s->h;
		int left = 8000;
		for (;;) {
			n = Pop();
			if (!n) break;
			if (left-- == 0) {
				n = nullptr;
				break;
			}
			const int end = visit(n->x, n->y);
			if (end > 0) break;
			if (end < 0) {
				n = nullptr;
				break;
			}
			const int nx[4] = {n->x, n->x - 1, n->x, n->x + 1}, ny[4] = {n->y + 1, n->y, n->y - 1, n->y};
			for (int i = 0; i < 4; i++) {
				if (blocked(nx[i], ny[i])) continue;
				Node *o = at(nx[i], ny[i]);
				const uint32_t g = n->g + 0x20000;
				if (g > o->g || (o->g == g && ((nx[i] ^ ny[i]) & 1) == 0)) continue;
				const bool open = o->h != 0 && o->h != 0xffffffffu;
				o->x = nx[i];
				o->y = ny[i];
				o->g = g;
				o->parent = n;
				if (open) continue;
				o->h = TileSearch::Estimate(nx[i] - goal.x, ny[i] - goal.y);
				Push(o);
			}
			if (n->h < bestH) {
				best = n;
				bestH = n->h;
			}
			n->h = 0xffffffffu;
		}
		for (Node *p = n ? n : best; p; p = p->parent) path.push_back({p->x, p->y});
		return n != nullptr;
	}
};

struct Case {
	int side = 0;
	std::vector<uint8_t> closed;
	Tile start, goal;
	int radius = 0;
	bool unreachable = false;
};

Case Make(std::mt19937 &r, int side)
{
	Case c;
	c.side = side;
	c.closed.assign(static_cast<size_t>(side) * side, 0);
	const int style = r() % 4;
	for (int y = 0; y < side; y++)
		for (int x = 0; x < side; x++) {
			uint8_t &at = c.closed[static_cast<size_t>(y) * side + x];
			if (!x || !y || x == side - 1 || y == side - 1) at = 1;
			else if (style == 1) at = r() % 100 < 28;
			else if (style == 2) at = y % 9 == 4 && r() % 40 != 0;
		}
	if (style == 3) {
		for (int i = 0; i < side / 2; i++) {
			const int x0 = r() % side, y0 = r() % side, w = 1 + r() % 14, h = 1 + r() % 14;
			for (int y = y0; y < y0 + h && y < side; y++)
				for (int x = x0; x < x0 + w && x < side; x++) c.closed[static_cast<size_t>(y) * side + x] = 1;
		}
	}
	const auto inside = [&] { return Tile{1 + static_cast<int>(r() % (side - 2)), 1 + static_cast<int>(r() % (side - 2))}; };
	c.start = inside();
	c.goal = inside();
	// As the game has it: a ring of goals around the point, which the search crosses, or none it can reach.
	c.radius = r() % 5;
	c.unreachable = r() % 5 == 0;
	return c;
}
}

int main()
{
	std::mt19937 r(20261218);
	TileSearch search;
	Game game;
	int differ = 0, found = 0, longest = 0;
	const int cases = 3000;
	for (int i = 0; i < cases; i++) {
		const Case c = Make(r, i % 10 == 0 ? 256 : 24 + r() % 90);
		const auto blocked = [&](int x, int y) { return c.closed[static_cast<size_t>(y) * c.side + x] != 0; };
		const auto visit = [&](int x, int y) {
			const int dx = x - c.goal.x, dy = y - c.goal.y;
			return !c.unreachable && dx * dx + dy * dy <= c.radius * c.radius && (c.radius < 2 || dx * dx + dy * dy >= (c.radius - 1) * (c.radius - 1)) ? 1 : 0;
		};
		const bool theirs = game.Run(c.start, c.goal, c.side, blocked, visit);
		const TileSearch::End ours = search.Run(c.start, c.goal, c.side, blocked, visit);
		bool same = (ours == TileSearch::End::kFound) == theirs && ours != TileSearch::End::kOutside && search.Path().size() == game.path.size();
		for (size_t k = 0; same && k < game.path.size(); k++) same = search.Path()[k].x == game.path[k].x && search.Path()[k].y == game.path[k].y;
		differ += !same;
		found += theirs;
		longest = (std::max)(longest, static_cast<int>(game.path.size()));
	}
	CHECK_EQ(differ, 0);
	CHECK(found > cases / 3 && found < cases);
	CHECK(longest > 100);

	// Without a closed border the search leaves the map and says so.
	CHECK(search.Run({1, 1}, {500, 500}, 8, [](int, int) { return false; }, [](int, int) { return 0; }) == TileSearch::End::kOutside);
	CHECK(search.Path().empty());
	// No goals at all.
	CHECK(search.Run({4, 4}, {6, 6}, 16, [](int, int) { return false; }, [](int, int) { return -1; }) == TileSearch::End::kNotFound);
	CHECK(search.Path().size() == 1);
	// The estimate, against the double's.
	int rounded = 0;
	for (int dx = 0; dx < 2000; dx += 7)
		for (int dy = 0; dy < 2000; dy += 11) {
			const double exact = std::sqrt(static_cast<double>(dx * dx + dy * dy)) * 131072.0;
			rounded += TileSearch::Estimate(dx, dy) != static_cast<uint32_t>(exact);
		}
	CHECK_EQ(rounded, 0);
	return test::Summary("tilesearch");
}
