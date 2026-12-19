// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/waymap.h"

#include <intrin.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <functional>
#include <queue>
#include <utility>

namespace {
// How many tiles from each of its ends the way between two posts is joined and left.
const size_t kBeside = 40;
// How many posts a stretch goes over.
const size_t kStretch = 4;
const int kEveryTile = INT_MAX;

int64_t Away(WaySearch::Tile a, WaySearch::Tile b)
{
	const int64_t dx = a.x - b.x, dy = a.y - b.y;
	return dx * dx + dy * dy;
}

// The set bit of a row (not empty) nearest to column x, the left one of two as near.
int NearestBit(uint32_t row, int x)
{
	unsigned long below = 0, above = 0;
	const int at = std::clamp(x, 0, 31);
	const bool hasBelow = _BitScanReverse(&below, row & (~0u >> (31 - at))) != 0, hasAbove = _BitScanForward(&above, row & (~0u << at)) != 0;
	if (!hasBelow) return static_cast<int>(above);
	if (!hasAbove) return static_cast<int>(below);
	return x - static_cast<int>(below) <= static_cast<int>(above) - x ? static_cast<int>(below) : static_cast<int>(above);
}
}

bool WayMap::Cut(std::vector<Tile> &back, int most)
{
	int halves = 0;
	for (size_t i = back.size(); i-- > 1;) {
		halves += back[i].x != back[i - 1].x && back[i].y != back[i - 1].y ? 3 : 2;
		if (halves <= 2 * most) continue;
		back.erase(back.begin(), back.begin() + i);
		return true;
	}
	return false;
}

void WayMap::Forget()
{
	states_.clear();
	path_ = std::vector<Tile>();
	search_ = WaySearch();
}

void WayMap::Split(State &s, int square)
{
	const int cx = square % s.cols, cy = square / s.cols;
	uint32_t open[kSquare];
	for (int y = 0; y < kSquare; y++) {
		const int at = cy * kSquare + y, over = s.width - cx * kSquare;
		open[y] = at < s.height ? ~s.bits[static_cast<size_t>(at) * s.row + cx] : 0;
		if (over < kSquare) open[y] &= (1u << over) - 1;
	}
	std::vector<Part> parts;
	for (int y = 0; y < kSquare; y++) {
		while (open[y]) {
			Part p = {};
			p.rows[y] = open[y] & (~open[y] + 1);
			// Down and up over its rows until nothing more is joined.
			for (bool grew = true; grew;) {
				grew = false;
				const auto grow = [&](int r) {
					const uint32_t beside = (r > 0 ? p.rows[r - 1] : 0) | (r < kSquare - 1 ? p.rows[r + 1] : 0);
					uint32_t now = p.rows[r] | (beside & open[r]);
					for (uint32_t before = 0; before != now;) {
						before = now;
						now |= (now << 1 | now >> 1) & open[r];
					}
					grew = grew || now != p.rows[r];
					p.rows[r] = now;
				};
				for (int r = 0; r < kSquare; r++) grow(r);
				for (int r = kSquare - 1; r >= 0; r--) grow(r);
			}
			for (int r = 0; r < kSquare; r++) {
				open[r] &= ~p.rows[r];
				p.left |= (p.rows[r] & 1) << r;
				p.right |= (p.rows[r] >> 31) << r;
			}
			int64_t bestAway = INT64_MAX;
			for (int r = 0; r < kSquare; r++) {
				if (!p.rows[r]) continue;
				const Tile at = {NearestBit(p.rows[r], kSquare / 2), r};
				const int64_t away = Away(at, {kSquare / 2, kSquare / 2});
				if (away >= bestAway) continue;
				p.postX = at.x;
				p.postY = at.y;
				bestAway = away;
			}
			parts.push_back(p);
		}
	}
	s.squares[square] = std::make_shared<const std::vector<Part>>(std::move(parts));
}

