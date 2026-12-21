// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>

// The way over the map's tiles, in place of the game's search (core/tilesearch.h). The game's only steps up, down and sideways while it
// estimates in a straight line, so for a diagonal way it opens every tile between the two ends; this one steps diagonally too and goes
// straight for the goal. A diagonal step needs one of the two tiles beside it open, as the game asks when it straightens a way. Whole
// numbers only: the same way in every computer. For a long one, core/waymap.h.
class WaySearch {
public:
	struct Tile {
		int x = 0, y = 0;
	};
	// kTooFar: it took as many tiles as it may.
	enum class End { kFound, kNotFound, kTooFar, kOutside };

	static const int kMostSide = 4096;
	static const uint32_t kStraight = 5, kDiagonal = 7;
	// Down, left, up, right; then the diagonals, each between the steps d - 4 and d - 3.
	static constexpr int kDx[8] = {0, -1, 0, 1, -1, -1, 1, 1}, kDy[8] = {1, 0, -1, 0, 1, -1, -1, 1};
	static constexpr uint32_t Cost(int step) { return step < 4 ? kStraight : kDiagonal; }

	// The least that going (dx, dy) away costs.
	static uint32_t Least(int dx, int dy)
	{
		const uint32_t x = std::abs(dx), y = std::abs(dy);
		return x > y ? x * kStraight + y * (kDiagonal - kStraight) : y * kStraight + x * (kDiagonal - kStraight);
	}

	// As TileSearch::Run: `blocked(x, y)` says whether a tile is closed; `visit(x, y)`, for each tile taken, 1 when the search ends there,
	// -1 when it ends for nothing, else 0. Path() is then the way back from the tile found, or from the one nearest the goal. kOutside: it
	// would leave the map, and there is no path. `bound(x, y)`: what the goal is known to cost from there at least; between two tiles it
	// may not differ by more than going from one to the other costs.
	template <class Blocked, class Visit, class Bound>
	End Run(Tile start, Tile goal, int side, int most, Blocked &&blocked, Visit &&visit, Bound &&bound)
	{
		path_.clear();
		taken_ = 0;
		if (!Begin(side) || !Inside(start)) return End::kOutside;
		goal_ = goal;
		const auto estimate = [&](int x, int y) { return (std::max)(Least(x - goal.x, y - goal.y), static_cast<uint32_t>(bound(x, y))); };
		NodeAt(start.x, start.y) = {search_ | kNoParent, 0};
		uint32_t f = estimate(start.x, start.y);
		Tile best = start, found;
		End result = End::kNotFound;
		int64_t bestAway = Away(start);
		Put(start.x, start.y, f);
		for (;;) {
			// No step lowers the cost, nor raises it by kRing: the next bucket with something is the cheapest.
			uint32_t empty = 0;
			while (empty < kRing && buckets_[f % kRing].empty()) {
				f++;
				empty++;
			}
			if (empty == kRing) break;
			std::vector<Waiting> &bucket = buckets_[f % kRing];
			const Waiting w = bucket.back();
			bucket.pop_back();
			const Tile t = {w.x, w.y};
			Node &node = NodeAt(t.x, t.y);
			// Taken already, by this way or by a cheaper one.
			if (node.g & kTaken) continue;
			if (taken_ == most) {
				result = End::kTooFar;
				break;
			}
			taken_++;
			const uint32_t g = node.g;
			node.g = g | kTaken;
			const int end = visit(t.x, t.y);
			if (end > 0) {
				found = t;
				result = End::kFound;
			}
			if (end != 0) break;
			const int64_t away = Away(t);
			if (away < bestAway) {
				best = t;
				bestAway = away;
			}
			if (t.x <= 0 || t.y <= 0 || t.x >= side_ - 1 || t.y >= side_ - 1) return End::kOutside;
			bool open[8];
			for (int d = 0; d < 4; d++) open[d] = !blocked(t.x + kDx[d], t.y + kDy[d]);
			for (int d = 4; d < 8; d++) open[d] = (open[d - 4] || open[(d - 3) & 3]) && !blocked(t.x + kDx[d], t.y + kDy[d]);
			for (int d = 0; d < 8; d++) {
				if (!open[d]) continue;
				const int x = t.x + kDx[d], y = t.y + kDy[d];
				Node &n = NodeAt(x, y);
				const uint32_t to = g + Cost(d);
				if ((n.mark & ~kStepMask) == search_ && (n.g & ~kTaken) <= to) continue;
				n = {search_ | static_cast<uint32_t>(d), to};
				Put(x, y, to + estimate(x, y));
			}
		}
		Back(result == End::kFound ? found : best);
		return result;
	}
	const std::vector<Tile> &Path() const { return path_; }
	// The tiles the last search took.
	int Taken() const { return taken_; }

private:
	static const uint32_t kTaken = 0x80000000u, kRing = 16;
	// A node's low bits say the step it was reached with; the rest, the search it belongs to.
	static const uint32_t kStepMask = 15, kNoParent = 15, kSearchStep = 16;
	static const int kPageBits = 6, kPageSide = 1 << kPageBits;

	struct Node {
		uint32_t mark, g;
	};
	struct Waiting {
		uint16_t x, y;
	};

	bool Inside(Tile t) const { return t.x >= 0 && t.y >= 0 && t.x < side_ && t.y < side_; }
	int64_t Away(Tile t) const
	{
		const int64_t dx = t.x - goal_.x, dy = t.y - goal_.y;
		return dx * dx + dy * dy;
	}

	// In squares of tiles, each made when a search first gets there: a whole map would be millions, and its rows far apart in memory.
	Node &NodeAt(int x, int y)
	{
		std::unique_ptr<Node[]> &page = pages_[static_cast<size_t>(y >> kPageBits) * across_ + (x >> kPageBits)];
		if (!page) page.reset(new Node[kPageSide * kPageSide]());
		return page[((y & (kPageSide - 1)) << kPageBits) + (x & (kPageSide - 1))];
	}

	bool Begin(int side)
	{
		if (side <= 0 || side > kMostSide) return false;
		for (std::vector<Waiting> &b : buckets_) b.clear();
		search_ += kSearchStep;
		if (side != side_ || search_ == 0) {
			side_ = side;
			across_ = (side + kPageSide - 1) >> kPageBits;
			search_ = kSearchStep;
			pages_.clear();
			pages_.resize(static_cast<size_t>(across_) * across_);
		}
		return true;
	}

	void Put(int x, int y, uint32_t f) { buckets_[f % kRing].push_back({static_cast<uint16_t>(x), static_cast<uint16_t>(y)}); }

	void Back(Tile t)
	{
		for (;;) {
			path_.push_back(t);
			const uint32_t step = NodeAt(t.x, t.y).mark & kStepMask;
			if (step == kNoParent) return;
			t = {t.x - kDx[step], t.y - kDy[step]};
		}
	}

	std::vector<std::unique_ptr<Node[]>> pages_;
	std::vector<Waiting> buckets_[kRing];
	std::vector<Tile> path_;
	Tile goal_;
	int side_ = 0, across_ = 0, taken_ = 0;
	uint32_t search_ = 0;
};
