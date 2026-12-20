// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/optionpreview.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"
#include "core/winpath.h"
#include "game/viewprefs.h"
#include "ui/gamesprites.h"
#include "ui/leagueui.h"

using namespace ui;

namespace optionsui {
namespace {

enum ArtId {
	kMyHero, kMySoldier, kAllyHero, kAllySoldier, kEnemyHero, kEnemySoldier,
	kTown, kHouse, kCottage, kOak, kElm, kMaple, kBush, kShrub, kRock, kMushrooms, kSpring, kArtCount
};

struct ArtFile {
	// Its pieces from the back to the front and its shadow, which share an origin.
	const char *pak, *pieces[2], *shadow;
	// The column of the sheet: which way it looks.
	int direction = 0;
	// Where the sheet's origin is from the point it stands on, as its entity says; 0 for the middle of its foot.
	int x = 0, y = 0;
};
const ArtFile kArtFiles[kArtCount] = {
	{"Units", {"RHero1\\idle"}, "RHero1\\idle_shadow", 1},
	{"Units", {"RHastatus\\idle"}, "RHastatus\\idle_shadow", 1},
	{"Units", {"GHero1\\idle"}, "GHero1\\idle_shadow", 1},
	{"Units", {"GSwordsman\\GSwordsman_idle"}, "GSwordsman\\GSwordsman_idle_shadow", 1},
	{"Units", {"CHero1\\idle"}, "CHero1\\idle_shadow", 1},
	{"Units", {"CMaceman\\idle"}, "CMaceman\\idle_shadow", 1},
	{"Buildings", {"RTownhall\\RTownhall_as", "RTownhall\\RTownhall_pod_as"}, "RTownhall\\RTownhall_shadow", 0, -260, -347},
	{"Buildings", {"RHouse01\\RHouse01_as"}, "RHouse01\\RHouse01_shadow", 0, -240, -285},
	{"Buildings", {"RHouse04\\RHouse04_as"}, "RHouse04\\RHouse04_shadow", 0, -209, -216},
	{"MapObjects", {"Tr1\\S\\Tr1_st_s", "Tr1\\S\\Tr1_k_s"}, "Tr1\\S\\Tr1_shadow", 0, -150, -277},
	{"MapObjects", {"Tr2\\S\\Tr2_st_s", "Tr2\\S\\Tr2_k_s"}, "Tr2\\S\\Tr2_shadow", 0, -130, -223},
	{"MapObjects", {"Tr7\\S\\Tr7_st_s", "Tr7\\S\\Tr7_k_s"}, "Tr7\\S\\Tr7_shadow", 0, -103, -230},
	{"MapObjects", {"Bush02\\Bush02_s"}, "Bush02\\Bush02_shadow"},
	{"MapObjects", {"Bush03\\Bush03_s"}, "Bush03\\Bush03_shadow"},
	{"MapObjects", {"Rocks2\\Rocks2"}},
	{"MapObjects", {"ItemHolders\\Stone_pile"}},
	{"MapObjects", {"ItemHolders\\Oak_stump"}},
};

struct Frame {
	SpriteCell cell;
	SpritePixels px;
};
struct Piece {
	SpriteSheet sheet;
	std::vector<Frame> frames;
};
struct Art {
	std::vector<Piece> pieces;
	std::vector<Frame> shadows;
	// Where the sheets' origin is from its foot, and its top and where its head is most of the time (under the weapons it raises).
	int x = 0, y = 0, top = 0, head = 0;
};
struct Ground {
	std::vector<uint32_t> px;
	int w = 0, h = 0;
	uint32_t At(int x, int y) const { return px[static_cast<size_t>(y % h) * w + x % w]; }
};
struct Arts {
	Art art[kArtCount];
	Ground grass, earth;
};

std::mutex g_lock;
std::shared_ptr<const Arts> g_arts;
std::atomic<bool> g_asked{false};

bool ReadFrames(const PakEntry *entry, int direction, GameFile &pak, GameFile &pixels, SpriteSheet &sheet, std::vector<Frame> &out)
{
	std::vector<uint8_t> file;
	if (!entry || !pak.Read(entry->offset, entry->size, file) || !ParseSpriteSheet(file.data(), file.size(), sheet) || direction >= sheet.cols) return false;
	for (int row = 0; row < sheet.rows; row++) {
		Frame f;
		f.cell = sheet.cells[static_cast<size_t>(row) * sheet.cols + direction];
		if (!f.cell.Empty() && !ReadSpriteCell(f.cell, file, pixels, f.px)) return false;
		out.push_back(std::move(f));
	}
	return !out.empty();
}

// A ground of the game (.vq): 256 codes of four RGB555 pixels in a row, and a byte with its code for each four pixels of the picture.
bool ReadGround(const PakEntry *entry, GameFile &pak, Ground &out)
{
	const size_t kHead = 44, kCodes = 256 * 8;
	std::vector<uint8_t> file;
	if (!entry || !pak.Read(entry->offset, entry->size, file) || file.size() < kHead + kCodes || memcmp(file.data(), "mbqv", 4) != 0) return false;
	uint32_t head[11];
	memcpy(head, file.data(), sizeof(head));
	const uint32_t across = head[9], down = head[10];
	if (head[2] != 256 || head[3] != 1 || head[4] != 2 || head[5] != 4 || head[6] != 1 || !across || !down || across > 1024 || down > 4096 ||
		file.size() < kHead + kCodes + static_cast<size_t>(across) * down) return false;
	out.w = static_cast<int>(across) * 4;
	out.h = static_cast<int>(down);
	out.px.resize(static_cast<size_t>(out.w) * out.h);
	const uint8_t *codes = file.data() + kHead, *index = codes + kCodes;
	for (size_t i = 0; i < static_cast<size_t>(across) * down; i++) {
		uint16_t four[4];
		memcpy(four, codes + index[i] * size_t{8}, sizeof(four));
		for (int k = 0; k < 4; k++) {
			const uint32_t r = four[k] >> 10 & 31, g = four[k] >> 5 & 31, b = four[k] & 31;
			out.px[i * 4 + k] = (r * 255 / 31) << 16 | (g * 255 / 31) << 8 | b * 255 / 31;
		}
	}
	return true;
}

bool ReadArt(const ArtFile &f, const std::vector<PakEntry> &entries, GameFile &pak, GameFile &pixels, Art &a)
{
	const auto file = [&](const char *name) { return FindGameFile(entries, std::string(name) + ".rle.mmp"); };
	for (const char *name : f.pieces) {
		if (!name) continue;
		a.pieces.emplace_back();
		if (!ReadFrames(file(name), f.direction, pak, pixels, a.pieces.back().sheet, a.pieces.back().frames)) return false;
	}
	SpriteSheet shadow;
	if (f.shadow && !ReadFrames(file(f.shadow), f.direction, pak, pixels, shadow, a.shadows)) return false;
	std::vector<int> tops;
	int left = 0, right = 0, bottom = 0;
	for (const Frame &frame : a.pieces[0].frames) {
		const SpriteCell &c = frame.cell;
		if (c.Empty()) continue;
		left = tops.empty() ? c.x : std::min(left, c.x);
		right = tops.empty() ? c.x + c.w : std::max(right, c.x + c.w);
		bottom = tops.empty() ? c.y + c.h : std::max(bottom, c.y + c.h);
		tops.push_back(c.y);
	}
	if (tops.empty()) return false;
	std::sort(tops.begin(), tops.end());
	a.x = f.x ? f.x : -(left + right) / 2;
	a.y = f.y ? f.y : -bottom;
	a.top = a.y + tops.front();
	a.head = a.y + tops[tops.size() * 3 / 4];
	return true;
}

void LoadArts()
{
	const std::string packs = winpath::GameDir() + "\\Packs\\";
	auto arts = std::make_shared<Arts>();
	GameFile pixels(winpath::GameDir() + "\\rle.mmp");
	for (const char *name : {"Terrain", "Units", "Buildings", "MapObjects"}) {
		std::vector<PakEntry> entries;
		const std::string path = packs + name + ".pak";
		GameFile pak(path);
		const char *failed = ReadPakIndex(path, entries) ? nullptr : "its list";
		if (!failed && strcmp(name, "Terrain") == 0) {
			if (!ReadGround(FindGameFile(entries, "Spring\\Grass1024.vq"), pak, arts->grass) || !ReadGround(FindGameFile(entries, "Spring\\Ground.vq"), pak, arts->earth))
				failed = "the land";
		}
		for (int i = 0; i < kArtCount && !failed; i++) {
			if (strcmp(kArtFiles[i].pak, name) == 0 && !ReadArt(kArtFiles[i], entries, pak, pixels, arts->art[i])) failed = kArtFiles[i].pieces[0];
		}
		if (failed) {
			LogW("ui", "options: no previews, %s of %s.pak cannot be read", failed, name);
			return;
		}
	}
	LogI("ui", "options: the pictures of the previews are ready");
	std::lock_guard<std::mutex> lock(g_lock);
	g_arts = std::move(arts);
}

std::shared_ptr<const Arts> TakeArts()
{
	if (!g_asked.exchange(true)) std::thread(LoadArts).detach();
	std::lock_guard<std::mutex> lock(g_lock);
	return g_arts;
}

uint32_t Mix(uint32_t a, uint32_t b, float t)
{
	uint32_t out = 0;
	for (int shift = 0; shift < 24; shift += 8) {
		const float x = static_cast<float>(a >> shift & 255), y = static_cast<float>(b >> shift & 255);
		out |= static_cast<uint32_t>(std::clamp(x + (y - x) * t, 0.0f, 255.0f)) << shift;
	}
	return out;
}

float Smooth(float from, float to, float v)
{
	const float t = std::clamp((v - from) / (to - from), 0.0f, 1.0f);
	return t * t * (3 - 2 * t);
}

// Soft noise from 0 to 1, a cell of it a unit wide.
float Noise(float x, float y)
{
	const auto at = [](int ix, int iy) {
		uint32_t h = static_cast<uint32_t>(ix) * 374761393u + static_cast<uint32_t>(iy) * 668265263u;
		h = (h ^ h >> 13) * 1274126177u;
		return static_cast<float>((h ^ h >> 16) & 0xffff) / 65535;
	};
	const float fx = std::floor(x), fy = std::floor(y), tx = Smooth(0, 1, x - fx), ty = Smooth(0, 1, y - fy);
	const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
	const float top = at(ix, iy) + (at(ix + 1, iy) - at(ix, iy)) * tx, low = at(ix, iy + 1) + (at(ix + 1, iy + 1) - at(ix, iy + 1)) * tx;
	return top + (low - top) * ty;
}

// A piece of the game's land at 1:1 with things standing on it.
struct Scene {
	const Arts &arts;
	int w, h;
	std::vector<uint32_t> px;
	// What the last objects drawn since ClearMask cover, for their outline.
	std::vector<uint8_t> mask;