// Which parts are joined across the squares. Two tiles beside one another across an edge join theirs; a diagonal step always has one of
// the tiles beside it open, so it joins nothing else.
void WayMap::Join(State &s)
{
	s.first.assign(s.squares.size() + 1, 0);
	for (size_t i = 0; i < s.squares.size(); i++) s.first[i + 1] = s.first[i] + static_cast<int>(s.squares[i]->size());
	s.group.resize(s.first.back());
	for (size_t i = 0; i < s.group.size(); i++) s.group[i] = static_cast<int>(i);
	const auto root = [&](int i) {
		while (s.group[i] != i) i = s.group[i] = s.group[s.group[i]];
		return i;
	};
	const auto join = [&](int a, int b) {
		a = root(a);
		b = root(b);
		s.group[(std::max)(a, b)] = (std::min)(a, b);
	};
	for (int i = 0; i < static_cast<int>(s.squares.size()); i++) {
		const std::vector<Part> &here = *s.squares[i];
		const int right = (i + 1) % s.cols ? i + 1 : -1, down = i + s.cols < static_cast<int>(s.squares.size()) ? i + s.cols : -1;
		for (size_t a = 0; a < here.size(); a++) {
			if (right >= 0)
				for (size_t b = 0; b < s.squares[right]->size(); b++)
					if (here[a].right & (*s.squares[right])[b].left) join(s.first[i] + static_cast<int>(a), s.first[right] + static_cast<int>(b));
			if (down >= 0)
				for (size_t b = 0; b < s.squares[down]->size(); b++)
					if (here[a].rows[kSquare - 1] & (*s.squares[down])[b].rows[0]) join(s.first[i] + static_cast<int>(a), s.first[down] + static_cast<int>(b));
		}
	}
	for (size_t i = 0; i < s.group.size(); i++) s.group[i] = root(static_cast<int>(i));
}

// What is known of the map as it is now: its gates shut and open, and some ways are searched with gates taken as the other thing, so a
// few states are kept.
WayMap::State &WayMap::StateOf(const Closed &closed)
{
	const size_t dwords = static_cast<size_t>(closed.row) * closed.height;
	now_++;
	State *latest = nullptr;
	for (const std::unique_ptr<State> &s : states_) {
		if (s->row != closed.row || s->width != closed.width || s->height != closed.height) continue;
		if (!latest || s->used > latest->used) latest = s.get();
	}
	if (latest && (!changed_ || !memcmp(latest->bits.data(), closed.bits, dwords * sizeof(uint32_t)))) {
		changed_ = false;
		latest->used = now_;
		return *latest;
	}
	changed_ = false;
	for (const std::unique_ptr<State> &s : states_) {
		if (s.get() == latest || s->row != closed.row || s->width != closed.width || s->height != closed.height) continue;
		if (memcmp(s->bits.data(), closed.bits, dwords * sizeof(uint32_t))) continue;
		s->used = now_;
		return *s;
	}
	std::unique_ptr<State> made(new State);
	State &s = *made;
	made_.states++;
	s.row = closed.row;
	s.width = closed.width;
	s.height = closed.height;
	s.cols = (closed.width + kSquare - 1) / kSquare;
	s.lines = (closed.height + kSquare - 1) / kSquare;
	s.bits.assign(closed.bits, closed.bits + dwords);
	s.used = now_;
	std::vector<int> unlinked;
	if (latest) {
		// Only the squares with another tile; their links, and those that go through them.
		s.squares = latest->squares;
		s.links = latest->links;
		std::vector<uint8_t> changed(s.squares.size(), 0);
		for (int y = 0; y < s.height; y++) {
			const uint32_t *a = &s.bits[static_cast<size_t>(y) * s.row], *b = &latest->bits[static_cast<size_t>(y) * s.row];
			if (!memcmp(a, b, s.row * sizeof(uint32_t))) continue;
			for (int c = 0; c < s.cols; c++)
				if (a[c] != b[c]) changed[static_cast<size_t>(y / kSquare) * s.cols + c] = 1;
		}
		for (size_t i = 0; i < changed.size(); i++)
			if (changed[i]) Split(s, static_cast<int>(i));
		for (int i = 0; i < static_cast<int>(changed.size()); i++) {
			const int x = i % s.cols, y = i / s.cols;
			bool with = false;
			for (int cy = y; cy <= (std::min)(y + 1, s.lines - 1); cy++)
				for (int cx = (std::max)(x - 1, 0); cx <= (std::min)(x + 1, s.cols - 1); cx++) with = with || changed[static_cast<size_t>(cy) * s.cols + cx];
			if (with) unlinked.push_back(i);
		}
	}
	else {
		s.squares.resize(static_cast<size_t>(s.cols) * s.lines);
		s.links.resize(s.squares.size());
		for (size_t i = 0; i < s.squares.size(); i++) {
			Split(s, static_cast<int>(i));
			unlinked.push_back(static_cast<int>(i));
		}
	}
	Join(s);
	MakeLinks(s, unlinked);
	MakeSteps(s);
	if (states_.size() >= kMostStates) {
		states_.erase(std::min_element(states_.begin(), states_.end(),
			[](const std::unique_ptr<State> &a, const std::unique_ptr<State> &b) { return a->used < b->used; }));
	}
	states_.push_back(std::move(made));
	return *states_.back();
}

