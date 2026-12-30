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
#include "game/chatlog.h"
#include "game/controls.h"
#include "game/minimap.h"
#include "game/routedots.h"
#include "game/viewprefs.h"
#include "game/worldzoom.h"
#include "hooks/displaymode.h"
#include "net/voice.h"
#include "net/voicelogic.h"
#include "ui/chatui_view.h"
#include "ui/desktopart.h"
#include "ui/gamesprites.h"
#include "ui/keycaps.h"
#include "ui/leagueui.h"
#include "ui/loading.h"
#include "ui/voiceui.h"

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
std::atomic<bool> g_asked{false}, g_failed{false};
// When a moving preview was last drawn, for the screen to be painted at its own pace meanwhile.
std::atomic<DWORD> g_movedAt{0};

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
			g_failed = true;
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

// In the place of a preview while its pictures are read, which goes on by itself until they are.
void PaintWaiting(Painter &p, int x, int y, int w, int h)
{
	if (g_failed) return;
	g_movedAt = GetTickCount();
	PaintLoading(p, x, y, w, h);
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
	// Where the objects drawn meanwhile leave their shape, whole and in `shapeColor`, for the line round them.
	std::vector<uint32_t> *shape = nullptr;
	uint32_t shapeColor = 0;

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
				if (shape) (*shape)[where] = 0xff000000u | shapeColor;
			});
		}
	}
	// A tree or a bush, whose leaves go and come back.
	void Grow(ArtId id, int x, int y, int frame)
	{
		const int rows = static_cast<int>(arts.art[id].pieces.back().frames.size()), turn = std::max(1, rows * 2 - 2), at = (frame / 2 + x) % turn;
		Stand(id, x, y, 0, at < rows ? at : turn - at);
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

const Spot kRoad[] = {{620, 560}, {760, 655}, {900, 725}, {1080, 745}, {1260, 705}, {1390, 610}, {1440, 520}, {1400, 420}};
const Spot kLane[] = {{800, 680}, {690, 770}, {610, 850}, {480, 930}, {300, 1010}, {-60, 1090}};

// The ground of the land: the road from one fort to the other, the lane to the village and the trodden earth around them.
void Field(Scene &s)
{
	s.Land([](float x, float y) {
		const auto yard = [&](float cx, float cy, float across) { return std::hypot(x - cx, (y - cy) * 1.5f) / across; };
		return std::min({FromRoad(kRoad, x, y) / 34, FromRoad(kLane, x, y) / 24, yard(400, 460, 340), yard(1300, 330, 300), yard(320, 930, 230)});
	});
}

// The shapes of what is somebody's, in their owner's colour.
struct Shapes {
	std::vector<uint32_t> buildings, soldiers;
};

// A troop, four abreast and as many deep, a little out of line as men on the march are: `stand` gets where each man is and his step.
struct Troop {
	int x, y, deep;
	template <class F> void Each(F &&stand) const
	{
		for (int row = 0; row < 4; row++) {
			for (int col = 0; col < deep; col++) {
				const int k = col * 7 + row * 5;
				stand(x + col * 36 + row * 13 + k % 5 - 2, y + row * 24 + k % 3 - 1, k);
			}
		}
	}
};
const Troop kMyTroop = {880, 680, 7}, kTheirTroop = {1420, 610, 5};
const Spot kRider = {1190, 725};

// A valley with a fort of the player's, the village and the fields that feed it, and their column on the road to an enemy's fort.
void Land(Scene &s, const Values &v, Shapes *shapes = nullptr, bool guarded = true, bool men = true)
{
	const uint32_t mine = ColorOf(v, kMine, 0), hostile = ColorOf(v, kHostile, 3);
	if (shapes) {
		shapes->buildings.assign(s.px.size(), 0);
		shapes->soldiers.assign(s.px.size(), 0);
	}
	const auto own = [&](std::vector<uint32_t> Shapes::*kind, uint32_t color, auto &&paint) {
		s.shape = shapes ? &(shapes->*kind) : nullptr;
		s.shapeColor = color;
		paint();
		s.shape = nullptr;
	};
	const auto troop = [&](ArtId id, const Troop &t, uint32_t color) {
		t.Each([&](int x, int y, int step) { s.Stand(id, x, y, color, step); });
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
	own(&Shapes::buildings, hostile, [&] { s.Stand(kTheirFort, 1300, 330, hostile); });
	own(&Shapes::buildings, mine, [&] { s.Stand(kFort, 400, 430, mine); });
	if (men) own(&Shapes::soldiers, mine, [&] {
		s.Stand(kMySoldier, 402, 352, mine, 4);
		s.Stand(kMySoldier, 474, 372, mine, 9);
		s.Stand(kMyHero, 436, 378, mine);
	});
	s.Grow(kShrub, 850, 560, 4);
	s.Stand(kStones, 1130, 610);
	if (guarded && men) own(&Shapes::soldiers, hostile, [&] { troop(kEnemySoldier, kTheirTroop, hostile); });
	if (men) own(&Shapes::soldiers, mine, [&] {
		troop(kMyWalker, kMyTroop, mine);
		s.Stand(kMyRider, static_cast<int>(kRider.x), static_cast<int>(kRider.y), mine, 3);
	});
	s.Stand(kStubble, 790, 875);
	s.Stand(kWheat, 640, 975);
	s.Stand(kCorn, 940, 975);
	s.Stand(kWheat, 790, 1075);
	s.Stand(kHay, 1040, 900);
	own(&Shapes::buildings, mine, [&] { s.Stand(kVillage, 310, 890, mine); });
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

// From kSpeed on, those drawn anew each time as they move (PaintPreview); the others are a picture (PictureOf).
enum Kind { kNone, kBars, kColors, kOutlines, kTimers, kBadges, kLight, kPanel, kCorner, kWay, kWhole, kScreens, kSpeed, kScroll, kZoomSteps, kTrap, kAway, kCalled, kTalk, kWho, kLoud, kSense, kMicro };

Kind KindOf(int id)
{
	switch (id) {
	case kHealthBars: case kHealthBarHeroes: return kBars;
	case kAllyColors: case kAllyPalette: case kAllySelf: case kAllyAllies: case kAllyEnemies: return kColors;
	case kOwnerOutlines: return kOutlines;
	case kMinimap: case kMinimapRoutes: return kCorner;
	case kUnitRoutes: return kWay;
	case kLiveMap: return kWhole;
	case kRespawnTimers: return kTimers;
	case kChatBadges: return kBadges;
	case kBrightness: return kLight;
	case kGameSpeed: return kSpeed;
	case kScrollSpeed: return kScroll;
	case kZoomSpeed: return kZoomSteps;
	case kTrapMouse: return kTrap;
	case kPauseInBackground: return kAway;
	case kAlertFront: return kCalled;
	case kVoiceMode: return kTalk;
	case kVoiceEnemies: return kWho;
	case kVoiceVolume: return kLoud;
	case kVoiceSensitivity: return kSense;
	case kVoiceMicrophone: case kVoiceTest: return kMicro;
	case kMonitor: case kWindowed: return kScreens;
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
			uint32_t a = 0, r = 0, g = 0, b = 0;
			for (int sy = y0; sy < y1; sy++) {
				for (int sx = x0; sx < x1; sx++) {
					const uint32_t c = px[static_cast<size_t>(sy) * w + sx];
					a += c >> 24;
					r += c >> 16 & 255;
					g += c >> 8 & 255;
					b += c & 255;
				}
			}
			const uint32_t n = static_cast<uint32_t>((y1 - y0) * (x1 - x0));
			out[static_cast<size_t>(y) * toW + x] = (a / n) << 24 | (r / n) << 16 | (g / n) << 8 | b / n;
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

// What of the land shows with the minimap in its corner: the player's column with the enemy before it, both clear of the minimap.
const RECT kCornerView = {740, 400, 1580, 960};
// And for the route: the same column and the gate of the fort it goes to.
const RECT kWayView = {780, 270, 1620, 830};
// The map that land is a part of, in the same pixels: what the minimap shows.
const float kMapX = -1000, kMapY = -680, kMapW = 3600, kMapH = 2400;

// Where the rider goes, by the road: to the gate of the fort, or past it to the village in the north for the way to be seen on the minimap.
UnitRoute RiderWay(bool far_)
{
	UnitRoute way;
	const auto add = [&](float x, float y) {
		UnitRoutePoint at;
		at.x = x;
		at.y = y;
		way.push_back(at);
	};
	add(1225, 712);
	add(1270, 698);
	add(1375, 620);
	add(1425, 535);
	if (far_) {
		add(1530, 440);
		add(1640, 230);
		add(1690, 110);
	}
	else add(1428, 440);
	way.back().stop = true;
	return way;
}

// The dots of a route over a picture, as the match draws them.
void PutWay(std::vector<uint32_t> &px, int w, int h, const UnitRoute &way, RouteDotView view, const Values &v)
{
	const int shows = Number(v.combos, kUnitRoutes, kUnitRoutesWhole);
	if (shows == kUnitRoutesNone) return;
	view.endsOnly = shows == kUnitRoutesEnds;
	const float rim = RouteDotRim(view);
	for (const RouteDot &d : LayRouteDots({way}, view)) {
		const float m = RouteDotReach(d, rim);
		const int left = std::max(0, static_cast<int>(std::floor(d.x - m))), right = std::min(w - 1, static_cast<int>(std::ceil(d.x + m)));
		const int top = std::max(0, static_cast<int>(std::floor(d.y - m))), bottom = std::min(h - 1, static_cast<int>(std::ceil(d.y + m)));
		for (int y = top; y <= bottom; y++) {
			for (int x = left; x <= right; x++) {
				float body = 0, dark = 0;
				RouteDotCover(d, rim, x + 0.5f - d.x, y + 0.5f - d.y, body, dark);
				uint32_t &p = px[static_cast<size_t>(y) * w + x];
				if (body + dark > 0) p = Mix(Mix(p, 0, dark / std::max(0.001f, 1 - body)), kRouteDotRgb, body);
			}
		}
	}
}

// The map's land alone, as the minimap has it: an island, with the roads of the land in it.
uint32_t MapLand(float x, float y)
{
	const float coast = std::pow(std::abs(x - 820) / 1640, 3.0f) + std::pow(std::abs(y - 520) / 1060, 3.0f) + 0.55f * (Noise(x / 420 + 40, y / 420 + 40) - 0.5f) + 0.2f * (Noise(x / 130 + 9, y / 130 + 9) - 0.5f);
	const uint32_t sea = Mix(0x2f7f70, 0x1f5f55, Smooth(1.0f, 1.12f, coast));
	uint32_t c = Mix(0x6b8a30, 0x456a20, Smooth(0.35f, 0.75f, Noise(x / 260 + 5, y / 200 + 5)));
	c = Mix(c, 0xa8965a, 0.75f * Smooth(0.5f, 0.85f, Noise(x / 330 + 70, y / 210 + 30)));
	c = Mix(c, 0x2c4214, 0.4f * Noise(x / 55, y / 45));
	const float road = std::min(FromRoad(kRoad, x, y), FromRoad(kLane, x, y));
	c = Mix(c, 0xc0aa72, 0.8f * (1 - Smooth(20, 46, road)));
	c = Mix(c, 0xb09a62, Smooth(0.9f, 0.96f, coast));
	return Mix(c, sea, Smooth(0.96f, 1.0f, coast));
}

// The minimap over a picture of w x h: the whole map with its marks, as in the game, and the frame of what the picture shows of it.
void PutMinimap(std::vector<uint32_t> &px, int w, int h, const Values &v)
{
	const int mw = w * 36 / 100, mh = static_cast<int>(static_cast<float>(mw) * kMapH / kMapW), gap = std::max(4, w / 60), x0 = w - gap - mw, y0 = h - gap - mh;
	if (mw < 40 || x0 < 4 || y0 < 4) return;
	const auto fill = [&](int l, int t, int r, int b, uint32_t color) {
		for (int y = std::max(t, 0); y < std::min(b, h); y++) std::fill_n(px.begin() + static_cast<ptrdiff_t>(y) * w + std::max(l, 0), std::max(0, std::min(r, w) - std::max(l, 0)), color);
	};
	fill(x0 - 4, y0 - 4, x0 + mw + 4, y0 + mh + 4, 0);
	fill(x0 - 3, y0 - 3, x0 + mw + 3, y0 + mh + 3, 0xa4804a);
	fill(x0 - 1, y0 - 1, x0 + mw + 1, y0 + mh + 1, 0);
	const float each = kMapW / static_cast<float>(mw), unit = std::max(1.0f, static_cast<float>(mw) / 190);
	for (int y = 0; y < mh; y++) {
		for (int x = 0; x < mw; x++) px[static_cast<size_t>(y0 + y) * w + x0 + x] = MapLand(kMapX + (static_cast<float>(x) + 0.5f) * each, kMapY + (static_cast<float>(y) + 0.5f) * each);
	}
	const uint32_t mine = ColorOf(v, kMine, 0), hostile = ColorOf(v, kHostile, 3), nobodys = 0xb4b4b4;
	const auto atX = [&](float x) { return std::round((x - kMapX) / each); };
	const auto atY = [&](float y) { return std::round((y - kMapY) / each); };
	std::vector<uint32_t> places(static_cast<size_t>(mw) * mh);
	const auto lay = [&] {
		for (int y = 0; y < mh; y++) {
			for (int x = 0; x < mw; x++) {
				uint32_t &c = places[static_cast<size_t>(y) * mw + x];
				if (!c) continue;
				uint32_t &p = px[static_cast<size_t>(y0 + y) * w + x0 + x];
				uint32_t out = 0;
				for (int k = 0; k < 24; k += 8) out |= std::min(255u, (c >> k & 255) + (p >> k & 255) * (255 - (c >> 24)) / 255) << k;
				p = out;
				c = 0;
			}
		}
	};
	static const struct {
		float x, y;
		uint8_t kind;
		int whose;
	} kPlaces[] = {
		{-140, 40, kDotVillage, 0}, {860, -180, kDotFort, 0}, {1500, 1230, kDotVillage, 0}, {700, 1290, kDotFort, 0}, {1900, 420, kDotVillage, 0},
		{310, 880, kDotVillage, 1}, {400, 420, kDotFort, 1}, {-420, 640, kDotCity, 1}, {1300, 320, kDotFort, 2}, {2060, 860, kDotCity, 2}, {1760, -60, kDotVillage, 2},
	};
	const auto route = [&](int from, int to, uint32_t color) {
		PutMinimapRoute(places, mw, mh, atX(kPlaces[from].x), atY(kPlaces[from].y), atX(kPlaces[to].x), atY(kPlaces[to].y), unit, color);
	};
	const bool routes = On(v, kMinimapRoutes);
	if (routes) {
		route(5, 6, mine);
		route(6, 7, mine);
	}
	for (const auto &p : kPlaces) PutMinimapMark(places, mw, mh, atX(p.x), atY(p.y), p.kind, unit, p.whose == 1 ? mine : p.whose == 2 ? hostile : nobodys, !p.whose);
	lay();
	// The men: all their rims under all of them.
	const int side = std::max(1, static_cast<int>(std::lround(1.6f * unit)));
	for (int rim = 1; rim >= 0; rim--) {
		const auto man = [&](uint32_t color) {
			return [&, color](int x, int y, int) {
				const int l = x0 + static_cast<int>(atX(static_cast<float>(x))), t = y0 + static_cast<int>(atY(static_cast<float>(y)));
				fill(l - rim, t - rim, l + side + rim, t + side + rim, rim ? 0 : color);
			};
		};
		kMyTroop.Each(man(mine));
		kTheirTroop.Each(man(hostile));
	}
	PutMinimapMark(places, mw, mh, atX(kRider.x), atY(kRider.y), kDotHero, unit, mine);
	lay();
	if (routes) {
		RouteDotView view;
		view.scaleX = view.scaleY = 1 / each;
		view.left = static_cast<float>(x0) - kMapX / each;
		view.top = static_cast<float>(y0) - kMapY / each;
		view.px = kMinimapRoutePx * unit;
		PutWay(px, w, h, RiderWay(true), view, v);
	}
	const auto sides = [&](int out, uint32_t color) {
		const int l = x0 + static_cast<int>(atX(static_cast<float>(kCornerView.left))) - out, t = y0 + static_cast<int>(atY(static_cast<float>(kCornerView.top))) - out;
		const int r = x0 + static_cast<int>(atX(static_cast<float>(kCornerView.right))) + out, b = y0 + static_cast<int>(atY(static_cast<float>(kCornerView.bottom))) + out;
		fill(l, t, r, t + 1, color);
		fill(l, b - 1, r, b, color);
		fill(l, t, l + 1, b, color);
		fill(r - 1, t, r, b, color);
	};
	sides(1, 0);
	sides(-1, 0);
	sides(0, 0xffffff);
}

// `shapes` with their gaps closed, up to twice `reach` wide: grown and shrunk again, as app/shaders/close.hlsl does it in the match.
std::vector<uint32_t> Closed(const std::vector<uint32_t> &shapes, int w, int h, float reach)
{
	const auto at = [w](int x, int y) { return static_cast<size_t>(y) * w + x; };
	std::vector<uint32_t> grown(shapes.size(), 0), out = shapes;
	for (size_t i = 0; i < shapes.size(); i++) grown[i] = shapes[i] >> 24 >= 128 ? 0xff000000u | shapes[i] : 0;
	// `put` over what is within `far` of the edge of the pixels of `from` that are set (or not).
	const auto spread = [&](const std::vector<uint32_t> &from, bool set, float far_, auto &&put) {
		const int n = static_cast<int>(far_);
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				const auto is = [&](int ox, int oy) { return ox < 0 || oy < 0 || ox >= w || oy >= h || (from[at(ox, oy)] != 0) == set; };
				if (!is(x, y) || (is(x - 1, y) && is(x + 1, y) && is(x, y - 1) && is(x, y + 1))) continue;
				for (int dy = -n; dy <= n; dy++) {
					for (int dx = -n; dx <= n; dx++) {
						if (static_cast<float>(dx * dx + dy * dy) <= far_ * far_ && x + dx >= 0 && x + dx < w && y + dy >= 0 && y + dy < h) put(at(x + dx, y + dy), from[at(x, y)]);
					}
				}
			}
		}
	};
	const std::vector<uint32_t> first = grown;
	spread(first, true, reach, [&](size_t i, uint32_t color) { if (!grown[i]) grown[i] = color; });
	std::vector<uint32_t> whole = grown;
	spread(grown, false, reach + 0.5f, [&](size_t i, uint32_t) { whole[i] = 0; });
	for (size_t i = 0; i < out.size(); i++) {
		if (whole[i]) out[i] = whole[i];
	}
	return out;
}

// The line round `shapes` and so much of their colour inside, as app/shaders/army.hlsl draws them in the match: `line` in dots.
void PutShapes(std::vector<uint32_t> &px, int w, int h, const std::vector<uint32_t> &shapes, float line, float tint)
{
	struct Dot {
		float c[3], a;
	};
	const auto sample = [&](float x, float y) {
		const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
		const float fx = x - x0, fy = y - y0;
		Dot d = {};
		for (int k = 0; k < 4; k++) {
			const int sx = std::clamp(x0 + (k & 1), 0, w - 1), sy = std::clamp(y0 + (k >> 1), 0, h - 1);
			const float share = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy) / 255;
			const uint32_t c = shapes[static_cast<size_t>(sy) * w + sx];
			if (!c) continue;
			for (int i = 0; i < 3; i++) d.c[i] += (c >> (16 - 8 * i) & 255) * share;
			d.a += (c >> 24) * share;
		}
		return d;
	};
	const auto over = [](float (&d)[4], const float (&c)[3], float a) {
		for (int i = 0; i < 3; i++) d[i] = c[i] * a + d[i] * (1 - a);
		d[3] = a + d[3] * (1 - a);
	};
	// Only the dots a shape can reach are worked out.
	const int reach = static_cast<int>(std::ceil(line * 1.9f)) + 1;
	std::vector<uint8_t> across(shapes.size(), 0), close(shapes.size(), 0);
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			if (shapes[static_cast<size_t>(y) * w + x]) std::fill_n(&across[static_cast<size_t>(y) * w + std::max(0, x - reach)], std::min(w - 1, x + reach) - std::max(0, x - reach) + 1, uint8_t{1});
		}
	}
	for (int y = 0; y < h; y++) {
		for (int from = std::max(0, y - reach); from <= std::min(h - 1, y + reach); from++) {
			for (int x = 0; x < w; x++) close[static_cast<size_t>(y) * w + x] |= across[static_cast<size_t>(from) * w + x];
		}
	}
	float way[8][2];
	for (int i = 0; i < 8; i++) {
		way[i][0] = std::cos(i * 0.7853982f) * line;
		way[i][1] = std::sin(i * 0.7853982f) * line;
	}
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			if (!close[static_cast<size_t>(y) * w + x]) continue;
			const float fx = static_cast<float>(x), fy = static_cast<float>(y);
			const Dot here = sample(fx, fy);
			Dot sum = here;
			float by = here.a, beyond = 0;
			for (int i = 0; i < 8; i++) {
				const float wayX = way[i][0], wayY = way[i][1];
				const Dot a = sample(fx + wayX, fy + wayY);
				for (int k = 0; k < 3; k++) sum.c[k] += a.c[k];
				sum.a += a.a;
				by = std::max(by, a.a);
				beyond = std::max(beyond, sample(fx + wayX * 1.9f, fy + wayY * 1.9f).a);
			}
			if (by <= 0 && beyond <= 0) continue;
			const float whole = std::max(sum.a, 0.001f), color[3] = {sum.c[0] / whole, sum.c[1] / whole, sum.c[2] / whole}, black[3] = {};
			float d[4] = {};
			over(d, black, 0.3f * std::min(1.0f, beyond * 1.5f) * (1 - by));
			over(d, color, std::min(1.0f, by * 1.5f) * (1 - here.a));
			over(d, color, here.a * tint);
			uint32_t &to = px[static_cast<size_t>(y) * w + x], out = 0;
			for (int i = 0; i < 3; i++) out |= static_cast<uint32_t>(std::clamp(d[i] * 255 + (to >> (16 - 8 * i) & 255) * (1 - d[3]), 0.0f, 255.0f)) << (16 - 8 * i);
			to = out;
		}
	}
}

