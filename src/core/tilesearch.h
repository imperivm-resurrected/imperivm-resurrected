// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// The game's search of a path over the map's tiles (CTileAStar::Search 0041b140): A* with four neighbours, a step of 0x20000 and the
// straight distance to the goal as the estimate. Which path comes out among those as short depends on how its heap orders equals and on
// when a tile is given another parent, so both are followed to the letter; what changes is the memory: the cost of each tile waiting goes
// with it in the heap, and the tiles of the last search need no cleaning.
class TileSearch {
public:
	struct Tile {
		int x = 0, y = 0;
	};
	enum class End { kFound, kNotFound, kOutside };

	static const int kMost = 8000;
	static const uint32_t kStep = 0x20000;

	// The estimate, as the game's FPU rounds it.
	static uint32_t Estimate(int dx, int dy)
	{
		const int squared = dx * dx + dy * dy;
		const float step = 131072.0f;
		unsigned long long whole = 0;
		__asm {
			fild squared
			fsqrt
			fmul step
			fisttp whole
		}
		return static_cast<uint32_t>(whole);
	}

	// From `start` towards `goal` over `side` x `side` tiles. `blocked(x, y)` says whether a tile is closed; `visit(x, y)`, for each tile
	// taken, 1 when the search ends there, -1 when it ends for nothing, else 0. Path() is then the way back from the tile found, or from the
	// one nearest the goal. kOutside: it would leave the map, where the game reads other memory; there is no path.
	template <class Blocked, class Visit> End Run(Tile start, Tile goal, int side, Blocked &&blocked, Visit &&visit)
	{
		path_.clear();
		heap_.clear();
		goal_ = goal;
		if (!Begin(side) || !Inside(start)) return End::kOutside;
		const uint32_t first = At(start);
		nodes_[first].g = 0;
		nodes_[first].h = Estimate(start.x - goal.x, start.y - goal.y);
		nodes_[first].parent = kNone;
		Push(first);
		uint32_t best = first, bestH = nodes_[first].h, node = kNone;
		for (int left = kMost;;) {
			node = Pop();
			if (node == kNone) break;
			if (left-- == 0) {
				node = kNone;
				break;
			}
			const Tile t = TileOf(node);
			const int end = visit(t.x, t.y);
			if (end > 0) break;
			if (end < 0) {
				node = kNone;
				break;
			}
			const Tile next[4] = {{t.x, t.y + 1}, {t.x - 1, t.y}, {t.x, t.y - 1}, {t.x + 1, t.y}};
			for (const Tile &n : next) {
				if (!Inside(n)) return End::kOutside;
				if (!blocked(n.x, n.y)) Reach(n, node);
			}
			const uint32_t h = nodes_[node].h;
			if (h < bestH) {
				best = node;
				bestH = h;
			}
			nodes_[node].h = kClosed;
			// Only the goal's own tile may wait twice: its estimate, 0, reads as a tile not waiting yet.
			if (h == 0) Recost(node);
		}
		const bool found = node != kNone;
		for (uint32_t n = found ? node : best; n != kNone; n = nodes_[n].parent) path_.push_back(TileOf(n));
		return found ? End::kFound : End::kNotFound;
	}
	const std::vector<Tile> &Path() const { return path_; }

private:
	static const uint32_t kNone = 0xffffffffu, kClosed = 0xffffffffu;
	static const int kSectorTiles = 64;
	struct Node {
		uint32_t h, g, parent;
	};
	struct Waiting {
		uint32_t cost, node;
	};

	bool Inside(Tile t) const { return t.x >= 0 && t.y >= 0 && t.x < side_ && t.y < side_; }

	bool Begin(int side)
	{
		if (side <= 0 || side > 0x4000) return false;
		const int across = (side + 7) / 8;
		if (side != side_ || ++search_ == 0) {
			side_ = side;
			across_ = across;
			search_ = 1;
			sectors_.assign(static_cast<size_t>(across) * across, Sector{0, 0});
		}
		used_ = 0;
		return true;
	}

	uint32_t At(Tile t)
	{
		Sector &s = sectors_[static_cast<size_t>(t.y >> 3) * across_ + (t.x >> 3)];
		if (s.search != search_) {
			s.search = search_;
			s.slot = used_++;
			if (nodes_.size() < static_cast<size_t>(used_) * kSectorTiles) {
				nodes_.resize(static_cast<size_t>(used_) * kSectorTiles);
				corners_.resize(used_);
			}
			corners_[s.slot] = {t.x & ~7, t.y & ~7};
			Node *n = &nodes_[static_cast<size_t>(s.slot) * kSectorTiles];
			for (int i = 0; i < kSectorTiles; i++) n[i] = {0, 0xffffffffu, kNone};
		}
		return s.slot * kSectorTiles + ((t.y & 7) << 3) + (t.x & 7);
	}

	Tile TileOf(uint32_t node) const
	{
		const Tile &c = corners_[node / kSectorTiles];
		return {c.x + static_cast<int>(node & 7), c.y + static_cast<int>(node >> 3 & 7)};
	}

	void Reach(Tile t, uint32_t from)
	{
		const uint32_t at = At(t), g = nodes_[from].g + kStep;
		Node &n = nodes_[at];
		if (n.g < g || (n.g == g && ((t.x ^ t.y) & 1) == 0)) return;
		const bool met = n.g != 0xffffffffu, waiting = n.h != 0 && n.h != kClosed, cheaper = n.g != g;
		n.g = g;
		n.parent = from;
		if (waiting) {
			if (cheaper) Recost(at);
			return;
		}
		n.h = Estimate(t.x - goal_.x, t.y - goal_.y);
		if (met && n.h == 0) Recost(at);
		Push(at);
	}

	uint32_t CostOf(uint32_t node) const { return nodes_[node].h + nodes_[node].g; }

	// The cost of a tile changed while it waits: the heap compares it with the new one from here on, without moving it, as the game's does.
	void Recost(uint32_t node)
	{
		for (Waiting &w : heap_)
			if (w.node == node) w.cost = CostOf(node);
	}

	void Push(uint32_t node)
	{
		heap_.push_back({CostOf(node), node});
		Rise(static_cast<int>(heap_.size()) - 1, heap_.back());
	}

	void Rise(int hole, Waiting value)
	{
		for (int parent = (hole - 1) / 2; hole > 0 && heap_[parent].cost > value.cost; parent = (hole - 1) / 2) {
			heap_[hole] = heap_[parent];
			hole = parent;
		}
		heap_[hole] = value;
	}

	uint32_t Pop()
	{
		if (heap_.empty()) return kNone;
		const uint32_t top = heap_[0].node;
		const int bottom = static_cast<int>(heap_.size()) - 1;
		if (bottom > 0) {
			const Waiting value = heap_[bottom];
			int hole = 0, child = 2;
			for (; child < bottom; child = 2 * child + 2) {
				if (heap_[child].cost > heap_[child - 1].cost) child--;
				heap_[hole] = heap_[child];
				hole = child;
			}
			if (child == bottom) {
				heap_[hole] = heap_[bottom - 1];
				hole = bottom - 1;
			}
			Rise(hole, value);
		}
		heap_.pop_back();
		return top;
	}

	struct Sector {
		uint32_t search, slot;
	};
	std::vector<Sector> sectors_;
	std::vector<Node> nodes_;
	std::vector<Tile> corners_;
	std::vector<Waiting> heap_;
	std::vector<Tile> path_;
	Tile goal_;
	int side_ = 0, across_ = 0;
	uint32_t search_ = 0, used_ = 0;
};