// Its part among those of its square, or -1 for a closed tile.
int WayMap::PartAt(const State &s, Tile t)
{
	if (t.x < 0 || t.y < 0 || t.x >= s.width || t.y >= s.height) return -1;
	const std::vector<Part> &parts = *s.squares[static_cast<size_t>(t.y / kSquare) * s.cols + t.x / kSquare];
	for (size_t i = 0; i < parts.size(); i++)
		if (parts[i].rows[t.y % kSquare] >> (t.x % kSquare) & 1) return static_cast<int>(i);
	return -1;
}

int WayMap::GroupAt(const State &s, Tile t)
{
	const int part = PartAt(s, t);
	return part < 0 ? -1 : s.group[s.first[static_cast<size_t>(t.y / kSquare) * s.cols + t.x / kSquare] + part];
}

// The tile of a group nearest to `to`; of those as near, the first one met.
WayMap::Tile WayMap::NearestOf(const State &s, int group, Tile to)
{
	const int cx = std::clamp(to.x, 0, s.width - 1) / kSquare, cy = std::clamp(to.y, 0, s.height - 1) / kSquare;
	Tile best = to;
	int64_t bestAway = INT64_MAX;
	const int most = (std::max)(s.cols, s.lines);
	for (int ring = 0; ring <= most; ring++) {
		// The squares of a ring are at least this far.
		const int64_t least = ring > 1 ? static_cast<int64_t>(ring - 1) * kSquare : 0;
		if (least * least > bestAway) break;
		for (int y = cy - ring; y <= cy + ring; y++) {
			if (y < 0 || y >= s.lines) continue;
			const int step = y == cy - ring || y == cy + ring ? 1 : 2 * ring;
			for (int x = cx - ring; x <= cx + ring; x += (std::max)(step, 1)) {
				if (x < 0 || x >= s.cols) continue;
				const size_t square = static_cast<size_t>(y) * s.cols + x;
				const std::vector<Part> &parts = *s.squares[square];
				for (size_t i = 0; i < parts.size(); i++) {
					if (s.group[s.first[square] + i] != group) continue;
					for (int r = 0; r < kSquare; r++) {
						if (!parts[i].rows[r]) continue;
						const Tile t = {x * kSquare + NearestBit(parts[i].rows[r], to.x - x * kSquare), y * kSquare + r};
						const int64_t away = Away(t, to);
						if (away >= bestAway) continue;
						best = t;
						bestAway = away;
					}
				}
			}
		}
	}
	return best;
}

int WayMap::IndexAt(const State &s, Tile t)
{
	return s.first[static_cast<size_t>(t.y / kSquare) * s.cols + t.x / kSquare] + PartAt(s, t);
}

WayMap::Tile WayMap::PostOf(const State &s, int part)
{
	const int square = s.squareOf[part];
	const Part &p = (*s.squares[square])[part - s.first[square]];
	return {square % s.cols * kSquare + p.postX, square / s.cols * kSquare + p.postY};
}