// The match's chat, by the hand that draws it there: the lines just said, over the land.
void PutChat(std::vector<uint32_t> &px, int w, int h, float scale, const Values &v)
{
	const struct { uint32_t atMs; const char *name, *text; uint32_t color; LeagueTier tier; } kSaid[] = {
		{4000, "Maximus", "gl hf", ColorOf(v, kMine, 0), LeagueTier::Centurion},
		{7000, "Hannibal", "gl hf", ColorOf(v, kHostile, 3), LeagueTier::Imperator},
		{1874000, "Hannibal", "gg", ColorOf(v, kHostile, 3), LeagueTier::Imperator},
		{1876000, "Maximus", "gg wp", ColorOf(v, kMine, 0), LeagueTier::Centurion},
	};
	chatui::View chat;
	for (const auto &said : kSaid) {
		chatui::Line l;
		l.clock = ChatClock(said.atMs);
		l.name = said.name;
		l.text = said.text;
		l.color = RGB(said.color >> 16 & 255, said.color >> 8 & 255, said.color & 255);
		if (On(v, kChatBadges)) {
			l.badge.kind = LeagueBadgeKind::Rank;
			l.badge.tier = said.tier;
			l.badge.division = 1;
		}
		chat.lines.push_back(l);
	}
	chat.scale = scale;
	chat.left = static_cast<int>(6 * scale);
	// The room it leaves for the bar to type in falls outside.
	chat.bottom = h + static_cast<int>((chatui::IdleRoom() - 10) * scale);
	chatui::Painted painted;
	chatui::PaintChat(px.data(), w, h, chat, painted);
}