	Scene(const Arts &a, int width, int height) : arts(a), w(width), h(height), px(static_cast<size_t>(width) * height) {}
	uint32_t *At(int x, int y) { return x < 0 || y < 0 || x >= w || y >= h ? nullptr : &px[static_cast<size_t>(y) * w + x]; }
	// Grass with a trodden road through it: `road` tells how far a point is from its middle, in half widths.
	template <class F> void Land(F &&road)
	{
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const float fx = static_cast<float>(x), fy = static_cast<float>(y);
				const float rough = Noise(fx / 23, fy / 17) * 0.6f + Noise(fx / 7, fy / 6) * 0.4f;
				uint32_t c = arts.grass.At(x, y);
				c = Mix(c, 0x1c2a08, 0.35f * Noise(fx / 150 + 9, fy / 110));
				c = Mix(c, arts.earth.At(x, y), 1 - Smooth(0.55f, 1.15f, road(fx, fy) + (rough - 0.5f) * 0.9f));
				px[static_cast<size_t>(y) * w + x] = c;
			}
		}
	}
	// The light falls from the upper left and fades towards the corners.
	void Light(float depth)
	{
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const float dx = static_cast<float>(x) / w - 0.46f, dy = static_cast<float>(y) / h - 0.52f, far2 = (dx * dx + dy * dy) * 2;
				uint32_t &c = px[static_cast<size_t>(y) * w + x];
				c = Mix(c, 0xffe0a0, 0.10f * (1 - Smooth(0, 0.7f, far2)));
				c = Mix(c, 0x080604, depth * Smooth(0.18f, 1.05f, far2));
			}
		}
	}
	void Fill(int x0, int y0, int x1, int y1, uint32_t color)
	{
		for (int y = y0; y <= y1; y++) {
			for (int x = x0; x <= x1; x++) {
				if (uint32_t *at = At(x, y)) *at = color;
			}
		}
	}
	template <class F> void Each(const Frame &f, int ox, int oy, F &&paint)
	{
		for (int y = 0; y < f.px.h; y++) {
			for (int x = 0; x < f.px.w; x++) {
				const int index = f.px.index[static_cast<size_t>(y) * f.px.w + x], sx = ox + f.cell.x + x, sy = oy + f.cell.y + y;
				if (index < 0) continue;
				if (uint32_t *at = At(sx, sy)) paint(*at, index, static_cast<size_t>(sy) * w + sx);
			}
		}
	}
	void Stand(ArtId id, int x, int y, uint32_t player = 0, int frame = 0)
	{
		const Art &a = arts.art[id];
		const int ox = x + a.x, oy = y + a.y;
		const size_t step = static_cast<size_t>(frame);
		if (!a.shadows.empty()) Each(a.shadows[step % a.shadows.size()], ox, oy, [](uint32_t &c, int, size_t) { c = c >> 1 & 0x7f7f7f; });
		for (const Piece &p : a.pieces) {
			Each(p.frames[step % p.frames.size()], ox, oy, [&](uint32_t &c, int index, size_t where) {
				c = SpriteColor(p.sheet, index, player);
				if (!mask.empty()) mask[where] = 1;
			});
		}
	}
	// A tree or a bush, whose leaves go and come back.
	void Grow(ArtId id, int x, int y, int frame)
	{
		const int rows = static_cast<int>(arts.art[id].pieces.back().frames.size()), turn = std::max(1, rows * 2 - 2), at = (frame / 2 + x) % turn;
		Stand(id, x, y, 0, at < rows ? at : turn - at);
	}
	void StartMask() { mask.assign(px.size(), 0); }
	void Outline(int width, uint32_t color)
	{
		const auto covered = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && mask[static_cast<size_t>(y) * w + x]; };
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				if (!covered(x, y) || (covered(x - 1, y) && covered(x + 1, y) && covered(x, y - 1) && covered(x, y + 1))) continue;
				for (int dy = -width; dy <= width; dy++) {
					for (int dx = -width; dx <= width; dx++) {
						if (dx * dx + dy * dy <= width * width && !covered(x + dx, y + dy)) Fill(x + dx, y + dy, x + dx, y + dy, color);
					}
				}
			}
		}
		mask.clear();
	}
	// As the game's, over the object with its feet at (x, y).
	void Bar(ArtId id, int x, int y, int percent)
	{
		const int l = x - 17, r = x + 16, top = y + arts.art[id].head - 5;
		Fill(l, top, r, top + 1, 0x000000);
		Fill(l + 2, top + 2, r - 2, top + 2, 0x000000);
		Fill(l, top, l, top + 1, 0xffffff);
		Fill(r, top, r, top + 1, 0xffffff);
		Fill(l + 2, top, l + 1 + (r - l - 3) * percent / 100, top + 1, percent < 25 ? 0xff0000 : percent < 50 ? 0xffff00 : 0x00ff00);
	}
};