// Each is searched within the squares it is between, so it depends on them alone.
std::vector<WayMap::Link> WayMap::LinksOf(const State &s, int square, WaySearch &search)
{
	std::vector<Link> links;
	const int cx = square % s.cols, cy = square / s.cols;
	const std::vector<Part> &here = *s.squares[square];
	const auto partsAt = [&](int x, int y) { return x >= 0 && x < s.cols && y < s.lines ? s.squares[static_cast<size_t>(y) * s.cols + x].get() : nullptr; };
	const std::vector<Part> *right = partsAt(cx + 1, cy), *below = partsAt(cx, cy + 1), *left = partsAt(cx - 1, cy);
	const auto across = [](const Part &a, const Part &b) { return (a.right & b.left) != 0; };
	const auto down = [](const Part &a, const Part &b) { return (a.rows[kSquare - 1] & b.rows[0]) != 0; };
	const Closed map = s.View();
	for (int d = 0; d < 4; d++) {
		const int x = cx + (d == 1 ? 0 : d == 3 ? -1 : 1), y = cy + (d == 0 ? 0 : 1);
		const std::vector<Part> *there = partsAt(x, y);
		if (!there) continue;
		// The squares it may go through: both, or the four around the corner.
		const int leftEdge = (std::min)(cx, x) * kSquare, topEdge = cy * kSquare, width = (1 + (x != cx)) * kSquare, height = (1 + (y != cy)) * kSquare;
		for (size_t a = 0; a < here.size(); a++) {
			for (size_t b = 0; b < there->size(); b++) {
				const Part &from = here[a], &to = (*there)[b];
				bool joined = d == 0 ? across(from, to) : d == 1 && down(from, to);
				const std::vector<Part> *beside = d == 3 ? left : right;
				for (size_t i = 0; d >= 2 && !joined && i < beside->size(); i++)
					joined = down((*beside)[i], to) && (d == 2 ? across(from, (*beside)[i]) : across((*beside)[i], from));
				for (size_t i = 0; d >= 2 && !joined && i < below->size(); i++)
					joined = down(from, (*below)[i]) && (d == 2 ? across((*below)[i], to) : across(to, (*below)[i]));
				if (!joined) continue;
				const Tile start = {cx * kSquare + from.postX - leftEdge + 1, cy * kSquare + from.postY - topEdge + 1};
				const Tile goal = {x * kSquare + to.postX - leftEdge + 1, y * kSquare + to.postY - topEdge + 1};
				search.Run(start, goal, 2 * kSquare + 2, kEveryTile,
					[&](int tx, int ty) { return tx < 1 || ty < 1 || tx > width || ty > height || map.At(tx - 1 + leftEdge, ty - 1 + topEdge); },
					[&](int tx, int ty) { return tx == goal.x && ty == goal.y ? 1 : 0; }, [](int, int) { return 0u; });
				const std::vector<Tile> &way = search.Path();
				uint32_t cost = 0;
				for (size_t i = 1; i < way.size(); i++) cost += way[i].x != way[i - 1].x && way[i].y != way[i - 1].y ? WaySearch::kDiagonal : WaySearch::kStraight;
				links.push_back({static_cast<uint16_t>(a), static_cast<uint16_t>(b), cost, y * s.cols + x});
			}
		}
	}
	return links;
}

void WayMap::MakeLinks(State &s, const std::vector<int> &squares)
{
	// Some at a time, each of them with its own search.
	const int kAtOnce = 64, parts = (static_cast<int>(squares.size()) + kAtOnce - 1) / kAtOnce;
	const std::function<void(int)> part = [&](int i) {
		WaySearch search;
		const size_t last = (std::min)(squares.size(), static_cast<size_t>(i + 1) * kAtOnce);
		for (size_t at = static_cast<size_t>(i) * kAtOnce; at < last; at++) s.links[squares[at]] = std::make_shared<const std::vector<Link>>(LinksOf(s, squares[at], search));
	};
	if (share_ && parts > 1) {
		share_(parts, part);
		return;
	}
	for (int i = 0; i < parts; i++) part(i);
}

void WayMap::MakeSteps(State &s)
{
	s.squareOf.resize(s.group.size());
	s.stepsAt.assign(s.group.size() + 1, 0);
	for (size_t i = 0; i < s.squares.size(); i++) {
		for (int p = s.first[i]; p < s.first[i + 1]; p++) s.squareOf[p] = static_cast<int>(i);
		for (const Link &l : *s.links[i]) {
			s.stepsAt[s.first[i] + l.from + 1]++;
			s.stepsAt[s.first[l.square] + l.to + 1]++;
		}
	}
	for (size_t i = 1; i < s.stepsAt.size(); i++) s.stepsAt[i] += s.stepsAt[i - 1];
	s.steps.resize(s.stepsAt.back());
	std::vector<int> at(s.stepsAt.begin(), s.stepsAt.end() - 1);
	for (size_t i = 0; i < s.squares.size(); i++) {
		for (const Link &l : *s.links[i]) {
			const int from = s.first[i] + l.from, to = s.first[l.square] + l.to;
			s.steps[at[from]++] = {to, l.cost};
			s.steps[at[to]++] = {from, l.cost};
		}
	}
}

