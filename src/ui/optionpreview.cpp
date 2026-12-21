// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/optionpreview.h"

#include <algorithm>
#include <atomic>
#include <chrono>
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
#include "game/controls.h"
#include "game/viewprefs.h"
#include "ui/gamesprites.h"
#include "ui/keycaps.h"
#include "ui/leagueui.h"

using namespace ui;

namespace optionsui {
namespace {

enum ArtId {
	kMyHero, kMySoldier, kAllyHero, kAllySoldier, kEnemyHero, kEnemySoldier,
	kFort, kVillage, kTheirFort, kWheat, kCorn, kStubble, kOak, kElm, kMaple, kBush, kShrub, kRock, kSpring, kMyWalker, kTree3, kTree4, kTree5, kBush1, kBush4,
	kMushrooms, kTomb, kMossWall, kOldTree, kPond, kDeer, kDeerLeft, kStones, kPebbles, kStoneWall, kStumps, kLogs, kMyRider, kHay, kMessage, kArtCount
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
	{"Buildings", {"ROutpost\\ROutpost_as", "ROutpost\\ROutpost_n_as"}, "ROutpost\\ROutpost_shadow", 0, -379, -412},
	{"Buildings", {"RVillage\\as", "RVillage\\door_as"}, "RVillage\\shadow", 0, -260, -295},
	{"Buildings", {"GOutpost\\GOutpost_as", "GOutpost\\GOutpost_door_as"}, "GOutpost\\GOutpost_shadow", 0, -422, -434},
	{"MapObjects", {"Nivi\\niva_04_a", "Nivi\\niva_04_b"}, nullptr, 0, -160, -123},
	{"MapObjects", {"Nivi\\niva_03_a", "Nivi\\niva_03_b"}, nullptr, 0, -160, -123},
	{"MapObjects", {"Nivi\\niva_05_a", "Nivi\\niva_05_b"}, nullptr, 0, -160, -123},
	{"MapObjects", {"Tr1\\S\\Tr1_st_s", "Tr1\\S\\Tr1_k_s"}, "Tr1\\S\\Tr1_shadow", 0, -150, -277},
	{"MapObjects", {"Tr2\\S\\Tr2_st_s", "Tr2\\S\\Tr2_k_s"}, "Tr2\\S\\Tr2_shadow", 0, -130, -223},
	{"MapObjects", {"Tr7\\S\\Tr7_st_s", "Tr7\\S\\Tr7_k_s"}, "Tr7\\S\\Tr7_shadow", 0, -103, -230},
	{"MapObjects", {"Bush02\\Bush02_s"}, "Bush02\\Bush02_shadow"},
	{"MapObjects", {"Bush03\\Bush03_s"}, "Bush03\\Bush03_shadow"},
	{"MapObjects", {"Rocks2\\Rocks2"}},
	{"MapObjects", {"ItemHolders\\Oak_stump"}},
	// Walking to the right (-1: three quarters of its sheet's columns on).
	{"Units", {"RHastatus\\walk"}, "RHastatus\\walk_shadow", -1},
	{"MapObjects", {"Tr3\\S\\Tr3_st_s", "Tr3\\S\\Tr3_k_s"}, "Tr3\\S\\Tr3_shadow"},
	{"MapObjects", {"Tr4\\S\\Tr4_st_s", "Tr4\\S\\Tr4_k_s"}, "Tr4\\S\\Tr4_shadow"},
	{"MapObjects", {"Tr5\\S\\Tr5_st_s", "Tr5\\S\\Tr5_k_s"}, "Tr5\\S\\Tr5_shadow"},
	{"MapObjects", {"Bush01\\Bush01_s"}, "Bush01\\Bush01_shadow"},
	{"MapObjects", {"Bush04\\Bush04_s"}, "Bush04\\Bush04_shadow"},
	{"MapObjects", {"ItemHolders\\Stone_pile"}},
	{"MapObjects", {"ItemHolders\\Tombstone"}},
	{"MapObjects", {"Ruin04\\layer1"}},
	{"MapObjects", {"Ruins\\Ruins_s"}},
	{"MapObjects", {"BlatoSmall01\\BlatoSmall01_s"}},
	{"Units", {"Deer\\deer_idle"}, "Deer\\deer_idle_shadow", 7},
	{"Units", {"Deer\\deer_idle"}, "Deer\\deer_idle_shadow", 1},
	{"MapObjects", {"Kamanak\\Kamanak_asw"}},
	{"MapObjects", {"Kamanak2\\Kamanak2_asw"}},
	{"MapObjects", {"WallRuin\\layer1"}},
	{"MapObjects", {"Patches\\Patch07"}},
	{"MapObjects", {"Patches\\Patch02"}},
	{"Units", {"RHero1\\walk"}, "RHero1\\walk_shadow", -1},
	{"MapObjects", {"Haystack Big\\layer1"}, "Haystack Big\\shadow", 0, -64, -79},
	// The mark of a point on the map.
	{"UI", {"Icons\\Notifications\\message"}},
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
// The land seen from afar, at 1:1.
const int kLandW = 1680, kLandH = 1120;
struct Level {
	std::vector<uint32_t> px;
	int w = 0, h = 0;
};
struct Arts {
	Art art[kArtCount];
	Ground grass, earth;
	// The land's ground, and the whole land with what stands on it, each level half the size of the one before.
	std::vector<uint32_t> field;
	std::vector<Level> land;
};

std::mutex g_lock;
std::shared_ptr<const Arts> g_arts;
std::atomic<bool> g_asked{false};

bool ReadFrames(const PakEntry *entry, int direction, GameFile &pak, GameFile &pixels, SpriteSheet &sheet, std::vector<Frame> &out)
{
	std::vector<uint8_t> file;
	if (!entry || !pak.Read(entry->offset, entry->size, file) || !ParseSpriteSheet(file.data(), file.size(), sheet)) return false;
	// The game's first column faces the camera and the rest go clockwise (south, west, north, east): three quarters on, east.
	if (direction < 0) direction = sheet.cols * 3 / 4;
	if (direction >= sheet.cols) return false;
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
	const auto file = [&](const char *name) { return FindGameFile(entries, std::string(name) + (strcmp(f.pak, "UI") == 0 ? ".rle" : ".rle.mmp")); };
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

void MakeLand(Arts &arts);

void LoadArts()
{
	const std::string packs = winpath::GameDir() + "\\Packs\\";
	auto arts = std::make_shared<Arts>();
	GameFile pixels(winpath::GameDir() + "\\rle.mmp");
	for (const char *name : {"Terrain", "Units", "Buildings", "MapObjects", "UI"}) {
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
	MakeLand(*arts);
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

struct Spot {
	float x, y;
};

// How far a point is from a road through `spots`.
template <size_t N> float FromRoad(const Spot (&spots)[N], float x, float y)
{
	float best = 1e9f;
	for (size_t i = 0; i + 1 < N; i++) {
		const float dx = spots[i + 1].x - spots[i].x, dy = spots[i + 1].y - spots[i].y;
		const float t = std::clamp(((x - spots[i].x) * dx + (y - spots[i].y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
		const float ex = x - spots[i].x - dx * t, ey = y - spots[i].y - dy * t;
		best = std::min(best, ex * ex + ey * ey);
	}
	return std::sqrt(best);
}

// The ground of the land: the road from one fort to the other, the lane to the village and the trodden earth around them.
void Field(Scene &s)
{
	static const Spot kRoad[] = {{620, 560}, {760, 655}, {900, 725}, {1080, 745}, {1260, 705}, {1390, 610}, {1440, 520}, {1400, 420}};
	static const Spot kLane[] = {{800, 680}, {690, 770}, {610, 850}, {480, 930}, {300, 1010}, {-60, 1090}};
	s.Land([](float x, float y) {
		const auto yard = [&](float cx, float cy, float across) { return std::hypot(x - cx, (y - cy) * 1.5f) / across; };
		return std::min({FromRoad(kRoad, x, y) / 34, FromRoad(kLane, x, y) / 24, yard(400, 460, 340), yard(1300, 330, 300), yard(320, 930, 230)});
	});
}

// A valley with a fort of the player's, the village and the fields that feed it, and their column on the road to an enemy's fort.
void Land(Scene &s, const Values &v, bool outlines)
{
	const uint32_t mine = ColorOf(v, kMine, 0), hostile = ColorOf(v, kHostile, 3);
	const auto own = [&](uint32_t color, auto &&paint) {
		if (outlines) s.StartMask();
		paint();
		if (outlines) s.Outline(6, color);
	};
	// Four abreast and as many deep, a little out of line as men on the march are.
	const auto troop = [&](ArtId id, int x, int y, int deep, uint32_t color) {
		for (int row = 0; row < 4; row++) {
			for (int col = 0; col < deep; col++) {
				const int k = col * 7 + row * 5;
				s.Stand(id, x + col * 36 + row * 13 + k % 5 - 2, y + row * 24 + k % 3 - 1, color, k);
			}
		}
	};
	struct Tree {
		ArtId id;
		int x, y;
	};
	static const Tree kBehind[] = {
		{kElm, 30, 90}, {kOak, 120, 60}, {kMaple, 700, 70}, {kOak, 790, 110}, {kElm, 880, 70}, {kTree5, 960, 120}, {kOak, 850, 190}, {kMaple, 940, 230},
		{kTree3, 770, 220}, {kBush4, 880, 260}, {kElm, 1010, 40}, {kOak, 1660, 130}, {kElm, 20, 330}, {kTree4, 1670, 330}, {kBush1, 800, 300},
	};
	static const Tree kBefore[] = {
		{kTree3, 1190, 960}, {kOak, 1290, 930}, {kElm, 1400, 900}, {kMaple, 1510, 960}, {kTree5, 1640, 960}, {kBush4, 1150, 1010}, {kOak, 1230, 1050},
		{kElm, 1350, 1030}, {kTree4, 1450, 1060}, {kOak, 1570, 1040}, {kMaple, 1670, 1080}, {kBush, 1090, 1090}, {kElm, 1310, 1130}, {kTree3, 1500, 1150},
		{kOak, 20, 1130}, {kElm, 30, 800},
	};
	for (const Tree &t : kBehind) s.Grow(t.id, t.x, t.y, t.x / 9);
	s.Stand(kRock, 900, 330);
	own(hostile, [&] { s.Stand(kTheirFort, 1300, 330, hostile); });
	own(mine, [&] {
		s.Stand(kFort, 400, 430, mine);
		s.Stand(kMySoldier, 402, 352, mine, 4);
		s.Stand(kMySoldier, 474, 372, mine, 9);
		s.Stand(kMyHero, 436, 378, mine);
	});
	s.Grow(kShrub, 850, 560, 4);
	s.Stand(kStones, 1130, 610);
	own(hostile, [&] { troop(kEnemySoldier, 1420, 610, 5, hostile); });
	own(mine, [&] {
		troop(kMyWalker, 880, 680, 7, mine);
		s.Stand(kMyRider, 1190, 725, mine, 3);
	});
	s.Stand(kStubble, 790, 875);
	s.Stand(kWheat, 640, 975);
	s.Stand(kCorn, 940, 975);
	s.Stand(kWheat, 790, 1075);
	s.Stand(kHay, 1040, 900);
	own(mine, [&] { s.Stand(kVillage, 310, 890, mine); });
	for (const Tree &t : kBefore) s.Grow(t.id, t.x, t.y, t.x / 9);
}

// Where each thing with a timer stands, in percent of the scene.
const struct Site {
	ArtId id;
	int x, y;
	const char *time;
} kSites[] = {{kMushrooms, 26, 58, "4:05"}, {kSpring, 63, 47, "1:30"}, {kTomb, 86, 80, "12:40"}};

// An old holy place in the woods: ruins, a pond where the deer drink and a hero who comes up the path with their men.
void Glade(Scene &s, int frame)
{
	const auto x = [&](int percent) { return s.w * percent / 100; };
	const auto y = [&](int percent) { return s.h * percent / 100; };
	// The ground is the same for every step of the leaves.
	static std::vector<uint32_t> ground;
	static int groundW = 0, groundH = 0;
	if (groundW != s.w || groundH != s.h) {
		s.Land([&](float px, float py) {
			const float along = px / s.w, middle = s.h * (0.93f - 0.27f * Smooth(0.10f, 0.95f, along)) + 9 * std::sin(px / 60);
			return std::abs(py - middle) / 27;
		});
		ground = s.px;
		groundW = s.w;
		groundH = s.h;
	}
	else {
		s.px = ground;
	}
	// From the back to the front. The trees sway; the rest has one picture, or its own steps.
	static const struct {
		ArtId id;
		int x, y;
		bool tree;
		uint32_t player;
	} kThings[] = {
		{kElm, 10, 12, true, 0}, {kOak, 33, 9, true, 0}, {kTree5, 56, 11, true, 0}, {kMaple, 80, 10, true, 0}, {kTree3, 99, 15, true, 0},
		{kTree4, 0, 27, true, 0}, {kElm, 46, 19, true, 0}, {kBush4, 70, 23, true, 0}, {kBush1, 22, 25, true, 0},
		{kMossWall, 36, 33, false, 0}, {kOldTree, 83, 41, false, 0}, {kPond, 45, 60, false, 0}, {kDeer, 37, 44, false, 0}, {kDeerLeft, 56, 58, false, 0},
		{kStones, 8, 47, false, 0}, {kStoneWall, 13, 66, false, 0}, {kPebbles, 73, 55, false, 0}, {kStumps, 95, 58, false, 0},
		{kShrub, 101, 98, true, 0}, {kLogs, 66, 93, false, 0}, {kBush, 1, 101, true, 0},
	};
	for (const auto &t : kThings) {
		if (t.tree) s.Grow(t.id, x(t.x), y(t.y), frame);
		else s.Stand(t.id, x(t.x), y(t.y), t.player, frame / 2);
	}
	for (const Site &site : kSites) s.Stand(site.id, x(site.x), y(site.y));
	const int left = x(27), top = y(80);
	for (int row = 0; row < 2; row++) {
		for (int col = 0; col < 3; col++) s.Stand(kMySoldier, left + col * 32 + row * 10, top + row * 25, 0x2858e8, frame + col * 5 + row * 3);
	}
	s.Stand(kMyHero, left + 128, top + 12, 0x2858e8, frame);
	s.Light(0.45f);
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

enum Kind { kNone, kBars, kColors, kOutlines, kTimers, kBadges, kLight, kPanel, kSpeed, kScroll, kZoomSteps, kTrap };

Kind KindOf(int id)
{
	switch (id) {
	case kHealthBars: case kHealthBarHeroes: return kBars;
	case kAllyColors: case kAllyPalette: case kAllySelf: case kAllyAllies: case kAllyEnemies: return kColors;
	case kOwnerOutlines: return kOutlines;
	case kRespawnTimers: return kTimers;
	case kChatBadges: return kBadges;
	case kBrightness: return kLight;
	case kGameSpeed: return kSpeed;
	case kScrollSpeed: return kScroll;
	case kZoomSpeed: return kZoomSteps;
	case kTrapMouse: return kTrap;
	case kShowPerf: case kShowNet: case kPanelCompact: case kPanelCorner: case kPanelScale: case kPanelOpacity: case kPerfWindow: return kPanel;
	default: return kNone;
	}
}

// How many of the game's pixels a box of `dots` pixels of the screen shows across: one each, two for each on large screens, and enough of
// them in a small box.
int SceneWidth(Kind kind, int dots)
{
	int near1 = dots;
	while (near1 >= 800) near1 /= 2;
	near1 = std::max(near1, 430);
	if (kind == kTimers) return near1 * 8 / 5;
	return near1;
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

// Its middle in the shape of a box of `dotsW` by `dotsH`, as wide and tall as it goes.
std::vector<uint32_t> Middle(const std::vector<uint32_t> &px, int &w, int &h, int dotsW, int dotsH)
{
	const int cw = std::min(w, std::max(1, h * dotsW / dotsH)), ch = std::min(h, std::max(1, w * dotsH / dotsW)), left = (w - cw) / 2, top = (h - ch) / 2;
	std::vector<uint32_t> out(static_cast<size_t>(cw) * ch);
	for (int y = 0; y < ch; y++) std::copy_n(px.data() + static_cast<size_t>(top + y) * w + left, cw, out.data() + static_cast<size_t>(y) * cw);
	w = cw;
	h = ch;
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
	const bool afar = kind == kOutlines || kind == kPanel || kind == kBadges;
	int w = afar ? kLandW : SceneWidth(kind, dotsW), h = afar ? kLandH : std::max(1, w * dotsH / dotsW);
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
	case kOutlines: case kPanel: case kBadges:
		s.px = arts.field;
		Land(s, v, kind == kOutlines && On(v, kOwnerOutlines));
		s.px = Middle(s.px, w, h, dotsW, dotsH);
		break;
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

// When a moving preview was last drawn, for the screen to be painted at its own pace meanwhile.
std::atomic<DWORD> g_movedAt{0};

// Seconds since the first call. The system's tick count goes in steps of 16 ms, which would show.
double Seconds()
{
	static const auto start = std::chrono::steady_clock::now();
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

void MakeLand(Arts &arts)
{
	Scene s(arts, kLandW, kLandH);
	Field(s);
	arts.field = s.px;
	Land(s, Values(), false);
	arts.land.push_back({std::move(s.px), kLandW, kLandH});
	while (arts.land.back().w > 400) {
		const Level &last = arts.land.back();
		Level half;
		half.w = last.w / 2;
		half.h = last.h / 2;
		half.px = Shrink(last.px, last.w, last.h, half.w, half.h);
		arts.land.push_back(std::move(half));
	}
}

// What the camera shows of the land in the box: around (cx, cy), in shares of the land, `share` of it across. Between its pixels too, so
// that a slow camera glides.
void PaintCrop(Painter &p, int x, int y, int w, int h, const Arts &arts, float cx, float cy, float share)
{
	const RECT dots = p.R(x, y, w, h);
	const int dw = std::max(1, static_cast<int>(dots.right - dots.left)), dh = std::max(1, static_cast<int>(dots.bottom - dots.top));
	const float ratio = static_cast<float>(dh) / dw, high = static_cast<float>(kLandH) / kLandW;
	share = std::clamp(share, 0.05f, std::min(1.0f, high / ratio));
	const float tall = share * ratio / high;
	const float left = std::clamp(cx - share / 2, 0.0f, 1 - share), top = std::clamp(cy - tall / 2, 0.0f, 1 - tall);
	// The smallest one with a pixel for each dot.
	size_t at = 0;
	while (at + 1 < arts.land.size() && arts.land[at + 1].w * share >= dw) at++;
	const Level &l = arts.land[at];
	const float step = l.w * share / dw;
	static std::vector<uint32_t> out;
	out.resize(static_cast<size_t>(dw) * dh);
	for (int row = 0; row < dh; row++) {
		const float sy = std::clamp(top * l.h + (row + 0.5f) * step - 0.5f, 0.0f, static_cast<float>(l.h - 1));
		const int y0 = static_cast<int>(sy), y1 = std::min(y0 + 1, l.h - 1);
		const uint32_t fy = static_cast<uint32_t>((sy - y0) * 256);
		const uint32_t *a = l.px.data() + static_cast<size_t>(y0) * l.w, *b = l.px.data() + static_cast<size_t>(y1) * l.w;
		for (int col = 0; col < dw; col++) {
			const float sx = std::clamp(left * l.w + (col + 0.5f) * step - 0.5f, 0.0f, static_cast<float>(l.w - 1));
			const int x0 = static_cast<int>(sx), x1 = std::min(x0 + 1, l.w - 1);
			const uint32_t fx = static_cast<uint32_t>((sx - x0) * 256);
			// Red and blue at once, and green.
			const auto between = [](uint32_t c, uint32_t d, uint32_t f) {
				const uint32_t rb = ((c & 0xff00ff) * (256 - f) + (d & 0xff00ff) * f) >> 8 & 0xff00ff, g = ((c & 0xff00) * (256 - f) + (d & 0xff00) * f) >> 8 & 0xff00;
				return rb | g;
			};
			out[static_cast<size_t>(row) * dw + col] = between(between(a[x0], a[x1], fx), between(b[x0], b[x1], fx), fy);
		}
	}
	p.Image(x, y, w, h, out.data(), dw, dh);
}

// What is pressed and what it does, if said, in a line under the scene, which it does not cover: the mouse's wheel (`vk` up or down),
// Space or Alt and click.
const int kActionH = 30;

void ActionLine(Painter &p, int x, int y, int w, int h, unsigned short vk, const std::string &action, bool pressed)
{
	const bool mouse = vk == kVkWheelUp || vk == kVkWheelDown;
	const std::string cap = mouse ? ControlsKeyLabel({vk, 0}) : Tr(vk == VK_MENU ? "Alt + click" : "Space"), text = action.empty() ? action : Tr(action);
	const bool raw = p.raw;
	p.raw = true;
	const int top = y + h - kActionH, capH = 24;
	p.Fill(x, top, w, kActionH, pal::bg);
	p.Font(4);
	const int capW = mouse ? 36 : std::max(60, CapWidth(p, cap));
	DrawCap(p, x + 6, top + 3 + (pressed ? 1 : 0), capW, capH, cap, vk, pressed ? pal::redText : pal::edgeHot, pressed ? pal::redText : pal::text);
	if (!text.empty()) p.Text(x + 6 + capW + 10, top, w - capW - 22, kActionH, text, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	p.raw = raw;
}

// The game's own arrow with its tip at (x, y), as large as the game shows it beside the rest of the screen.
void Cursor(Painter &p, int x, int y)
{
	static const HCURSOR arrow = [] {
		const HCURSOR own = LoadCursorA(GetModuleHandleA(nullptr), "IDC_DEFAULT");
		return own ? own : LoadCursor(nullptr, IDC_ARROW);
	}();
	const RECT r = p.R(x, y, 32, 32);
	DrawIconEx(p.dc, r.left, r.top, arrow, r.right - r.left, r.bottom - r.top, 0, nullptr, DI_NORMAL);
}

// Where the camera looks at the two heroes of the land: in the fort and with the column.
const float kFortX = 0.25f, kFortY = 0.39f, kArmyX = 0.61f, kArmyY = 0.64f;

// The game's pace: soldiers walking along a road, as fast as the slider makes the game.
void PaintSpeed(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	const int value = Number(v.scrolls, kGameSpeed, 50), percent = (value * 0x8fd / 100 + 700) / 10;
	const int sw = 480, sh = std::max(120, sw * h / std::max(1, w));
	static std::vector<uint32_t> ground;
	static int groundH = 0;
	if (groundH != sh) {
		Scene s(arts, sw, sh);
		s.Land([&](float, float py) { return std::abs(py - sh * 0.62f) / 34; });
		s.Grow(kOak, sw * 10 / 100, sh * 30 / 100, 0);
		s.Grow(kElm, sw * 70 / 100, sh * 26 / 100, 3);
		s.Light(0.5f);
		ground = std::move(s.px);
		groundH = sh;
	}
	Scene s(arts, sw, sh);
	s.px = ground;
	// As a hastatus walks in a game at its normal pace: 60 pixels a second (its class), the 15 pictures of its walk for each 42 (its entity).
	// The time goes on from where it was when the slider moves, so the soldiers only change pace.
	static double t = 0;
	static double last = Seconds();
	const double now = Seconds();
	t += std::min(now - last, 0.1) * percent / 100;
	last = now;
	const int frames = static_cast<int>(arts.art[kMyWalker].pieces[0].frames.size()), step = static_cast<int>(t * 60 * 15 / 42);
	const int span = sw + 260, shift = static_cast<int>(std::fmod(t * 60, span));
	for (int row = 0; row < 3; row++) {
		for (int col = 0; col < 5; col++) {
			const int ux = (shift + col * 34 + row * 12) % span - 200, uy = sh * 62 / 100 - 10 + row * 20;
			s.Stand(kMyWalker, ux, uy, 0x2858e8, frames ? (step + col * 3 + row * 5) % frames : 0);
		}
	}
	// In front of the road, over the soldiers.
	s.Grow(kShrub, sw * 88 / 100, sh * 96 / 100, 1);
	p.Image(x, y, w, h, s.px.data(), sw, sh);
}

// The map moving under the cursor at the edge, as fast as the slider says, to one side and back.
void PaintScroll(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	const int value = Number(v.scrolls, kScrollSpeed, 50);
	const float share = 0.5f, room = 1 - share, speed = 0.03f + 0.0012f * value;
	// Where the camera is and which way it goes, kept when the slider moves so that only its pace changes.
	static float along = 0;
	static bool right = true;
	static double last = Seconds();
	const double now = Seconds();
	along += (right ? 1 : -1) * speed * static_cast<float>(std::min(now - last, 0.1));
	last = now;
	if (along >= room) along = room, right = false;
	if (along <= 0) along = 0, right = true;
	const float cx = share / 2 + along;
	PaintCrop(p, x, y, w, h, arts, cx, 0.5f, share);
	const RECT box = p.R(x, y, w, h);
	const int kept = SaveDC(p.dc);
	IntersectClipRect(p.dc, box.left, box.top, box.right, box.bottom);
	Cursor(p, right ? x + w - 22 : x + 2, y + h / 2 - 10);
	RestoreDC(p.dc, kept);
}

// Steps of the wheel, as far each as the slider says: three in and three out.
void PaintZoomSpeed(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	const float factor = 1 + 0.25f * Number(v.scrolls, kZoomSpeed, 100) / 100.0f;
	const float t = static_cast<float>(std::fmod(Seconds(), 4.8) / 0.8);
	const int stepNo = static_cast<int>(t);
	const float within = Smooth(0, 0.35f, t - stepNo);
	const auto shareAt = [&](float steps) { return std::pow(factor, -steps); };
	const float from = stepNo < 3 ? static_cast<float>(stepNo) : static_cast<float>(6 - stepNo), to = stepNo < 3 ? from + 1 : from - 1;
	PaintCrop(p, x, y, w, h - kActionH, arts, kFortX, kFortY, 0.9f * shareAt(from + (to - from) * within));
	ActionLine(p, x, y, w, h, stepNo < 3 ? kVkWheelUp : kVkWheelDown, stepNo < 3 ? "Zoom in" : "Zoom out", within < 1);
}

// The game's screen and another beside it, the cursor going to the edge: kept in the game, or gone to the other.
void PaintTrap(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	const bool trap = On(v, kTrapMouse);
	const int gap = 14, screenW = (w - gap - 24) * 3 / 5, otherW = w - gap - 24 - screenW, screenH = std::min(h - 24, screenW * 9 / 16);
	const int sy = y + (h - screenH) / 2, sx = x + 12, ox = sx + screenW + gap;
	p.Fill(x, y, w, h, pal::bg);
	PaintCrop(p, sx, sy, screenW, screenH, arts, kFortX + 0.1f, kFortY, 0.6f);
	p.Frame(sx - 1, sy - 1, screenW + 2, screenH + 2, pal::edgeHot);
	p.Fill(ox, sy, otherW, screenH, pal::panel);
	p.Frame(ox - 1, sy - 1, otherW + 2, screenH + 2, pal::edge);
	const float t = static_cast<float>(std::fmod(Seconds(), 3.0) / 3), go = Smooth(0, 0.7f, t);
	const int from = sx + screenW / 3, edge = sx + screenW - 22, other = ox + otherW / 2;
	const int cx = trap ? from + static_cast<int>((edge - from) * go) : from + static_cast<int>((other - from) * go);
	Cursor(p, cx, sy + screenH / 2 - 10);
}

// What the wheel and Space do in each way of the controls, on the land: six seconds, the wheel the first three and Space the rest.
// `zoom`: the wheel zooms and Space goes to the next hero; else the wheel goes from hero to hero and Space shows the whole map.
void PaintWheelPreviewOn(Painter &p, int x, int y, int w, int h, bool zoom, const Arts &arts)
{
	const float t = static_cast<float>(std::fmod(Seconds(), 6.0));
	const bool wheel = t < 3;
	float cx = kFortX, cy = kFortY, share = 0.5f;
	const char *action = nullptr;
	unsigned short vk = VK_SPACE;
	if (zoom && wheel) {
		share = 0.95f - 0.45f * std::sin(t / 3 * 3.14159265f);
		vk = t < 1.5f ? kVkWheelUp : kVkWheelDown;
		action = t < 1.5f ? "Zoom in" : "Zoom out";
	}
	else if (zoom) {
		const float k = Smooth(3.2f, 3.9f, t);
		cx = kFortX + (kArmyX - kFortX) * k;
		cy = kFortY + (kArmyY - kFortY) * k;
		action = "Next hero";
	}
	else if (wheel) {
		if (static_cast<int>(t / 1.5f) % 2 == 1) {
			cx = kArmyX;
			cy = kArmyY;
		}
		vk = kVkWheelDown;
		action = "Next hero";
	}
	else {
		share = t < 3.3f ? 0.5f : 1.0f;
		cx = 0.5f;
		cy = 0.5f;
		if (t < 3.3f) {
			cx = kFortX;
			cy = kFortY;
		}
		action = "Whole map";
	}
	PaintCrop(p, x, y, w, h - kActionH, arts, cx, cy, share);
	ActionLine(p, x, y, w, h, vk, action, wheel ? std::fmod(t, 1.5f) < 0.4f : t < 3.45f);
}

// Alt and a click on a point of the land: the game's own mark for the allies, with who sent it. Nothing comes out when it is off.
void PaintPingPreviewOn(Painter &p, int x, int y, int w, int full, bool off, const Arts &arts)
{
	const int h = full - kActionH;
	const int sw = 300, sh = std::max(100, sw * h / std::max(1, w)), px = sw * 58 / 100, py = sh * 56 / 100;
	static std::vector<uint32_t> ground;
	static int groundH = 0;
	if (groundH != sh) {
		Scene s(arts, sw, sh);
		s.Land([&](float gx, float gy) { return std::abs(gy - sh * 0.9f + gx * 0.25f) / 26; });
		s.Grow(kElm, sw * 90 / 100, sh * 52 / 100, 3);
		s.Grow(kShrub, sw * 6 / 100, sh * 34 / 100, 1);
		s.Light(0.35f);
		ground = std::move(s.px);
		groundH = sh;
	}
	const float t = static_cast<float>(std::fmod(Seconds(), 4.5)), click = 1.3f;
	const bool marked = !off && t > click && t < 4.1f;
	Scene s(arts, sw, sh);
	s.px = ground;
	s.Stand(kMyHero, sw * 27 / 100, sh * 58 / 100, 0x2858e8);
	// Its pictures change every 100 ms, as in the game.
	const int frames = static_cast<int>(arts.art[kMessage].pieces[0].frames.size());
	if (marked && frames) s.Stand(kMessage, px, py, 0, static_cast<int>((t - click) * 10) % frames);
	p.Image(x, y, w, h, s.px.data(), sw, sh);
	if (marked) {
		p.Font(4);
		Label(p, x + w * px / sw - 60, y + (py + arts.art[kMessage].top) * h / sh - 20, 120, 18, Tr("You"));
	}
	const float go = Smooth(0.2f, 1.1f, t);
	Cursor(p, x + w * 40 / 100 + static_cast<int>((w * px / sw - w * 40 / 100) * go), y + h * 86 / 100 + static_cast<int>((h * py / sh - h * 86 / 100) * go));
	ActionLine(p, x, y, w, full, VK_MENU, {}, t > click - 0.15f && t < click + 0.3f);
}
}

void PaintPingPreview(Painter &p, int x, int y, int w, int h, bool off)
{
	if (w <= 0 || h <= 0) return;
	g_movedAt = GetTickCount();
	p.Fill(x, y, w, h, pal::bg);
	if (const std::shared_ptr<const Arts> arts = TakeArts()) PaintPingPreviewOn(p, x, y, w, h, off, *arts);
	p.Frame(x, y, w, h, pal::edge);
}

void PaintWheelPreview(Painter &p, int x, int y, int w, int h, bool zoom)
{
	if (w <= 0 || h <= 0) return;
	g_movedAt = GetTickCount();
	p.Fill(x, y, w, h, pal::bg);
	if (const std::shared_ptr<const Arts> arts = TakeArts()) PaintWheelPreviewOn(p, x, y, w, h, zoom, *arts);
	p.Frame(x, y, w, h, pal::edge);
}

namespace {
}

bool HasPreview(int id) { return KindOf(id) != kNone; }

bool PreviewMoving() { return g_movedAt && GetTickCount() - g_movedAt < 100; }

void PaintPreview(Painter &p, int x, int y, int w, int h, int id, const Values &v)
{
	const Kind kind = KindOf(id);
	if (kind == kNone || w <= 0 || h <= 0) return;
	p.Fill(x, y, w, h, pal::bg);
	const std::shared_ptr<const Arts> arts = TakeArts();
	const Box box = {x, y, w, h};
	if (arts && kind >= kSpeed) {
		g_movedAt = GetTickCount();
		if (kind == kSpeed) PaintSpeed(p, x, y, w, h, *arts, v);
		else if (kind == kScroll) PaintScroll(p, x, y, w, h, *arts, v);
		else if (kind == kZoomSteps) PaintZoomSpeed(p, x, y, w, h, *arts, v);
		else PaintTrap(p, x, y, w, h, *arts, v);
	}
	else if (arts) {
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
