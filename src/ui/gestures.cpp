// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/gestures.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>

#include "core/emojitext.h"
#include "core/log.h"
#include "core/rlesprite.h"
#include "core/winpath.h"
#include "mods/pak.h"
#include "ui/emoji.h"

namespace {
struct Gesture {
	// In Units.pak, without the ending.
	const char *file;
	// The column of the sheet: which way the unit looks.
	int direction;
	// How many frames of the animation are used (0: all), and the one shown when it is still.
	int frames, rest;
	// How many frames it waits on the last one before it starts again.
	int hold;
	// How wide its box is for a height of 100.
	int wide;
};

// A message keeps a gesture by its place here: new ones go at the end.
const Gesture kGestures[] = {
	{"EPriest\\heal", 1, 0, 9, 0, 75},
	{"RHastatus\\taunt", 1, 0, 6, 0, 80},
	{"BWVillager\\talk", 1, 0, 5, 0, 60},
	{"OldManA\\siting", 1, 0, 19, 0, 110},
	{"RVillager\\RVillager_hammer", 1, 0, 4, 0, 70},
	{"Larax\\Larax_walk", 2, 0, 4, 0, 145},
	{"RGladiator\\RGladiator_taunt", 1, 0, 5, 0, 85},
	{"Caesar\\Caesar_taunt", 1, 0, 7, 0, 90},
	{"CWarElephant\\taunt", 2, 0, 7, 0, 150},
	{"Hen\\hen_flight", 1, 0, 4, 0, 90},
	{"GDruid\\GDruid_teach", 1, 0, 8, 0, 80},
	{"RVillager\\RVillager_death", 1, 14, 11, 14, 130},
};
const int kCount = static_cast<int>(std::size(kGestures));
const int kFrameMs = 75;
// The small units are not blown up past this.
const float kMostScale = 2.2f;

struct Sprite {
	SpriteSheet sheet;
	std::vector<SpriteCell> cells;
	std::vector<SpritePixels> frames;
	// The box that holds every frame.
	int x = 0, y = 0, w = 0, h = 0;
};

std::mutex g_lock;
Sprite g_sprites[std::size(kGestures)];
std::atomic<bool> g_asked{false};

// Only the thread that paints the screens uses it.
struct Look {
	uint32_t player = 0xc4161c;
	int elapsed = 0;
} g_look;

struct File {
	FILE *f = nullptr;
	explicit File(const std::string &path) { if (fopen_s(&f, path.c_str(), "rb") != 0) f = nullptr; }
	~File() { if (f) fclose(f); }
	File(const File &) = delete;
	File &operator=(const File &) = delete;
	bool Read(uint32_t offset, uint32_t size, std::vector<uint8_t> &out)
	{
		if (!f || size > 16u * 1024 * 1024) return false;
		out.resize(size);
		return _fseeki64(f, offset, SEEK_SET) == 0 && fread(out.data(), 1, size, f) == size;
	}
};

bool Load(const Gesture &g, const PakEntry &entry, File &pak, File &pixels, Sprite &out)
{
	std::vector<uint8_t> file, block;
	if (!pak.Read(entry.offset, entry.size, file) || !ParseSpriteSheet(file.data(), file.size(), out.sheet)) return false;
	if (g.direction >= out.sheet.cols) return false;
	const int frames = g.frames ? std::min(g.frames, out.sheet.rows) : out.sheet.rows;
	int right = 0, bottom = 0;
	for (int i = 0; i < frames; i++) {
		const SpriteCell &c = out.sheet.cells[static_cast<size_t>(i) * out.sheet.cols + g.direction];
		if (c.Empty()) continue;
		SpritePixels px;
		const uint8_t *data = file.data() + c.offset;
		if (c.outside) {
			if (!pixels.Read(c.offset, c.size, block)) return false;
			data = block.data();
		}
		if (!DecodeSprite(c, data, c.size, px)) return false;
		const bool first = out.frames.empty();
		out.x = first ? c.x : std::min(out.x, c.x);
		out.y = first ? c.y : std::min(out.y, c.y);
		right = first ? c.x + c.w : std::max(right, c.x + c.w);
		bottom = first ? c.y + c.h : std::max(bottom, c.y + c.h);
		out.cells.push_back(c);
		out.frames.push_back(std::move(px));
	}
	out.w = right - out.x;
	out.h = bottom - out.y;
	return !out.frames.empty();
}

// Reads the files itself, off the threads of the game and the screens: the game's own file system is not for other threads.
void LoadAll()
{
	const std::string dir = winpath::GameDir();
	std::vector<PakEntry> entries;
	if (!ReadPakIndex(dir + "\\Packs\\Units.pak", entries)) {
		LogW("ui", "gestures: Units.pak cannot be read, so they are not shown");
		return;
	}
	File pak(dir + "\\Packs\\Units.pak"), pixels(dir + "\\rle.mmp");
	int loaded = 0;
	for (int i = 0; i < kCount; i++) {
		const std::string name = std::string(kGestures[i].file) + ".rle.mmp";
		const auto entry = std::find_if(entries.begin(), entries.end(), [&](const PakEntry &e) {
			if (e.name.size() < name.size()) return false;
			const size_t at = e.name.size() - name.size();
			if (at && e.name[at - 1] != '\\' && e.name[at - 1] != '/') return false;
			for (size_t k = 0; k < name.size(); k++) {
				const char a = e.name[at + k] == '/' ? '\\' : e.name[at + k];
				if (tolower(static_cast<unsigned char>(a)) != tolower(static_cast<unsigned char>(name[k]))) return false;
			}
			return true;
		});
		Sprite sprite;
		if (entry == entries.end() || !Load(kGestures[i], *entry, pak, pixels, sprite)) {
			LogW("ui", "gestures: %s cannot be read", name.c_str());
			continue;
		}
		std::lock_guard<std::mutex> lock(g_lock);
		g_sprites[i] = std::move(sprite);
		loaded++;
	}
	LogI("ui", "gestures: %d of %d read from the game's units", loaded, kCount);
}

// Which pixels of a length each pixel of another takes in, and how much of each: both neighbours when it grows, all it covers when it
// shrinks.
struct Taps {
	std::vector<int> from, to;
	std::vector<float> center, total;
	float reach = 1;
	Taps(int size, int out) : from(out), to(out), center(out), total(out)
	{
		const float step = static_cast<float>(size) / out;
		reach = std::max(1.0f, step);
		for (int i = 0; i < out; i++) {
			center[i] = (i + 0.5f) * step - 0.5f;
			from[i] = static_cast<int>(std::ceil(center[i] - reach));
			to[i] = static_cast<int>(std::floor(center[i] + reach)) + 1;
			for (int k = from[i]; k < to[i]; k++) total[i] += Weight(i, k);
		}
	}
	float Weight(int i, int k) const { return std::max(0.0f, 1 - std::fabs(k - center[i]) / reach); }
	float Share(int i, int k) const { return Weight(i, k) / total[i]; }
};

// The frame over the whole box of its animation, at the size asked, smoothed.
std::vector<uint32_t> Scaled(const Sprite &s, size_t frame, int w, int h, uint32_t player)
{
	const SpritePixels &px = s.frames[frame];
	const int left = s.cells[frame].x - s.x, top = s.cells[frame].y - s.y;
	uint32_t colors[256];
	for (int i = 0; i < 256; i++) colors[i] = SpriteColor(s.sheet, i, player);
	std::vector<uint32_t> out(static_cast<size_t>(w) * h, 0);
	const Taps across(s.w, w), down(s.h, h);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			float a = 0, r = 0, g = 0, b = 0;
			for (int cy = down.from[y]; cy < down.to[y]; cy++) {
				const int py = cy - top;
				if (py < 0 || py >= px.h) continue;
				for (int cx = across.from[x]; cx < across.to[x]; cx++) {
					const int pxX = cx - left;
					if (pxX < 0 || pxX >= px.w) continue;
					const int index = px.index[static_cast<size_t>(py) * px.w + pxX];
					if (index < 0) continue;
					const float share = across.Share(x, cx) * down.Share(y, cy);
					const uint32_t c = colors[index & 255];
					a += share;
					r += share * (c >> 16 & 255);
					g += share * (c >> 8 & 255);
					b += share * (c & 255);
				}
			}
			const auto byte = [](float v) { return static_cast<uint32_t>(std::min(255.0f, v + 0.5f)); };
			out[static_cast<size_t>(y) * w + x] = byte(a * 255) << 24 | byte(r) << 16 | byte(g) << 8 | byte(b);
		}
	}
	return out;
}