const WayMap::Field &WayMap::FieldTo(State &s, int part, int from)
{
	const auto at = std::find_if(s.fields.begin(), s.fields.end(), [&](const std::unique_ptr<Field> &f) { return f->to == part; });
	Field *field = at == s.fields.end() ? nullptr : at->get();
	if (!field) {
		if (s.fields.size() >= kMostFields) {
			s.fields.erase(std::min_element(s.fields.begin(), s.fields.end(),
				[](const std::unique_ptr<Field> &a, const std::unique_ptr<Field> &b) { return a->used < b->used; }));
		}
		s.fields.push_back(std::make_unique<Field>());
		field = s.fields.back().get();
		field->to = part;
		field->next.assign(s.group.size(), -1);
		field->cost.assign(s.group.size(), UINT32_MAX);
		field->known.assign(s.group.size(), 0);
		field->cost[part] = 0;
		field->open.push({0, part});
	}
	field->used = now_;
	// The cheapest first and, of those as cheap, the first part: the same field everywhere, however far it has got.
	while (!field->known[from] && !field->open.empty()) {
		const Field::Open now = field->open.top();
		field->open.pop();
		if (field->known[now.second]) continue;
		field->known[now.second] = 1;
		for (int i = s.stepsAt[now.second]; i < s.stepsAt[now.second + 1]; i++) {
			const Step &step = s.steps[i];
			if (now.first + step.cost >= field->cost[step.to]) continue;
			field->cost[step.to] = now.first + step.cost;
			field->next[step.to] = now.second;
			field->open.push({field->cost[step.to], step.to});
		}
	}
	return *field;
}

// The way from the post of the first part to that of the last, both ends with it, through the squares around those of the parts: searched
// anywhere, one that winds would take all there is about it.
const std::vector<WayMap::Tile> &WayMap::StretchOf(State &s, const int *posts, size_t count)
{
	const int from = posts[0], to = posts[count - 1];
	const uint64_t key = static_cast<uint64_t>(from) << 32 | static_cast<uint32_t>(to);
	const auto known = s.stretches.find(key);
	if (known != s.stretches.end()) return known->second;
	if (s.stretches.size() >= kMostStretches) s.stretches.clear();
	within_.assign(s.squares.size(), 0);
	for (size_t i = 0; i < count; i++) {
		const int x = s.squareOf[posts[i]] % s.cols, y = s.squareOf[posts[i]] / s.cols;
		for (int cy = (std::max)(y - 1, 0); cy <= (std::min)(y + 1, s.lines - 1); cy++)
			for (int cx = (std::max)(x - 1, 0); cx <= (std::min)(x + 1, s.cols - 1); cx++) within_[static_cast<size_t>(cy) * s.cols + cx] = 1;
	}
	Go(s.View(), PostOf(s, from), PostOf(s, to), nullptr, &within_);
	made_.stretches++;
	made_.tiles += search_.Taken();
	std::vector<Tile> &way = s.stretches[key];
	way.assign(search_.Path().rbegin(), search_.Path().rend());
	for (Tile &t : way) t = {t.x - 1, t.y - 1};
	return way;
}

const std::vector<WayMap::Tile> &WayMap::TrunkOf(State &s, int from, int to)
{
	for (const std::unique_ptr<Trunk> &t : s.trunks) {
		if (t->from != from || t->to != to) continue;
		t->used = now_;
		return t->way;
	}
	if (s.trunks.size() >= kMostTrunks) {
		s.trunks.erase(std::min_element(s.trunks.begin(), s.trunks.end(),
			[](const std::unique_ptr<Trunk> &a, const std::unique_ptr<Trunk> &b) { return a->used < b->used; }));
	}
	std::unique_ptr<Trunk> made(new Trunk);
	made->from = from;
	made->to = to;
	made->used = now_;
	made_.trunks++;
	const Field &field = FieldTo(s, to, from);
	std::vector<int> posts;
	for (int p = from; p >= 0; p = field.next[p]) posts.push_back(p);
	// Counted from its end, so the ways to one place that come together share the rest of their stretches.
	made->way.push_back(PostOf(s, from));
	for (size_t at = 0; at + 1 < posts.size();) {
		const size_t left = posts.size() - 1 - at, step = left % kStretch ? left % kStretch : kStretch;
		const std::vector<Tile> &way = StretchOf(s, &posts[at], step + 1);
		made->way.insert(made->way.end(), way.begin() + 1, way.end());
		at += step;
	}
	s.trunks.push_back(std::move(made));
	return s.trunks.back()->way;
}