bool On(const Values &v, int id)
{
	const auto it = v.checks.find(id);
	return it != v.checks.end() && it->second;
}

int Number(const std::map<int, int> &values, int id, int fallback)
{
	const auto it = values.find(id);
	return it != values.end() ? it->second : fallback;
}

enum Side { kMine, kAllied, kHostile };

// The color of a player of that side: the one they chose for the match, or the side's when the option is on.
uint32_t ColorOf(const Values &v, Side side, int player)
{
	static const uint32_t kPlayers[] = {0x2858e8, 0x28a048, 0x9038c0, 0xe8c020};
	static const int kIds[] = {kAllySelf, kAllyAllies, kAllyEnemies};
	return On(v, kAllyColors) ? static_cast<uint32_t>(Number(v.combos, kIds[side], static_cast<int>(kPlayers[player]))) : kPlayers[player];
}

struct Group {
	Side side;
	int player;
	int health;
};

// The edge of a wood with a road before it, where the armies stand: a hero and the row of soldiers before them for each player.
// `foot`: how much is left under them for their names.
void Armies(Scene &s, const Values &v, const std::vector<Group> &groups, bool bars, int foot, int frame)
{
	static const ArtId kHeroes[] = {kMyHero, kAllyHero, kEnemyHero}, kSoldiers[] = {kMySoldier, kAllySoldier, kEnemySoldier};
	static const UnitSide kSides[] = {UnitSide::kMine, UnitSide::kAlly, UnitSide::kEnemy};
	const float middle = static_cast<float>(s.h - foot - 22);
	s.Land([&](float x, float y) { return std::abs(y - middle - 9 * std::sin(x / 70)) / 46; });
	const int wood = s.h * 36 / 100;
	s.Grow(kElm, s.w * 27 / 100, wood - 26, frame);
	s.Grow(kOak, s.w * 72 / 100, wood - 22, frame);
	s.Grow(kOak, s.w * 5 / 100, wood + 6, frame);
	s.Grow(kMaple, s.w * 48 / 100, wood - 6, frame);
	s.Grow(kElm, s.w * 96 / 100, wood + 10, frame);
	s.Stand(kRock, s.w * 86 / 100, wood - 12);
	s.Grow(kShrub, s.w * 33 / 100, wood + 14, frame);
	HealthBarsChoice choice;
	choice.owners = HealthBarsClampOwners(Number(v.combos, kHealthBars, 0));
	choice.heroesOnly = On(v, kHealthBarHeroes);
	bars = bars && choice.owners != 0;
	const int n = static_cast<int>(groups.size()), front = s.h - foot, gap = std::min(42, s.w / n / 3);
	struct Unit {
		ArtId id;
		int x, y, health;
		bool hero;
		Side side;
	};
	std::vector<Unit> units;
	for (int i = 0; i < n; i++) {
		const Group &g = groups[i];
		const int cx = s.w * (2 * i + 1) / (2 * n);
		const uint32_t color = ColorOf(v, g.side, g.player);
		const Unit group[] = {{kHeroes[g.side], cx, front - 34, g.health, true, g.side}, {kSoldiers[g.side], cx - gap, front - 8, std::min(100, g.health + 10), false, g.side},
			{kSoldiers[g.side], cx + gap, front - 8, std::max(10, g.health - 20), false, g.side}, {kSoldiers[g.side], cx, front, std::max(10, g.health - 35), false, g.side}};
		int k = 0;
		for (const Unit &u : group) {
			s.Stand(u.id, u.x, u.y, color, frame + i * 7 + k++ * 5);
			units.push_back(u);
		}
	}
	s.Light(0.62f);
	for (const Unit &u : units) {
		if (bars && HealthBarsKeep(choice, u.hero, kSides[u.side])) s.Bar(u.id, u.x, u.y, u.health);
	}
}