struct Picture {
	std::vector<int> made;
	int w = 0, h = 0;
	// How tall the scene was before it was made to fit.
	int sceneH = 0;
	std::vector<uint32_t> px;
};

// The land as the original game's strategic map has it: a coarse picture with a dot of its player's colour for each man.
void AsOldMap(std::vector<uint32_t> &px, const Values &v)
{
	const int each = 4, sw = kLandW / each, sh = kLandH / each;
	const std::vector<uint32_t> coarse = Shrink(px, kLandW, kLandH, sw, sh);
	for (int y = 0; y < kLandH; y++) {
		for (int x = 0; x < kLandW; x++) px[static_cast<size_t>(y) * kLandW + x] = coarse[static_cast<size_t>(y / each) * sw + x / each];
	}
	const auto dots = [&](uint32_t color) {
		return [&, color](int x, int y, int) {
			for (int k = 0; k < 14 * 14; k++) {
				const int at = x + k % 14, down = y + k / 14;
				if (at >= 0 && at < kLandW && down >= 0 && down < kLandH) px[static_cast<size_t>(down) * kLandW + at] = color;
			}
		};
	};
	kMyTroop.Each(dots(ColorOf(v, kMine, 0)));
	kTheirTroop.Each(dots(ColorOf(v, kHostile, 3)));
}

