// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/mapshape.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <thread>

namespace {

const int kSide = kMapShapeSide;
const size_t kCells = static_cast<size_t>(kSide) * kSide;

size_t CellAt(int x, int y)
{
	return static_cast<size_t>(y) * kSide + x;
}

// Where a colour's bits are in a pixel, and the largest value they hold.
struct Channel {
	uint32_t mask = 0;
	int shift = 0;
	explicit Channel(uint32_t m) : mask(m)
	{
		while (m && !(m & 1)) {
			m >>= 1;
			shift++;
		}
	}
	uint32_t Of(uint32_t pixel) const
	{
		const uint64_t top = mask >> shift;
		return top ? static_cast<uint32_t>(((pixel & mask) >> shift) * uint64_t{255} / top) : 0;
	}
};

uint8_t KindOf(uint32_t rgb, const MapShapeCodes &codes)
{
	int best = INT_MAX;
	uint8_t kind = kShapeLand;
	for (const auto &code : codes) {
		const int r = static_cast<int>(rgb >> 16 & 255) - static_cast<int>(code.first >> 16 & 255);
		const int g = static_cast<int>(rgb >> 8 & 255) - static_cast<int>(code.first >> 8 & 255);
		const int b = static_cast<int>(rgb & 255) - static_cast<int>(code.first & 255);
		const int d = r * r + g * g + b * b;
		if (d >= best) continue;
		best = d;
		const std::string &m = code.second;
		kind = m == "sea" ? kShapeSea : m == "mountain" ? kShapeMountain : m == "land" ? kShapeLand : kShapeSettlement;
	}
	return kind;
}

using Field = std::vector<float>;

// The mean of the square of `radius` around each cell; past the edge, the edge's own.
void Blur(Field &f, int radius)
{
	Field line(kSide);
	for (int pass = 0; pass < 2; pass++) {
		const size_t step = pass ? kSide : 1, next = pass ? 1 : kSide;
		for (int i = 0; i < kSide; i++) {
			float *const row = f.data() + i * next;
			for (int k = 0; k < kSide; k++) line[k] = row[k * step];
			float sum = 0;
			for (int k = -radius; k <= radius; k++) sum += line[std::max(0, std::min(kSide - 1, k))];
			for (int k = 0; k < kSide; k++) {
				row[k * step] = sum / (2 * radius + 1);
				sum += line[std::min(kSide - 1, k + radius + 1)] - line[std::max(0, k - radius)];
			}
		}
	}
}

float Sample(const Field &f, float x, float y)
{
	x = std::max(0.0f, std::min(kSide - 1.001f, x));
	y = std::max(0.0f, std::min(kSide - 1.001f, y));
	const int ix = static_cast<int>(x), iy = static_cast<int>(y);
	const float fx = x - ix, fy = y - iy;
	const float *const p = f.data() + CellAt(ix, iy);
	return (p[0] * (1 - fx) + p[1] * fx) * (1 - fy) + (p[kSide] * (1 - fx) + p[kSide + 1] * fx) * fy;
}

float Spot(int x, int y, uint32_t seed)
{
	uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2246822519u;
	h = (h ^ h >> 13) * 1274126177u;
	return static_cast<float>((h ^ h >> 16) & 0xffff) / 65535.0f;
}

float Step(float from, float to, float v)
{
	const float t = std::max(0.0f, std::min(1.0f, (v - from) / (to - from)));
	return t * t * (3 - 2 * t);
}

// Smooth noise from 0 to 1, `octaves` of it on top of each other, the largest `size` cells wide.
float Noise(float x, float y, float size, int octaves, uint32_t seed)
{
	float sum = 0, total = 0, weight = 1;
	for (int o = 0; o < octaves; o++, weight *= 0.5f, size *= 0.5f) {
		const float px = x / size, py = y / size;
		const int ix = static_cast<int>(std::floor(px)), iy = static_cast<int>(std::floor(py));
		const float fx = Step(0, 1, px - ix), fy = Step(0, 1, py - iy);
		const float up = Spot(ix, iy, seed + o) * (1 - fx) + Spot(ix + 1, iy, seed + o) * fx;
		const float down = Spot(ix, iy + 1, seed + o) * (1 - fx) + Spot(ix + 1, iy + 1, seed + o) * fx;
		sum += (up * (1 - fy) + down * fy) * weight;
		total += weight;
	}
	return sum / total;
}

struct Rgb {
	float r, g, b;
};

Rgb Of(uint32_t c)
{
	return {static_cast<float>(c >> 16 & 255), static_cast<float>(c >> 8 & 255), static_cast<float>(c & 255)};
}

Rgb Mix(const Rgb &a, const Rgb &b, float t)
{
	return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

struct Patch {
	std::vector<int> cells;
	float x = 0, y = 0;
	bool settlement = false;
};

// The patches of cells that pass `in`, each with its middle.
template <class In> std::vector<Patch> Patches(const MapShape &shape, In in)
{
	std::vector<Patch> out;
	std::vector<char> seen(kCells, 0);
	for (size_t from = 0; from < kCells; from++) {
		if (seen[from] || !in(shape.kind[from])) continue;
		Patch p;
		p.cells.push_back(static_cast<int>(from));
		seen[from] = 1;
		double x = 0, y = 0;
		for (size_t i = 0; i < p.cells.size(); i++) {
			const int at = p.cells[i], cx = at % kSide, cy = at / kSide;
			x += cx;
			y += cy;
			if (shape.kind[at] == kShapeSettlement) p.settlement = true;
			for (int dy = -1; dy <= 1; dy++) {
				for (int dx = -1; dx <= 1; dx++) {
					const int nx = cx + dx, ny = cy + dy;
					if (nx < 0 || ny < 0 || nx >= kSide || ny >= kSide) continue;
					const size_t n = CellAt(nx, ny);
					if (seen[n] || !in(shape.kind[n])) continue;
					seen[n] = 1;
					p.cells.push_back(static_cast<int>(n));
				}
			}
		}
		p.x = static_cast<float>(x / p.cells.size());
		p.y = static_cast<float>(y / p.cells.size());
		out.push_back(std::move(p));
	}
	return out;
}

Field LandOf(const MapShape &shape)
{
	Field land(kCells);
	for (size_t i = 0; i < kCells; i++) land[i] = shape.kind[i] == kShapeSea ? 0.0f : 1.0f;
	// An island of a few cells is where a settlement goes, and the game makes room for it there: at its own size it would not be seen.
	for (const Patch &p : Patches(shape, [](uint8_t k) { return k != kShapeSea; })) {
		if (p.cells.size() >= 300) continue;
		const float r = p.settlement ? 25.0f : 8.0f;
		for (int y = std::max(0, static_cast<int>(p.y - r)); y <= std::min(kSide - 1, static_cast<int>(p.y + r)); y++) {
			for (int x = std::max(0, static_cast<int>(p.x - r)); x <= std::min(kSide - 1, static_cast<int>(p.x + r)); x++) {
				if ((x - p.x) * (x - p.x) + (y - p.y) * (y - p.y) <= r * r) land[CellAt(x, y)] = 1;
			}
		}
	}
	return land;
}

// The mountains, from 0 to 1. The game links each point to the nearest one left, within 32 cells, and raises a ridge along each link.
Field HeightOf(const MapShape &shape)
{
	const float reach = 32, width = 22;
	Field height(kCells, 0.0f);
	const std::vector<Patch> points = Patches(shape, [](uint8_t k) { return k == kShapeMountain; });
	std::vector<char> used(points.size(), 0);
	for (size_t first = 0; first < points.size(); first++) {
		size_t at = first;
		while (!used[at]) {
			used[at] = 1;
			size_t next = at;
			float best = reach * reach;
			for (size_t i = 0; i < points.size(); i++) {
				const float dx = points[i].x - points[at].x, dy = points[i].y - points[at].y, d = dx * dx + dy * dy;
				if (used[i] || d >= best) continue;
				best = d;
				next = i;
			}
			if (next == at) break;
			const Patch &a = points[at], &b = points[next];
			const float vx = b.x - a.x, vy = b.y - a.y, len = std::max(1.0f, vx * vx + vy * vy);
			const int x0 = std::max(0, static_cast<int>(std::min(a.x, b.x) - width)), x1 = std::min(kSide - 1, static_cast<int>(std::max(a.x, b.x) + width));
			const int y0 = std::max(0, static_cast<int>(std::min(a.y, b.y) - width)), y1 = std::min(kSide - 1, static_cast<int>(std::max(a.y, b.y) + width));
			for (int y = y0; y <= y1; y++) {
				for (int x = x0; x <= x1; x++) {
					const float t = std::max(0.0f, std::min(1.0f, ((x - a.x) * vx + (y - a.y) * vy) / len));
					const float dx = x - (a.x + vx * t), dy = y - (a.y + vy * t);
					float &h = height[CellAt(x, y)];
					h = std::max(h, 1 - std::sqrt(dx * dx + dy * dy) / width);
				}
			}
			at = next;
		}
	}
	return height;
}

// Peaks and gullies instead of the round hills of plain noise.
float Crests(float x, float y, float size, int octaves, uint32_t seed)
{
	float sum = 0, total = 0, weight = 1;
	for (int o = 0; o < octaves; o++, weight *= 0.52f, size *= 0.5f) {
		const float n = 1 - std::fabs(2 * Noise(x, y, size, 1, seed + o) - 1);
		sum += n * n * weight;
		total += weight;
	}
	return sum / total;
}

struct Tree {
	float x = 0, y = 0, r = 0, tint = 0;
};

const float kTreeCell = 6.2f;
const int kTreeCells = static_cast<int>(kSide / kTreeCell) + 2;

struct Land {
	// `open` is how far from the coast a cell is, up to 28 of them, and `foot` how close to a mountain.
	Field land, open, height, foot;
	std::vector<Tree> trees;

	explicit Land(const MapShape &shape) : land(LandOf(shape)), height(HeightOf(shape))
	{
		open = land;
		Blur(land, 3);
		Blur(land, 3);
		Blur(open, 14);
		Blur(open, 14);
		foot = height;
		Blur(foot, 20);
		// The woods, tree by tree: one at most in each cell of a grid, anywhere in it.
		trees.resize(static_cast<size_t>(kTreeCells) * kTreeCells);
		for (int cy = 0; cy < kTreeCells; cy++) {
			for (int cx = 0; cx < kTreeCells; cx++) {
				Tree t;
				t.x = (cx + 0.15f + 0.7f * Spot(cx, cy, 71)) * kTreeCell;
				t.y = (cy + 0.15f + 0.7f * Spot(cx, cy, 72)) * kTreeCell;
				const float wood = Noise(t.x, t.y, 64, 4, 29), chance = wood > 0.56f ? 0.97f : wood > 0.52f ? 0.35f : 0.03f;
				if (Spot(cx, cy, 73) > chance || Coast(t.x, t.y) < 0.9f || Rock(t.x, t.y) > 0.12f) continue;
				t.r = 2.7f + 1.7f * Spot(cx, cy, 74);
				t.tint = Spot(cx, cy, 75);
				trees[static_cast<size_t>(cy) * kTreeCells + cx] = t;
			}
		}
	}

	// From 0, the open sea, to 1, inland; the coast is at a half. The coasts wander, as the generator makes them.
	float Coast(float x, float y, float *offshore = nullptr) const
	{
		const float far = Sample(open, x, y);
		if (offshore) *offshore = far;
		if (far <= 0.002f || far >= 0.998f) return far < 0.5f ? 0.0f : 1.0f;
		const float wx = x + (Noise(x, y, 48, 5, 1) - 0.5f) * 26, wy = y + (Noise(x, y, 48, 5, 9) - 0.5f) * 26;
		if (offshore) *offshore = Sample(open, wx, wy);
		return Sample(land, wx, wy);
	}

	// The height of the mountains. A ridge is a line of peaks, not a wall: it wanders, and its foot is uneven.
	float Rock(float x, float y) const
	{
		if (Sample(foot, x, y) <= 0) return 0;
		const float h = Sample(height, x + (Noise(x, y, 30, 3, 51) - 0.5f) * 34, y + (Noise(x, y, 30, 3, 57) - 0.5f) * 34);
		return h <= 0 ? 0 : h * (1.6f * Crests(x, y, 24, 5, 40) - 0.12f);
	}

	// The crown of the tree that covers a point, lit from the top left; false without one.
	bool Crown(float x, float y, Rgb &c) const
	{
		const int cx = static_cast<int>(x / kTreeCell), cy = static_cast<int>(y / kTreeCell);
		const Tree *over = nullptr;
		for (int gy = std::max(0, cy - 1); gy <= std::min(kTreeCells - 1, cy + 1); gy++) {
			for (int gx = std::max(0, cx - 1); gx <= std::min(kTreeCells - 1, cx + 1); gx++) {
				const Tree &t = trees[static_cast<size_t>(gy) * kTreeCells + gx];
				const float dx = x - t.x, dy = y - t.y;
				if (t.r > 0 && dx * dx + dy * dy < t.r * t.r && (!over || t.y > over->y)) over = &t;
			}
		}
		if (!over) return false;
		const float dx = (x - over->x) / over->r, dy = (y - over->y) / over->r;
		const float lit = 0.62f - 0.5f * (dx + dy) - 0.25f * (dx * dx + dy * dy) + 0.35f * (Noise(x, y, 1.7f, 1, 77) - 0.5f);
		const Rgb leaf = Mix(Of(0x44601f), Of(0x6a7a2c), over->tint);
		const float k = std::max(0.28f, std::min(1.25f, lit + 0.3f));
		c = {leaf.r * k, leaf.g * k, leaf.b * k};
		return true;
	}

	Rgb At(float x, float y) const
	{
		float offshore = 0;
		const float l = Coast(x, y, &offshore);
		if (l < 0.5f) {
			const float swell = Noise(x, y * 1.8f, 11, 3, 61) - 0.5f;
			const float depth = Step(0.44f, 0.03f, offshore + swell * 0.05f);
			Rgb c = Mix(Of(0x5b8a78), Of(0x0f4c4a), depth);
			c = Mix(c, Of(0x0b3b3f), depth * Step(0.35f, 0.75f, Noise(x, y, 120, 3, 67)));
			const float light = 1 + swell * 0.16f;
			c = {c.r * light, c.g * light, c.b * light};
			// The surf along the beach.
			return Mix(c, Of(0xb9cdb8), 0.55f * Step(0.4f, 0.49f, l));
		}
		Rgb crown = {0, 0, 0};
		if (l > 0.8f && Crown(x, y, crown)) return crown;
		// The colours of each ground in the game's own minimap.
		const float fine = Noise(x, y, 5, 3, 31);
		Rgb c = Mix(Of(0x4c5a1e), Of(0x66752f), Step(0.25f, 0.75f, 0.6f * Noise(x, y, 60, 4, 17) + 0.4f * fine));
		c = Mix(c, Of(0x86764a), 0.8f * Step(0.55f, 0.68f, 0.85f * Noise(x, y, 80, 4, 23) + 0.15f * fine));
		c = Mix(Of(0xc4ab72), c, Step(0.6f, 0.86f, l + (fine - 0.5f) * 0.16f));
		// Low hills all over, lit from the top left like everything else.
		float light = 0.86f + 0.28f * fine + 1.5f * (Noise(x + 2, y + 2, 38, 2, 83) - Noise(x - 2, y - 2, 38, 2, 83));
		Rgb unused = {0, 0, 0};
		if (Crown(x - 1.8f, y - 1.8f, unused)) light *= 0.62f;
		const float h = Rock(x, y);
		if (h > 0.1f) {
			const float slope = Rock(x + 1.1f, y + 1.1f) - Rock(x - 1.1f, y - 1.1f);
			const float lit = std::max(0.34f, std::min(1.6f, 0.98f + slope * 2.1f));
			Rgb rock = Mix(Of(0x5f5540), Of(0x8d8069), Step(0.2f, 0.65f, h));
			rock = Mix(rock, Of(0xb5ab98), Step(0.62f, 0.9f, h));
			c = Mix(c, {rock.r * lit, rock.g * lit, rock.b * lit}, Step(0.1f, 0.24f, h));
			light += (1 - light) * Step(0.1f, 0.24f, h);
		}
		else if (Rock(x - 3.5f, y - 3.5f) > 0.2f) light *= 0.72f;
		return {c.r * light, c.g * light, c.b * light};
	}
};

uint32_t Byte(float v)
{
	return static_cast<uint32_t>(std::max(0.0f, std::min(255.0f, v + 0.5f)));
}

}

bool MapShapeRead(const unsigned char *data, size_t size, const MapShapeCodes &codes, MapShape &out)
{
	const auto u16 = [&](size_t at) { return at + 2 <= size ? static_cast<uint32_t>(data[at] | data[at + 1] << 8) : 0u; };
	const auto u32 = [&](size_t at) { return u16(at) | u16(at + 2) << 16; };
	if (!data || size < 54 || data[0] != 'B' || data[1] != 'M') return false;
	const uint32_t from = u32(10), header = u32(14), bits = u16(28), packing = u32(30);
	const int32_t w = static_cast<int32_t>(u32(18)), tall = static_cast<int32_t>(u32(22));
	const bool masks = packing == 3 && (bits == 16 || bits == 32);
	if (w <= 0 || w > 4096 || tall == 0 || tall > 4096 || tall < -4096 || header > 4096 || (packing != 0 && !masks)) return false;
	if (bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
	const int h = std::abs(tall);
	const size_t stride = (static_cast<size_t>(w) * bits + 31) / 32 * 4;
	if (from > size || stride * h > size - from) return false;
	// The masks follow the first 40 bytes of the header, inside it or after it.
	const Channel r(masks ? u32(54) : bits == 16 ? 0x7c00 : 0xff0000), g(masks ? u32(58) : bits == 16 ? 0x3e0 : 0xff00), b(masks ? u32(62) : bits == 16 ? 0x1f : 0xff);
	out.kind.assign(kCells, kShapeLand);
	uint32_t last = 0xffffffff;
	uint8_t lastKind = kShapeLand;
	for (int y = 0; y < kSide; y++) {
		const int sy = y * h / kSide;
		const size_t row = from + stride * (tall < 0 ? sy : h - 1 - sy);
		for (int x = 0; x < kSide; x++) {
			const size_t at = row + static_cast<size_t>(x * w / kSide) * (bits / 8);
			const uint32_t pixel = bits == 8 ? u32(14 + header + 4 * size_t{data[at]}) : bits == 16 ? u16(at) : u16(at) | static_cast<uint32_t>(data[at + 2]) << 16 | (bits == 32 ? static_cast<uint32_t>(data[at + 3]) << 24 : 0);
			const uint32_t rgb = r.Of(pixel) << 16 | g.Of(pixel) << 8 | b.Of(pixel);
			if (rgb != last) lastKind = KindOf(last = rgb, codes);
			out.kind[CellAt(x, y)] = lastKind;
		}
	}
	return true;
}

std::vector<uint32_t> MapShapeDraw(const MapShape &shape, int px)
{
	std::vector<uint32_t> out;
	if (px <= 0 || px > 1024 || shape.kind.size() != kCells) return out;
	const Land land(shape);
	out.resize(static_cast<size_t>(px) * px);
	const int n = px >= 700 ? 1 : px >= 200 ? 2 : 3;
	const float cell = static_cast<float>(kSide) / px;
	const auto rows = [&](int first, int step) {
		for (int y = first; y < px; y += step) {
			for (int x = 0; x < px; x++) {
				Rgb sum = {0, 0, 0};
				for (int s = 0; s < n * n; s++) {
					const Rgb c = land.At((x + (s % n + 0.5f) / n) * cell, (y + (s / n + 0.5f) / n) * cell);
					sum = {sum.r + c.r, sum.g + c.g, sum.b + c.b};
				}
				const float k = 1.0f / (n * n);
				out[static_cast<size_t>(y) * px + x] = 0xff000000u | Byte(sum.r * k) << 16 | Byte(sum.g * k) << 8 | Byte(sum.b * k);
			}
		}
	};
	const int hands = px < 64 ? 1 : std::max(1, std::min(4, static_cast<int>(std::thread::hardware_concurrency()) / 2));
	std::vector<std::thread> others;
	for (int i = 1; i < hands; i++) others.emplace_back(rows, i, hands);
	rows(0, hands);
	for (std::thread &t : others) t.join();
	return out;
}