// A settlement of the player's, its army and an enemy's, from afar.
void Land(Scene &s, const Values &v, bool outlines)
{
	const auto x = [&](int percent) { return s.w * percent / 100; };
	const auto y = [&](int percent) { return s.h * percent / 100; };
	const uint32_t mine = ColorOf(v, kMine, 0), hostile = ColorOf(v, kHostile, 3);
	const auto army = [&](ArtId id, int left, int top, uint32_t color) {
		if (outlines) s.StartMask();
		for (int row = 0; row < 4; row++) {
			for (int col = 0; col < 6; col++) s.Stand(id, left + col * 34 + row * 10, top + row * 26, color, col * 5 + row * 3);
		}
		if (outlines) s.Outline(4, color);
	};
	s.Land([&](float px, float py) {
		const float along = px / s.w, middle = s.h * (0.80f - 0.42f * Smooth(0.35f, 1.0f, along)) + 22 * std::sin(px / 90);
		return std::abs(py - middle) / 52;
	});
	s.Grow(kOak, x(62), y(20), 0);
	s.Grow(kElm, x(50), y(17), 3);
	s.Grow(kOak, x(2), y(40), 5);
	s.Grow(kElm, x(74), y(16), 7);
	s.Grow(kMaple, x(98), y(22), 2);
	army(kEnemySoldier, x(69), y(36), hostile);
	if (outlines) s.StartMask();
	s.Stand(kHouse, x(45), y(45), mine);
	s.Stand(kCottage, x(8), y(62), mine);
	s.Stand(kTown, x(27), y(66), mine);
	if (outlines) s.Outline(4, mine);
	army(kMySoldier, x(47), y(76), mine);
	s.Grow(kBush, x(84), y(72), 0);
	s.Stand(kRock, x(93), y(70));
	s.Grow(kElm, x(96), y(99), 4);
	s.Grow(kShrub, x(4), y(96), 1);
	s.Light(0.55f);
}