bool WayMap::Go(const Closed &map, Tile from, Tile to, const Visit *visit, const std::vector<uint8_t> *within)
{
	bool there = true;
	const int cols = (map.width + kSquare - 1) / kSquare;
	// With a closed tile all around, which that search needs.
	search_.Run({from.x + 1, from.y + 1}, {to.x + 1, to.y + 1}, (std::max)(map.width, map.height) + 2, kEveryTile,
		[&](int x, int y) {
			return map.At(x - 1, y - 1) || (within && !(*within)[static_cast<size_t>((y - 1) / kSquare) * cols + (x - 1) / kSquare]);
		},
		[&](int x, int y) {
			if (x - 1 == to.x && y - 1 == to.y) return 1;
			if (!visit || (*visit)(x - 1, y - 1) <= 0) return 0;
			there = false;
			return 1;
		},
		[](int, int) { return 0u; });
	return there;
}

bool WayMap::Run(Tile start, Tile middle, const std::vector<Tile> &goals, const Closed &closed, const Visit &visit, WaySearch::End &end)
{
	path_.clear();
	State &s = StateOf(closed);
	const Closed map = s.View();
	Tile from = start;
	int group = GroupAt(s, start);
	Tile to;
	bool found = false;
	const auto pick = [&] {
		int64_t away = INT64_MAX;
		for (const Tile &g : goals) {
			if (Away(g, start) >= away || GroupAt(s, g) != group) continue;
			to = g;
			away = Away(g, start);
			found = true;
		}
	};
	if (group >= 0) {
		pick();
	}
	else {
		// Standing on a closed tile: by the first of those beside it that leads to a goal; without one, by that which comes nearest to it.
		int any = -1;
		int64_t anyAway = INT64_MAX;
		Tile by, nearest;
		for (int d = 0; d < 8 && !found; d++) {
			const Tile t = {start.x + WaySearch::kDx[d], start.y + WaySearch::kDy[d]};
			if (d >= 4 && map.At(start.x + WaySearch::kDx[d], start.y) && map.At(start.x, start.y + WaySearch::kDy[d])) continue;
			group = GroupAt(s, t);
			if (group < 0) continue;
			pick();
			if (found) {
				by = t;
				break;
			}
			const Tile end = NearestOf(s, group, middle);
			if (Away(end, middle) >= anyAway) continue;
			any = group;
			anyAway = Away(end, middle);
			nearest = end;
			by = t;
		}
		if (!found && any < 0) return false;
		if (!found) {
			group = any;
			to = nearest;
		}
		from = by;
	}
	end = found ? WaySearch::End::kFound : WaySearch::End::kNotFound;
	if (!found && from.x == start.x && from.y == start.y) to = NearestOf(s, group, middle);

	std::vector<Tile> &way = path_;
	if (from.x != start.x || from.y != start.y) way.push_back(start);
	// Adds the last way searched, whose tiles are one further (Go), without its first tile if it is the last there is.
	const auto add = [&](bool skip) {
		for (auto it = search_.Path().rbegin() + (skip ? 1 : 0); it != search_.Path().rend(); ++it) way.push_back({it->x - 1, it->y - 1});
	};
	const std::vector<Tile> &trunk = TrunkOf(s, IndexAt(s, from), IndexAt(s, to));
	bool on = true;
	if (trunk.size() < 3 * kBeside) {
		Go(map, from, to, &visit);
		add(false);
	}
	else {
		const size_t join = kBeside, leave = trunk.size() - 1 - kBeside;
		on = Go(map, from, trunk[join], &visit);
		add(false);
		for (size_t i = join + 1; on && i <= leave; i++) {
			way.push_back(trunk[i]);
			on = visit(trunk[i].x, trunk[i].y) <= 0;
		}
		if (on) {
			Go(map, trunk[leave], to, &visit);
			add(true);
		}
	}
	std::reverse(way.begin(), way.end());
	return true;
}