// The frames already scaled, by gesture, frame, size and colour. With the lock held.
const std::vector<uint32_t> &Drawn(int gesture, int frame, int w, int h)
{
	static std::map<std::tuple<int, int, int, int, uint32_t>, std::vector<uint32_t>> drawn;
	const auto key = std::make_tuple(gesture, frame, w, h, g_look.player);
	const auto it = drawn.find(key);
	if (it != drawn.end()) return it->second;
	if (drawn.size() >= 1500) drawn.clear();
	return drawn[key] = Scaled(g_sprites[gesture], static_cast<size_t>(frame), w, h, g_look.player);
}
}

int GestureCount() { return kCount; }

std::wstring GestureChar(int gesture) { return std::wstring(1, static_cast<wchar_t>(emojitext::kFirstPicture + gesture)); }

void SetGestureLook(uint32_t player, int elapsed) { g_look = {player, elapsed}; }

void PaintGesture(HDC dc, const RECT &box, int gesture, bool moving)
{
	if (gesture < 0 || gesture >= kCount) return;
	if (!g_asked.exchange(true)) std::thread(LoadAll).detach();
	std::vector<uint32_t> pixels;
	int outW = 0, outH = 0;
	const int boxW = box.right - box.left, boxH = box.bottom - box.top;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const Sprite &s = g_sprites[gesture];
		if (s.frames.empty() || boxW <= 0 || boxH <= 0) return;
		const int count = static_cast<int>(s.frames.size());
		int frame = std::min(kGestures[gesture].rest, count - 1);
		if (moving) {
			frame = std::min(g_look.elapsed / kFrameMs % (count + kGestures[gesture].hold), count - 1);
		}
		const float scale = std::min({static_cast<float>(boxW) / s.w, static_cast<float>(boxH) / s.h, kMostScale});
		outW = std::max(1, static_cast<int>(s.w * scale));
		outH = std::max(1, static_cast<int>(s.h * scale));
		pixels = Drawn(gesture, frame, outW, outH);
	}
	ui::BlendPicture(dc, box.left + (boxW - outW) / 2, box.bottom - outH, outW, outH, pixels.data());
}

namespace {
int WidthInLine(int picture, int height) { return picture < kCount ? height * kGestures[picture].wide / 100 : 0; }
void PaintInLine(HDC dc, const RECT &r, int picture) { PaintGesture(dc, r, picture, true); }

const bool g_inLines = [] {
	ui::SetLinePictures({&WidthInLine, &PaintInLine});
	return true;
}();
}