// Where each thing with a timer stands, in percent of the scene.
const struct Site {
	ArtId id;
	int x, y;
	const char *time;
} kSites[] = {{kMushrooms, 25, 76, "4:05"}, {kSpring, 67, 88, "1:30"}};

void Glade(Scene &s, int frame)
{
	s.Land([&](float x, float y) { return std::abs(y - s.h * 0.86f + (x - s.w * 0.5f) * 0.12f) / 40; });
	s.Grow(kOak, s.w * 12 / 100, s.h * 34 / 100, frame);
	s.Grow(kElm, s.w * 42 / 100, s.h * 28 / 100, frame);
	s.Grow(kMaple, s.w * 97 / 100, s.h * 42 / 100, frame);
	s.Grow(kShrub, s.w * 3 / 100, s.h * 82 / 100, frame);
	for (const Site &site : kSites) s.Stand(site.id, s.w * site.x / 100, s.h * site.y / 100);
	s.Light(0.6f);
}

struct Box {
	int x, y, w, h;
};

// White over a dark edge, as the marks of the map are written.
void Label(Painter &p, int x, int y, int w, int h, const std::string &text)
{
	for (const POINT d : {POINT{-1, 0}, POINT{1, 0}, POINT{0, -1}, POINT{0, 1}, POINT{1, 1}})
		p.Text(x + d.x, y + d.y, w, h, text, RGB(0, 0, 0), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	p.Text(x, y, w, h, text, pal::onRed, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

// Under each side its name on a plate, with a line of its color.
void Names(Painter &p, const Box &b, const std::vector<Group> &groups, const Values &v)
{
	static const char *const kNames[] = {"You", "Allies", "Enemies"};
	const int n = static_cast<int>(groups.size()), plateH = 20, top = b.y + b.h - plateH - 7;
	p.Font(4);
	for (int i = 0; i < n;) {
		int end = i + 1;
		while (end < n && groups[end].side == groups[i].side) end++;
		const int w = p.TextWidth(kNames[groups[i].side]) + 20, x = b.x + b.w * (i + end) / (2 * n) - w / 2;
		PaintTint(p, x, top, w, plateH, pal::bg, 205);
		for (int k = i; k < end; k++) {
			const uint32_t c = ColorOf(v, groups[k].side, groups[k].player);
			const int from = x + w * (k - i) / (end - i), to = x + w * (k - i + 1) / (end - i);
			p.Fill(from, top + plateH, to - from, 2, RGB(c >> 16 & 255, c >> 8 & 255, c & 255));
		}
		p.Text(x, top, w, plateH, kNames[groups[i].side], pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		i = end;
	}
}

void Chat(Painter &p, const Box &b, bool badges)
{
	const struct { const char *name, *text; COLORREF color; LeagueTier tier; } kLines[] = {
		{"Maximus", "gg", RGB(0x7a, 0xa8, 0xff), LeagueTier::Centurion},
		{"Hannibal", "gg wp", RGB(0xf0, 0xd0, 0x50), LeagueTier::Imperator},
	};
	const int lineH = 30, x = b.x + 16;
	int y = b.y + b.h - 14 - 2 * lineH;
	PaintTint(p, b.x + 8, y - 4, b.w * 2 / 3, 2 * lineH + 8, pal::bg, 190);
	p.Font(1);
	const bool raw = p.raw;
	p.raw = true;
	for (const auto &line : kLines) {
		int cx = x;
		const int nameW = p.TextWidth(line.name);
		p.Text(cx, y, nameW + 4, lineH, line.name, line.color, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		cx += nameW;
		if (badges) {
			LeagueBadge badge;
			badge.kind = LeagueBadgeKind::Rank;
			badge.tier = line.tier;
			badge.division = 1;
			DrawLeagueBadge(p, cx + kLeagueBadgeGap, y + (lineH - kLeagueBadgeSize) / 2, kLeagueBadgeSize, badge);
			cx += kLeagueBadgeGap + kLeagueBadgeSize;
		}
		const std::string said = std::string(": ") + line.text;
		p.Text(cx + 1, y, p.TextWidth(said) + 4, lineH, said, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		y += lineH;
	}
	p.raw = raw;
}

// The screen in small, with the panel where and how it is set.
void PerfPanel(Painter &p, const Box &b, const Values &v)
{
	const bool perf = On(v, kShowPerf), net = On(v, kShowNet), compact = On(v, kPanelCompact);
	if (!perf && !net) return;
	const int scale = std::clamp(Number(v.scrolls, kPanelScale, 100), 75, 200), corner = Number(v.combos, kPanelCorner, 1);
	const auto size = [&](int n) { return n * scale * b.w / (100 * 448); };
	std::vector<std::string> lines;
	if (perf) lines = {"60 FPS", "1.2 GB"};
	if (net) lines.push_back("28 ms");
	const int lineH = size(13), pad = size(6), graphH = compact ? 0 : size(30), w = size(compact ? 62 : 96);
	const int h = std::min(b.h, pad * 2 + lineH * static_cast<int>(lines.size()) + graphH);
	const int x = corner & 1 ? b.x + b.w - w : b.x, y = corner & 2 ? b.y + b.h - h : b.y;
	PaintTint(p, x, y, w, h, pal::bg, std::clamp(Number(v.scrolls, kPanelOpacity, 90), 0, 100) * 255 / 100);
	const HFONT font = BrandFont(BrandFace::UiStrong, std::max(6, size(11)), p.s);
	SelectObject(p.dc, font);
	const bool raw = p.raw;
	p.raw = true;
	int ty = y + pad;
	for (const std::string &line : lines) {
		p.Text(x + pad, ty, w - pad, lineH, line, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
		ty += lineH;
	}
	if (!compact) {
		static const int kHeights[] = {9, 10, 9, 11, 10, 9, 10, 18, 11, 9, 10, 9, 10, 11, 9, 24, 12, 10, 9, 10};
		const int count = static_cast<int>(std::size(kHeights)), base = y + h - pad, graphW = w - 2 * pad;
		for (int i = 0; i < count; i++) {
			const int left = x + pad + graphW * i / count, right = x + pad + graphW * (i + 1) / count, tall = size(kHeights[i]);
			p.Fill(left, base - tall, std::max(1, right - left - 1), tall, kHeights[i] > 15 ? pal::warn : pal::ok);
		}
		const auto items = v.items.find(kPerfWindow);
		const int chosen = Number(v.combos, kPerfWindow, 0);
		if (items != v.items.end() && chosen >= 0 && chosen < static_cast<int>(items->second.size()))
			p.Text(x, y + pad, w - pad, lineH, items->second[chosen], pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
	}
	p.raw = raw;
}

enum Kind { kNone, kBars, kColors, kOutlines, kTimers, kBadges, kLight, kPanel };

Kind KindOf(int id)
{
	switch (id) {
	case kHealthBars: case kHealthBarHeroes: return kBars;
	case kAllyColors: case kAllyPalette: case kAllySelf: case kAllyAllies: case kAllyEnemies: return kColors;
	case kOwnerOutlines: return kOutlines;
	case kRespawnTimers: return kTimers;
	case kChatBadges: return kBadges;
	case kBrightness: return kLight;
	case kShowPerf: case kShowNet: case kPanelCompact: case kPanelCorner: case kPanelScale: case kPanelOpacity: case kPerfWindow: return kPanel;
	default: return kNone;
	}
}

// How many of the game's pixels a box of `dots` pixels of the screen shows across: one each, two for each on large screens, and enough of
// them in a small box. The land from afar takes in more.
int SceneWidth(Kind kind, int dots)
{
	int near1 = dots;
	while (near1 >= 800) near1 /= 2;
	near1 = std::max(near1, 430);
	return kind == kOutlines || kind == kPanel || kind == kBadges ? std::max(near1 * 5 / 2, 1100) : near1;
}

const std::vector<Group> kThree = {{kMine, 0, 85}, {kAllied, 1, 60}, {kHostile, 3, 45}};
const std::vector<Group> kFour = {{kMine, 0, 85}, {kAllied, 1, 60}, {kHostile, 2, 45}, {kHostile, 3, 70}};

// `px` made smaller, each dot the mean of what it covers.
std::vector<uint32_t> Shrink(const std::vector<uint32_t> &px, int w, int h, int toW, int toH)
{
	std::vector<uint32_t> out(static_cast<size_t>(toW) * toH);
	for (int y = 0; y < toH; y++) {
		const int y0 = y * h / toH, y1 = std::max(y0 + 1, (y + 1) * h / toH);
		for (int x = 0; x < toW; x++) {
			const int x0 = x * w / toW, x1 = std::max(x0 + 1, (x + 1) * w / toW);
			uint32_t r = 0, g = 0, b = 0;
			for (int sy = y0; sy < y1; sy++) {
				for (int sx = x0; sx < x1; sx++) {
					const uint32_t c = px[static_cast<size_t>(sy) * w + sx];
					r += c >> 16 & 255;
					g += c >> 8 & 255;
					b += c & 255;
				}
			}
			const uint32_t n = static_cast<uint32_t>((y1 - y0) * (x1 - x0));
			out[static_cast<size_t>(y) * toW + x] = (r / n) << 16 | (g / n) << 8 | b / n;
		}
	}
	return out;
}

struct Picture {
	std::vector<int> made;
	int w = 0, h = 0;
	// How tall the scene was before it was made to fit.
	int sceneH = 0;
	std::vector<uint32_t> px;
};

// The scene of that kind, drawn again only when an option of it or the step of its units changes: the screen is painted every frame.
const Picture &PictureOf(const Arts &arts, Kind kind, int dotsW, int dotsH, const Values &v)
{
	static Picture last;
	const int w = SceneWidth(kind, dotsW), h = std::max(1, w * dotsH / dotsW);
	const bool moving = kind == kBars || kind == kLight || kind == kColors || kind == kTimers;
	const int frame = moving ? static_cast<int>(GetTickCount() / 110) : 0;
	const std::vector<int> made = {kind, dotsW, dotsH, frame, Number(v.combos, kHealthBars, 0), On(v, kHealthBarHeroes), On(v, kOwnerOutlines), On(v, kAllyColors),
		Number(v.combos, kAllySelf, 0), Number(v.combos, kAllyAllies, 0), Number(v.combos, kAllyEnemies, 0)};
	if (last.made == made) return last;
	Scene s(arts, w, h);
	const int foot = std::max(40, 40 * w / dotsW);
	switch (kind) {
	case kBars: case kLight: Armies(s, v, kThree, kind == kBars, foot, frame); break;
	case kColors: Armies(s, v, kFour, false, foot, frame); break;
	case kOutlines: case kPanel: case kBadges: Land(s, v, kind == kOutlines && On(v, kOwnerOutlines)); break;
	case kTimers: Glade(s, frame); break;
	default: break;
	}
	last.made = made;
	last.sceneH = h;
	const bool shrink = w > dotsW;
	last.w = shrink ? dotsW : w;
	last.h = shrink ? dotsH : h;
	last.px = shrink ? Shrink(s.px, w, h, dotsW, dotsH) : std::move(s.px);
	return last;
}
}

bool HasPreview(int id) { return KindOf(id) != kNone; }

void PaintPreview(Painter &p, int x, int y, int w, int h, int id, const Values &v)
{
	const Kind kind = KindOf(id);
	if (kind == kNone || w <= 0 || h <= 0) return;
	p.Fill(x, y, w, h, pal::bg);
	const std::shared_ptr<const Arts> arts = TakeArts();
	const Box box = {x, y, w, h};
	if (arts) {
		const RECT dots = p.R(x, y, w, h);
		const Picture &s = PictureOf(*arts, kind, std::max(1, static_cast<int>(dots.right - dots.left)), std::max(1, static_cast<int>(dots.bottom - dots.top)), v);
		p.Image(x, y, w, h, s.px.data(), s.w, s.h);
		if (kind == kBars) Names(p, box, kThree, v);
		else if (kind == kColors) Names(p, box, kFour, v);
		else if (kind == kBadges) Chat(p, box, On(v, kChatBadges));
		else if (kind == kPanel) PerfPanel(p, box, v);
		else if (kind == kTimers && On(v, kRespawnTimers)) {
			p.Font(1);
			for (const Site &site : kSites) {
				const int top = (s.sceneH * site.y / 100 + arts->art[site.id].top) * h / s.sceneH;
				Label(p, x + w * site.x / 100 - 40, y + std::max(4, top - 26), 80, 24, site.time);
			}
		}
	}
	p.Frame(x, y, w, h, pal::edge);
}

}
