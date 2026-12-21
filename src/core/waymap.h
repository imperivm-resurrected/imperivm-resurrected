// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/waysearch.h"

// Long ways over the map's tiles, for an army: a thousand units ordered together go to a thousand points beside one another, and on their
// own each would look through the same thousands of tiles.
//
// The map goes in squares of 32 x 32 tiles, with the parts of each that are joined inside it; those that touch across the squares tell at
// once which tiles can be reached. Each part has a post, its tile nearest the middle of the square, and the way between two posts is
// made once: all the units that go from one part to the other follow it, and each searches only how to join it and how to leave it.
//
// Searched tile by tile, a way across a big map goes through most of it. So what going from each post to those of the squares around costs
// is known beforehand; from that, which posts lead to one from everywhere; and only the stretches between every few of them are searched,
// each once for all the ways with it.
//
// What is kept is only to be quick. The way depends on the closed tiles and the two ends and nothing else, so it is the same in every
// computer, whatever each one has kept.
class WayMap {
public:
	typedef WaySearch::Tile Tile;
	// The closed tiles, a bit each, `row` dwords a row; those outside width x height are closed.
	struct Closed {
		const uint32_t *bits = nullptr;
		int row = 0, width = 0, height = 0;
		bool At(int x, int y) const
		{
			return x < 0 || y < 0 || x >= width || y >= height || (bits[static_cast<size_t>(y) * row + (x >> 5)] >> (x & 31) & 1) != 0;
		}
	};
	// 1 when the way ends at that tile.
	typedef std::function<int(int x, int y)> Visit;

	// From `start` (open, or closed with an open tile beside it) to the nearest to it of the goals that it can get to, or else to the tile
	// nearest `middle` (kNotFound). Path() is the way back. False when it cannot leave the start.
	bool Run(Tile start, Tile middle, const std::vector<Tile> &goals, const Closed &closed, const Visit &visit, WaySearch::End &end);
	const std::vector<Tile> &Path() const { return path_; }

	// Leaves of a way back only its first `most` tiles in length, counted from its start and a diagonal step as one and a half. False when
	// it was no longer than that.
	static bool Cut(std::vector<Tile> &back, int most);

	// The closed tiles may be others since the last way; without it they are taken as they were.
	void Changed() { changed_ = true; }
	// Does part(i) for each i below `parts`, in any order and at once if it can; without it, one after another.
	typedef std::function<void(int parts, const std::function<void(int i)> &part)> Share;
	void SetShare(Share share) { share_ = std::move(share); }
	void Forget();
	// What is known of a map before the first way over it, which is most of the work.
	void Prepare(const Closed &closed) { StateOf(closed); }

	// How much was made, for the log: states of the map, the ways between posts, their stretches and the tiles they took.
	struct Made {
		unsigned states = 0, trunks = 0, stretches = 0;
		uint64_t tiles = 0;
	};
	const Made &Total() const { return made_; }

private:
	static const int kSquare = 32;
	static const size_t kMostStates = 8, kMostTrunks = 128, kMostFields = 48, kMostStretches = 1024;

	// The tiles of a square joined inside it.
	struct Part {
		uint32_t rows[kSquare];
		// Its tiles at the left and right edges, by row.
		uint32_t left, right;
		// Its post, from the corner of the square.
		int postX, postY;
	};

	// What going from the post of a part of a square to that of one of the squares to its right, below, or across from it costs.
	struct Link {
		uint16_t from, to;
		uint32_t cost;
		int square;
	};
	struct Step {
		int to;
		uint32_t cost;
	};
	// From the parts known so far, the next one towards `to`; -1 at it and where there is no way. The nearest to it are known first, and
	// the rest when a way from farther is asked for.
	struct Field {
		typedef std::pair<uint32_t, int> Open;
		int to = 0;
		std::vector<int> next;
		std::vector<uint32_t> cost;
		std::vector<uint8_t> known;
		std::priority_queue<Open, std::vector<Open>, std::greater<Open>> open;
		uint64_t used = 0;
	};

	// The way from a post to another, both ends with it.
	struct Trunk {
		int from = 0, to = 0;
		std::vector<Tile> way;
		uint64_t used = 0;
	};

	struct State {
		std::vector<uint32_t> bits;
		int row = 0, width = 0, height = 0, cols = 0, lines = 0;
		// Those without a change are the same in several states.
		std::vector<std::shared_ptr<const std::vector<Part>>> squares;
		// Of each square, its first part in `group`; and of each part, the one that stands for all it is joined to.
		std::vector<int> first, group;
		std::vector<std::unique_ptr<Trunk>> trunks;
		// Of each square, those it has; and of each part, its steps, from stepsAt to the next one's.
		std::vector<std::shared_ptr<const std::vector<Link>>> links;
		std::vector<int> stepsAt, squareOf;
		std::vector<Step> steps;
		std::vector<std::unique_ptr<Field>> fields;
		// By its two ends.
		std::unordered_map<uint64_t, std::vector<Tile>> stretches;
		uint64_t used = 0;

		Closed View() const { return {bits.data(), row, width, height}; }
	};

	State &StateOf(const Closed &closed);
	static void Split(State &s, int square);
	static void Join(State &s);
	static int PartAt(const State &s, Tile t);
	static int GroupAt(const State &s, Tile t);
	static Tile NearestOf(const State &s, int group, Tile to);
	static int IndexAt(const State &s, Tile t);
	static Tile PostOf(const State &s, int part);
	static std::vector<Link> LinksOf(const State &s, int square, WaySearch &search);
	void MakeLinks(State &s, const std::vector<int> &squares);
	static void MakeSteps(State &s);
	const Field &FieldTo(State &s, int part, int from);
	const std::vector<Tile> &StretchOf(State &s, const int *posts, size_t count);
	const std::vector<Tile> &TrunkOf(State &s, int from, int to);
	// The way between two tiles joined, in place of search_'s last one. False when it ended at a tile that `visit` takes before `to`.
	// With `within`, only through the squares that it has.
	bool Go(const Closed &map, Tile from, Tile to, const Visit *visit, const std::vector<uint8_t> *within = nullptr);

	std::vector<std::unique_ptr<State>> states_;
	Share share_;
	std::vector<Tile> path_;
	WaySearch search_;
	std::vector<uint8_t> within_;
	Made made_;
	uint64_t now_ = 0;
	bool changed_ = true;
};