// The scene of that kind, drawn again only when an option of it or the step of its units changes: the screen is painted every frame.
const Picture &PictureOf(const Arts &arts, Kind kind, int dotsW, int dotsH, float scale, const Values &v)
{
	static Picture last;
	const bool afar = kind == kOutlines || kind == kPanel || kind == kBadges || kind == kCorner || kind == kWay || kind == kWhole;
	int w = afar ? kLandW : SceneWidth(kind, dotsW), h = afar ? kLandH : std::max(1, w * dotsH / dotsW);
	const bool moving = kind == kBars || kind == kLight || kind == kColors || kind == kTimers;
	const int frame = moving ? static_cast<int>(GetTickCount() / 110) : 0;
	const std::vector<int> made = {kind, dotsW, dotsH, frame, Number(v.combos, kHealthBars, 0), On(v, kHealthBarHeroes), On(v, kOwnerOutlines), On(v, kMinimap), On(v, kMinimapRoutes), On(v, kLiveMap), Number(v.combos, kUnitRoutes, 0), On(v, kChatBadges), On(v, kAllyColors),
		Number(v.combos, kAllySelf, 0), Number(v.combos, kAllyAllies, 0), Number(v.combos, kAllyEnemies, 0)};
	if (last.made == made) return last;
	Scene s(arts, w, h);
	const int foot = std::max(40, 40 * w / dotsW);
	std::vector<uint32_t> whole;
	Shapes shapes;
	const bool outlined = kind == kOutlines && On(v, kOwnerOutlines);
	const int wholeW = w, wholeH = h;
	const RECT &view = kind == kWay ? kWayView : kCornerView;
	switch (kind) {
	case kBars: case kLight: Armies(s, v, kThree, kind == kBars, foot, frame); break;
	case kColors: Armies(s, v, kFour, false, foot, frame); break;
	case kOutlines: case kPanel: case kBadges:
		s.px = arts.field;
		Land(s, v, outlined ? &shapes : nullptr);
		s.px = Middle(s.px, w, h, dotsW, dotsH);
		break;
	case kCorner: case kWay:
		s.px = arts.field;
		Land(s, v, nullptr, kind == kCorner);
		whole = s.px;
		w = view.right - view.left;
		h = view.bottom - view.top;
		s.px.resize(static_cast<size_t>(w) * h);
		for (int y = 0; y < h; y++) std::copy_n(whole.data() + static_cast<size_t>(view.top + y) * kLandW + view.left, w, s.px.data() + static_cast<size_t>(y) * w);
		s.px = Middle(s.px, w, h, dotsW, dotsH);
		break;
	case kWhole:
		// All of it, stretched to the box.
		s.px = arts.field;
		Land(s, v, nullptr, true, On(v, kLiveMap));
		if (!On(v, kLiveMap)) AsOldMap(s.px, v);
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
	const float dots = scale * last.w / dotsW;
	const auto put = [&](const std::vector<uint32_t> &of, float line, float tint) {
		int cw = wholeW, ch = wholeH;
		std::vector<uint32_t> cut = Middle(of, cw, ch, dotsW, dotsH);
		if (shrink) cut = Shrink(cut, cw, ch, dotsW, dotsH);
		// Only the buildings have none of their colour inside.
		if (tint <= 0) cut = Closed(cut, last.w, last.h, std::max(1.5f, kWorldCloseGaps * last.w / w));
		PutShapes(last.px, last.w, last.h, cut, line * std::max(dots, 0.75f), tint);
	};
	if (outlined) {
		put(shapes.buildings, kWorldBuildingLine, 0);
		put(shapes.soldiers, kWorldArmyLine, kWorldArmyTint);
	}
	if (kind == kBadges) PutChat(last.px, last.w, last.h, dots, v);
	if (kind == kCorner || kind == kWay) {
		RouteDotView at;
		at.scaleX = at.scaleY = static_cast<float>(last.w) / w;
		at.left = -static_cast<float>(view.left + (view.right - view.left - w) / 2) * at.scaleX;
		at.top = -static_cast<float>(view.top + (view.bottom - view.top - h) / 2) * at.scaleY;
		at.px = std::max(dots, 0.75f);
		PutWay(last.px, last.w, last.h, RiderWay(kind == kCorner), at, v);
	}
	if (kind == kCorner && On(v, kMinimap)) PutMinimap(last.px, last.w, last.h, v);
	return last;
}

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
	Land(s, Values());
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

// The game's own arrow with its tip at (x, y), as large as the game shows it beside the rest of the screen; or the system's, out of the game.
void Cursor(Painter &p, int x, int y, bool outside = false)
{
	static const HCURSOR system = LoadCursor(nullptr, IDC_ARROW), own = LoadCursorA(GetModuleHandleA(nullptr), "IDC_DEFAULT");
	const HCURSOR arrow = own && !outside ? own : system;
	const RECT r = p.R(x, y, 32, 32);
	DrawIconEx(p.dc, r.left, r.top, arrow, r.right - r.left, r.bottom - r.top, 0, nullptr, DI_NORMAL);
}

// Where the camera looks at the two heroes of the land: in the fort and with the column.
const float kFortX = 0.25f, kFortY = 0.39f, kArmyX = 0.61f, kArmyY = 0.64f;

// Soldiers walking along a road, after `t` seconds of a game at its normal pace.
void PaintWalkers(Painter &p, int x, int y, int w, int h, const Arts &arts, double t)
{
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
	const int frames = static_cast<int>(arts.art[kMyWalker].pieces[0].frames.size()), step = static_cast<int>(t * 60 * 15 / 42);
	// They start inside the picture: from outside, its first seconds would be an empty road.
	const int span = sw + 260, shift = static_cast<int>(std::fmod(t * 60 + 150, span));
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

// The game's pace, as fast as the slider makes it.
void PaintSpeed(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	const int value = Number(v.scrolls, kGameSpeed, 50), percent = (value * 0x8fd / 100 + 700) / 10;
	// The time goes on from where it was when the slider moves, so the soldiers only change pace.
	static double t = 0;
	static double last = Seconds();
	const double now = Seconds();
	t += std::min(now - last, 0.1) * percent / 100;
	last = now;
	PaintWalkers(p, x, y, w, h, arts, t);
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

// A picture made for the box it goes in, kept for the next frame.
void PaintMade(Painter &p, int x, int y, int w, int h, std::vector<uint32_t> (*make)(int, int))
{
	struct Made {
		std::vector<uint32_t> (*make)(int, int);
		int w, h;
		std::vector<uint32_t> px;
	};
	static std::vector<Made> kept;
	const RECT dots = p.R(x, y, w, h);
	const int dw = std::max(1, static_cast<int>(dots.right - dots.left)), dh = std::max(1, static_cast<int>(dots.bottom - dots.top));
	auto it = std::find_if(kept.begin(), kept.end(), [&](const Made &m) { return m.make == make && m.w == dw && m.h == dh; });
	if (it == kept.end()) {
		if (kept.size() >= 12) kept.erase(kept.begin());
		kept.push_back({make, dw, dh, make(dw, dh)});
		it = kept.end() - 1;
	}
	p.Image(x, y, w, h, it->px.data(), dw, dh);
}

const int kScreenRim = 3, kScreenStand = 16;

// A monitor on its stand around the box of its picture.
void ScreenBody(Painter &p, int x, int y, int w, int h)
{
	const COLORREF body = RGB(58, 54, 50);
	p.Fill(x - kScreenRim, y - kScreenRim, w + 2 * kScreenRim, h + 2 * kScreenRim, body);
	p.Fill(x + w / 2 - 7, y + h + kScreenRim, 14, kScreenStand - kScreenRim - 3, body);
	p.Fill(x + w / 2 - 26, y + h + kScreenStand - 3, 52, 3, body);
}

// The largest screen of 16:9 that fits in the box, in its middle.
Box OneScreen(int x, int y, int w, int h)
{
	const int sw = std::min(w - 32, (h - 20 - kScreenStand) * 16 / 9), sh = sw * 9 / 16;
	return {x + (w - sw) / 2, y + (h - sh - kScreenStand) / 2, sw, sh};
}

// Each monitor where it stands on the desktop, with its number of the list, and the game on the chosen one: filling it or in a window.
void PaintScreens(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	static std::vector<RECT> screens;
	static DWORD readAt = 0;
	if (screens.empty() || GetTickCount() - readAt > 1000) {
		screens = DisplayMonitorRects();
		readAt = GetTickCount();
	}
	if (screens.empty()) return;
	const int count = static_cast<int>(screens.size()), picked = Number(v.combos, kMonitor, 0), chosen = picked >= 0 && picked < count ? picked : 0;
	RECT all = screens[0];
	for (const RECT &r : screens) UnionRect(&all, &all, &r);
	const float acrossAll = static_cast<float>(all.right - all.left), downAll = static_cast<float>(all.bottom - all.top);
	// Room between them for their stands when one is above another.
	bool stacked = false;
	for (const RECT &a : screens) stacked = stacked || std::any_of(screens.begin(), screens.end(), [&a](const RECT &b) { return b.top >= a.bottom; });
	const int margin = 12, inset = stacked ? 20 : 8;
	const float each = std::min((w - 2 * margin) / acrossAll, (h - 2 * margin - kScreenStand) / downAll);
	const float left = x + (w - acrossAll * each) / 2, top = y + (h - kScreenStand - downAll * each) / 2;
	for (int i = 0; i < count; i++) {
		const RECT &r = screens[i];
		const float across = (r.right - r.left) * each, down = (r.bottom - r.top) * each, share = std::max(0.3f, 1 - 2 * inset / std::max(1.0f, across));
		Box b = {static_cast<int>(left + (r.left - all.left) * each + across * (1 - share) / 2), static_cast<int>(top + (r.top - all.top) * each + down * (1 - share) / 2),
			static_cast<int>(across * share), static_cast<int>(down * share)};
		if (count == 1) b = OneScreen(x, y, w, h);
		if (b.w < 8 || b.h < 8) continue;
		ScreenBody(p, b.x, b.y, b.w, b.h);
		if (count > 1 && i == chosen) p.Fill(b.x - kScreenRim, b.y - kScreenRim, b.w + 2 * kScreenRim, b.h + 2 * kScreenRim, pal::red);
		const bool windowed = On(v, kWindowed);
		if (i != chosen || windowed) PaintMade(p, b.x, b.y, b.w, b.h, &DesktopPicture);
		if (i == chosen && !windowed) PaintCrop(p, b.x, b.y, b.w, b.h, arts, kFortX + 0.1f, kFortY, 0.6f);
		else if (i == chosen) {
			const int bar = std::max(5, b.h / 16), gw = b.w * 62 / 100, gh = b.h * 62 / 100, gx = b.x + (b.w - gw) / 2, gy = b.y + (b.h * 89 / 100 - gh - bar) / 2 + bar;
			p.Fill(gx - 1, gy - bar - 1, gw + 2, gh + bar + 2, RGB(40, 40, 44));
			p.Fill(gx, gy - bar, gw, bar, RGB(0xe9, 0xee, 0xf5));
			p.Fill(gx + gw - bar, gy - bar + bar / 4, bar / 2 + 1, bar / 2 + 1, RGB(0xd9, 0x53, 0x4f));
			PaintCrop(p, gx, gy, gw, gh, arts, kFortX + 0.1f, kFortY, 0.6f);
		}
		if (count == 1) continue;
		// On a plate: over the pictures alone the number is hard to read.
		const int plate = std::min(38, b.h / 2);
		p.Fill(b.x + (b.w - plate) / 2, b.y + (b.h - plate) / 2, plate, plate, i == chosen ? pal::red : RGB(0x12, 0x11, 0x10));
		p.Font(1);
		p.Text(b.x + (b.w - plate) / 2, b.y + (b.h - plate) / 2, plate, plate, std::to_string(i + 1), pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
}

// Another program comes over the game for a while: the game stops until it goes, or plays on behind it.
void PaintAway(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	const Box b = OneScreen(x, y, w, h);
	const float at = static_cast<float>(std::fmod(Seconds(), 6.0));
	const float over = Smooth(1.6f, 2.0f, at) - Smooth(5.2f, 5.6f, at);
	const bool stopped = On(v, kPauseInBackground) && at > 1.6f && at < 5.6f;
	static double t = 0;
	static double last = Seconds();
	const double now = Seconds();
	if (!stopped) t += std::min(now - last, 0.1);
	last = now;
	ScreenBody(p, b.x, b.y, b.w, b.h);
	PaintWalkers(p, b.x, b.y, b.w, b.h, arts, t);
	const RECT box = p.R(b.x, b.y, b.w, b.h);
	const int kept = SaveDC(p.dc);
	IntersectClipRect(p.dc, box.left, box.top, box.right, box.bottom);
	if (over > 0) {
		const int pw = b.w * 52 / 100, ph = b.h * 52 / 100, px = b.x + b.w - pw - b.w * 5 / 100, up = b.y + b.h * 6 / 100;
		const int py = up + static_cast<int>((b.y + b.h - up) * (1 - over));
		p.Fill(px - 1, py - 1, pw + 2, ph + 2, RGB(40, 40, 44));
		PaintMade(p, px, py, pw, ph, &ProgramPicture);
	}
	if (stopped) {
		const int high = std::max(14, b.h / 6), wide = high / 3, bx = b.x + b.w * 8 / 100, by = b.y + b.h * 8 / 100;
		p.Fill(bx - 7, by - 7, wide * 3 + 14, high + 14, RGB(0x12, 0x11, 0x10));
		for (int i = 0; i < 2; i++) p.Fill(bx + i * wide * 2, by, wide, high, pal::text);
	}
	RestoreDC(p.dc, kept);
}

// A match is found while the player is in another program: the game opens over it, or only blinks in the bar.
void PaintCalled(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	const Box b = OneScreen(x, y, w, h);
	const float at = static_cast<float>(std::fmod(Seconds(), 5.0));
	const bool found = at > 1.4f;
	ScreenBody(p, b.x, b.y, b.w, b.h);
	PaintMade(p, b.x, b.y, b.w, b.h, &DesktopPicture);
	// Its button in the bar, after those of the other programs.
	const int bar = b.h / 9, side = std::max(5, b.w * 11 / 320), bx = b.x + b.w * 210 / 320, by = b.y + b.h - bar + (bar - side) / 2;
	if (found && !On(v, kAlertFront) && static_cast<int>(at * 2.5f) % 2) p.Fill(bx - 3, b.y + b.h - bar, side + 6, bar, RGB(0xf2, 0xa3, 0x3c));
	p.Fill(bx, by, side, side, pal::red);
	const float open = On(v, kAlertFront) ? Smooth(1.4f, 1.75f, at) : 0;
	if (open <= 0) return;
	const float grown = 0.35f + 0.65f * open;
	const int gw = static_cast<int>(b.w * grown), gh = static_cast<int>(b.h * grown), gx = b.x + (b.w - gw) / 2, gy = b.y + (b.h - gh) / 2;
	PaintCrop(p, gx, gy, gw, gh, arts, kFortX + 0.1f, kFortY, 0.6f);
	if (open < 1) return;
	p.Font(1);
	Label(p, b.x, b.y + b.h / 8, b.w, 26, Tr("Match found"));
}

// The game's screen and another beside it with the desktop, the cursor going to the edge: kept in the game, or gone to the other.
void PaintTrap(Painter &p, int x, int y, int w, int h, const Arts &arts, const Values &v)
{
	const bool trap = On(v, kTrapMouse);
	const int gap = 14, screenW = (w - gap - 24) / 2, screenH = std::min(h - 24 - kScreenStand, screenW * 9 / 16);
	const int sy = y + (h - screenH - kScreenStand) / 2, sx = x + 12, ox = sx + screenW + gap;
	p.Fill(x, y, w, h, pal::bg);
	for (const int left : {sx, ox}) ScreenBody(p, left, sy, screenW, screenH);
	PaintCrop(p, sx, sy, screenW, screenH, arts, kFortX + 0.1f, kFortY, 0.6f);
	PaintMade(p, ox, sy, screenW, screenH, &DesktopPicture);
	const float t = static_cast<float>(std::fmod(Seconds(), 3.0) / 3), go = Smooth(0, 0.7f, t);
	const int from = sx + screenW / 3, edge = sx + screenW - 22, other = ox + screenW * 2 / 5;
	const int cx = trap ? from + static_cast<int>((edge - from) * go) : from + static_cast<int>((other - from) * go);
	Cursor(p, cx, sy + screenH / 2 - 10, cx >= sx + screenW);
}

// A voice, 0 to 100, going up and down with its words; `loud` is how high they reach.
int VoiceAt(double t, int loud)
{
	const double word = std::fabs(std::sin(t * 5.3)) * 0.65 + std::fabs(std::sin(t * 13.7 + 1)) * 0.35;
	return static_cast<int>(loud * (0.35 + 0.65 * word));
}

const int kHeardMs = 60;

// How loud the player has been while trying the microphone, the newest first, one each kHeardMs.
const std::vector<int> &Heard(const Values &v)
{
	static std::vector<int> heard(160);
	static double at = 0;
	const double now = Seconds();
	if (now - at > 1) std::fill(heard.begin(), heard.end(), 0);
	if (now - at >= kHeardMs / 1000.0) {
		std::copy_backward(heard.begin(), heard.end() - 1, heard.end());
		heard[0] = v.voiceTest && !VoiceMicrophoneFailed() ? std::clamp(VoiceTestLoudness(), 0, 100) : 0;
		at = now;
	}
	return heard;
}

// What the microphone hears going by, with the line it has to reach to be sent, and in red what goes out: the player's own voice while
// they try it, else the noise around and somebody talking low and then loud.
void PaintSense(Painter &p, int x, int y, int w, int h, const Values &v)
{
	const int threshold = voice::Threshold(Number(v.scrolls, kVoiceSensitivity, 50)), each = 6, count = (w - 20) / each;
	// Before the first one shown, those that may still be keeping it open.
	const int lead = static_cast<int>(voice::Gate::kHangMs) / kHeardMs + 2;
	const int64_t last = static_cast<int64_t>(Seconds() * 1000 / kHeardMs) + count + lead;
	const int top = y + 52, tall = h - 52 - 12;
	const std::vector<int> &own = Heard(v);
	const auto heard = [&](int ago) {
		if (v.voiceTest) return ago < static_cast<int>(own.size()) ? own[ago] : 0;
		const int64_t i = last - ago;
		const double t = i * kHeardMs / 1000.0, at = std::fmod(t, 7.0);
		const int noise = 8 + static_cast<int>(9 * Noise(static_cast<float>(i % 4096) * 0.9f, 3));
		return std::max(noise, at < 2 ? VoiceAt(t, 48) : at > 3.4 && at < 5.6 ? VoiceAt(t, 88) : 0);
	};
	voice::Gate gate;
	bool sent = false;
	for (int ago = count + lead - 1; ago >= 0; ago--) {
		const int loudness = heard(ago), k = count - 1 - ago, high = std::max(2, tall * loudness / 100);
		sent = gate.Step(loudness, threshold, static_cast<uint32_t>((count + lead - ago) * kHeardMs));
		if (k >= 0) p.Fill(x + 10 + k * each, top + tall - high, each - 2, high, sent ? pal::red : pal::textDim);
	}
	p.Fill(x + 6, top + tall - tall * threshold / 100, w - 12, 2, pal::text);
	if (!sent) return;
	const VoiceSpeaker you = {Tr("You"), ColorOf(v, kMine, 0), false, false, heard(0)};
	PaintVoiceRow(p, x + 8, y + 8, VoiceRowWidth(p, you), you);
}

bool InMicrophone(double x, double y)
{
	const double dx = std::fabs(x - 0.5);
	// The head, round at both ends.
	const double end = y < 0.23 ? 0.23 - y : y > 0.45 ? y - 0.45 : 0;
	if (dx * dx + end * end <= 0.15 * 0.15) return true;
	// The arm under it, the foot and the base.
	const double r = std::sqrt(dx * dx + (y - 0.45) * (y - 0.45));
	if (y >= 0.45 && r >= 0.21 && r <= 0.27) return true;
	return (dx <= 0.03 && y >= 0.7 && y <= 0.9) || (dx <= 0.17 && y >= 0.87 && y <= 0.93);
}

// The microphone and the loudspeaker, and between them what it hears, which only moves while the player is trying it: in red what the others
// would hear.
void PaintMicro(Painter &p, int x, int y, int w, int h, const Values &v)
{
	const int count = 18, lead = static_cast<int>(voice::Gate::kHangMs) / kHeardMs + 2;
	const bool failed = v.voiceTest && VoiceMicrophoneFailed();
	const std::vector<int> &heard = Heard(v);
	const int size = std::min({h * 50 / 100, w * 26 / 100, 110}), cy = y + h / 2, gap = 14;
	const int left = x + w * 6 / 100, right = x + w - w * 6 / 100 - size, from = left + size + gap, room = right - gap - from;
	const int threshold = Number(v.combos, kVoiceMode, 1) == 2 ? voice::Threshold(Number(v.scrolls, kVoiceSensitivity, 50)) : 1;
	voice::Gate gate;
	int out = 0;
	for (int i = count + lead - 1; i >= 0; i--) {
		const bool sent = gate.Step(heard[i], threshold, static_cast<uint32_t>((count + lead - i) * kHeardMs));
		if (i == count - 1) out = sent ? heard[i] : 0;
		if (i >= count) continue;
		const int tall = std::max(3, h * 45 / 100 * heard[i] / 100);
		p.Fill(from + room * i / count, cy - tall / 2, std::max(2, room / count - 2), tall, sent && heard[i] ? pal::red : pal::textDim);
	}
	const COLORREF ink = failed ? pal::redText : v.voiceTest ? pal::text : pal::textDim;
	p.Shape(left, cy - size / 2, size, size, InMicrophone, ink);
	PaintVoiceIcon(p, right, cy, failed ? VoiceMark::Muted : v.voiceTest ? VoiceMark::Talking : VoiceMark::Idle, ink, out, size);
}

// A line across what is turned off.
bool InSlash(double x, double y) { return x + y >= 0.3 && x + y <= 1.7 && std::fabs(x - y) <= 0.05; }
bool AroundSlash(double x, double y) { return std::fabs(x - y) <= 0.12; }

// One of the `N` waves of a voice, which goes out from the middle of the left side, or of the right one.
template <int I, int N, bool Left> bool InWave(double x, double y)
{
	const double dx = Left ? 1 - x : x, dy = (y - 0.5) * 0.85, radius = (I + 1) / (N + 0.5);
	return std::fabs(std::sqrt(dx * dx + dy * dy) - radius) <= 0.16 / N && std::fabs(dy) <= dx * 0.47;
}

COLORREF Mix(COLORREF a, COLORREF b, double k)
{
	const auto one = [&](int from, int to) { return static_cast<int>(from + (to - from) * k); };
	return RGB(one(GetRValue(a), GetRValue(b)), one(GetGValue(a), GetGValue(b)), one(GetBValue(a), GetBValue(b)));
}

void PaintMicrophone(Painter &p, int cx, int cy, int size, bool on, COLORREF ink)
{
	p.Shape(cx - size / 2, cy - size / 2, size, size, InMicrophone, ink);
	if (on) return;
	p.Shape(cx - size / 2, cy - size / 2, size, size, AroundSlash, pal::bg);
	p.Shape(cx - size / 2, cy - size / 2, size, size, InSlash, pal::redText);
}

// Three waves out of (x, cy), to `reach` from it.
template <bool Left> void PaintWaves(Painter &p, int x, int cy, int reach, double t, COLORREF ink)
{
	bool (*const kWaves[])(double, double) = {InWave<0, 3, Left>, InWave<1, 3, Left>, InWave<2, 3, Left>};
	const int h = reach * 85 / 100;
	for (int i = 0; i < 3; i++) p.Shape(Left ? x - reach : x, cy - h / 2, reach, h, kWaves[i], Mix(pal::bg, ink, VoiceAt(t - i * 0.12, 100) / 100.0));
}

// When the player is heard: while the key is held, or always until the key turns the microphone off.
void PaintTalk(Painter &p, int x, int y, int w, int h, const Values &v)
{
	const int mode = Number(v.combos, kVoiceMode, 1), size = std::min(h * 50 / 100, 130), cy = y + h / 2;
	const ControlKey key = ControlsModKey(kModKeyVoice);
	const double t = Seconds(), at = std::fmod(t, 6.0);
	const bool held = mode == 1, keyed = mode != 0 && key.vk;
	const bool pressed = keyed && (held ? at > 1.2 && at < 4.8 : (at > 3 && at < 3.3) || (at > 5.6 && at < 5.9));
	const bool on = mode != 0 && (held ? pressed || !key.vk : at < 3.1 || at > 5.7);
	int cx = x + w / 2;
	if (keyed) {
		const std::string label = ControlsKeyLabel(key);
		const int capH = std::min(h * 26 / 100, 64), room = w * 38 / 100;
		p.Font(2);
		if (p.TextWidth(label) + 28 > room) p.Font(4);
		const int capW = std::clamp(p.TextWidth(label) + 28, capH, room), left = x + w * 27 / 100 - capW / 2, top = cy - capH / 2, lip = 5;
		p.RoundRect(left, top + lip, capW, capH, 9, pal::hairline);
		const int down = pressed ? lip - 1 : 0;
		p.RoundBox(left, top + down, capW, capH, 9, pressed ? pal::redText : pal::edgeHot, pal::raised);
		p.Text(left + 4, top + down, capW - 8, capH, label, pressed ? pal::redText : pal::text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		cx = x + w * 70 / 100;
	}
	PaintMicrophone(p, cx, cy, size, on, on ? pal::red : pal::textDim);
	if (!on) return;
	const int reach = std::min(size * 78 / 100, x + w - cx - 8), from = size * 20 / 100;
	PaintWaves<false>(p, cx + from, cy - size * 16 / 100, reach - from, t, pal::red);
	PaintWaves<true>(p, cx - from, cy - size * 16 / 100, reach - from, t, pal::red);
}

bool InPerson(double x, double y)
{
	const double dx = x - 0.5, head = y - 0.27, body = (y - 0.95) / 0.42;
	return dx * dx + head * head <= 0.2 * 0.2 || (y <= 0.95 && dx * dx / (0.38 * 0.38) + body * body <= 1);
}

// Who hears the player in a match: their team, and the enemies only if so chosen.
void PaintWho(Painter &p, int x, int y, int w, int h, const Values &v)
{
	const double t = Seconds();
	const int size = std::min(h * 46 / 100, 120), cy = y + h / 2, mic = x + w * 15 / 100;
	PaintMicrophone(p, mic, cy, size, true, pal::red);
	const int left = x + w * 40 / 100, right = x + w - w * 5 / 100, from = mic + size * 20 / 100;
	PaintWaves<false>(p, from, cy - size * 16 / 100, left - 10 - from, t, pal::red);
	const int rowH = std::min(h * 32 / 100, 72), gap = 12, person = std::min(rowH * 48 / 100, (right - left) / 7);
	const struct { Side side; int player; const char *name; bool hears; } rows[] = {
		{kAllied, 1, "Allies", true}, {kHostile, 3, "Enemies", Number(v.combos, kVoiceEnemies, 0) == 1}};
	int top = cy - gap / 2 - rowH;
	for (const auto &row : rows) {
		const uint32_t c = ColorOf(v, row.side, row.player);
		const COLORREF own = RGB(c >> 16 & 255, c >> 8 & 255, c & 255);
		p.Fill(left, top, right - left, rowH, pal::panel);
		p.Frame(left, top, right - left, rowH, row.hears ? pal::edgeHot : pal::hairline);
		p.Fill(left, top, 4, rowH, own);
		for (int i = 0; i < 3; i++) p.Shape(left + 14 + i * (person + 2), top + rowH * 10 / 100, person, person, InPerson, own);
		p.Font(4);
		p.Text(left + 14, top + rowH * 60 / 100, right - left - 24, rowH * 34 / 100, row.name, row.hears ? pal::text : pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		const int icon = rowH * 58 / 100;
		PaintVoiceIcon(p, right - icon - 10, top + rowH / 2, row.hears ? VoiceMark::Talking : VoiceMark::Muted, row.hears ? pal::text : pal::redText, VoiceAt(t, 90), icon);
		top += rowH + gap;
	}
}

// How far the voices of the others reach the player.
void PaintLoud(Painter &p, int x, int y, int w, int h, const Values &v)
{
	constexpr int kCount = 7;
	static bool (*const kWaves[kCount])(double, double) = {InWave<0, kCount, false>, InWave<1, kCount, false>, InWave<2, kCount, false>,
		InWave<3, kCount, false>, InWave<4, kCount, false>, InWave<5, kCount, false>, InWave<6, kCount, false>};
	const int volume = std::clamp(Number(v.scrolls, kVoiceVolume, 50), 0, 100), size = std::min(h * 52 / 100, 140), cy = y + h / 2;
	const int left = x + w * 7 / 100, from = left + size * 42 / 100, reach = x + w - w * 6 / 100 - from, tall = std::min(reach * 85 / 100, h * 92 / 100);
	PaintVoiceIcon(p, left, cy, volume ? VoiceMark::Talking : VoiceMark::Muted, volume ? pal::text : pal::redText, 0, size);
	if (!volume) return;
	const double t = Seconds(), heard = volume * kCount / 100.0;
	for (int i = 0; i < kCount; i++) {
		const double share = std::clamp(heard - i, 0.0, 1.0);
		p.Shape(from, cy - tall / 2, reach, tall, kWaves[i], Mix(pal::hairline, pal::text, share * (0.3 + 0.7 * VoiceAt(t - i * 0.09, 100) / 100)));
	}
}

// What the wheel and Space do in each way of the controls, on the land: six seconds, the wheel the first three and Space the rest.
// `modern`: the wheel zooms and Space goes to the next hero; else the wheel goes from hero to hero and Space opens the strategic map.
void PaintWayPreviewOn(Painter &p, int x, int y, int w, int h, bool modern, const Arts &arts)
{
	const float t = static_cast<float>(std::fmod(Seconds(), 6.0));
	const bool wheel = t < 3;
	float cx = kFortX, cy = kFortY, share = 0.5f;
	const char *action = nullptr;
	unsigned short vk = VK_SPACE;
	if (modern && wheel) {
		share = 0.95f - 0.45f * std::sin(t / 3 * 3.14159265f);
		vk = t < 1.5f ? kVkWheelUp : kVkWheelDown;
		action = t < 1.5f ? "Zoom in" : "Zoom out";
	}
	else if (modern) {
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
		action = "Strategic map";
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
	else PaintWaiting(p, x, y, w, h);
	p.Frame(x, y, w, h, pal::edge);
}

void PaintWayPreview(Painter &p, int x, int y, int w, int h, bool modern)
{
	if (w <= 0 || h <= 0) return;
	g_movedAt = GetTickCount();
	p.Fill(x, y, w, h, pal::bg);
	if (const std::shared_ptr<const Arts> arts = TakeArts()) PaintWayPreviewOn(p, x, y, w, h, modern, *arts);
	else PaintWaiting(p, x, y, w, h);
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
	// Those of the voice chat need none of the game's pictures.
	const bool drawn = kind >= kTalk;
	const std::shared_ptr<const Arts> arts = drawn ? nullptr : TakeArts();
	const Box box = {x, y, w, h};
	if (drawn) {
		g_movedAt = GetTickCount();
		if (kind == kTalk) PaintTalk(p, x, y, w, h, v);
		else if (kind == kWho) PaintWho(p, x, y, w, h, v);
		else if (kind == kLoud) PaintLoud(p, x, y, w, h, v);
		else if (kind == kSense) PaintSense(p, x, y, w, h, v);
		else PaintMicro(p, x, y, w, h, v);
	}
	else if (!arts) PaintWaiting(p, x, y, w, h);
	else if (kind >= kSpeed) {
		g_movedAt = GetTickCount();
		if (kind == kSpeed) PaintSpeed(p, x, y, w, h, *arts, v);
		else if (kind == kScroll) PaintScroll(p, x, y, w, h, *arts, v);
		else if (kind == kZoomSteps) PaintZoomSpeed(p, x, y, w, h, *arts, v);
		else if (kind == kAway) PaintAway(p, x, y, w, h, *arts, v);
		else if (kind == kCalled) PaintCalled(p, x, y, w, h, *arts, v);
		else PaintTrap(p, x, y, w, h, *arts, v);
	}
	else if (kind == kScreens) PaintScreens(p, x, y, w, h, *arts, v);
	else {
		const RECT dots = p.R(x, y, w, h);
		const Picture &s = PictureOf(*arts, kind, std::max(1, static_cast<int>(dots.right - dots.left)), std::max(1, static_cast<int>(dots.bottom - dots.top)), p.s, v);
		p.Image(x, y, w, h, s.px.data(), s.w, s.h);
		if (kind == kBars) Names(p, box, kThree, v);
		else if (kind == kColors) Names(p, box, kFour, v);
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
