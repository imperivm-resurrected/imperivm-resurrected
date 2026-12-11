// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/zoomheroes.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/config.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/zoomview.h"
#include "hooks/gamefiles.h"
#include "mods/mods.h"

namespace {
typedef int *(__fastcall *ToPixel_t)(void *base, void *edx, int *out, int *in);
typedef int *(__fastcall *ObjectPos_t)(void *object, void *edx, int *out);
// CCmdRegistry::FindDefaultCommand 004ed310, the registry's slot 0x18: {kind, type, object, CCmdDesc *} of the default order of the object
// on the target, as UpdateCursorForTarget 005e4920 asks it.
typedef unsigned *(__fastcall *FindDefault_t)(void *registry, void *edx, unsigned *out, void *object, void *target, unsigned *point, int *ctrl);
typedef void(__cdecl *SetCursor_t)(const char *name);
typedef void(__fastcall *DefaultCommand_t)(void *manager, void *edx, unsigned *point, unsigned short *handle);
typedef int(__fastcall *Controllable_t)(void *manager);

// Map object: +8 its handle, +0x2c its flags, +0x3c its script class, +0x70 its owner (a player); script class +0x74 its entity's file.
const size_t kObjHandle = 8, kObjFlags = 0x2c, kObjClass = 0x3c, kObjOwner = 0x70, kClassEntity = 0x74;
// Map object: +0x50 the animation started, by its place in the entity (Obj::GetAnim 005a9fd0; -1 none), +0x44 the animation its figure
// plays (CVXMapObj::StartAnimation 0053e6c0).
const size_t kObjAnim = 0x50, kObjShown = 0x44;
// Selection manager: +0x108 the ring of the selected (handle at +8 of each node), +0x120 an order waiting for its target. CCmdDesc: +0x180
// the name of its cursor (std::string: +0x190 its length, +0x194 its room; inline under 16).
const size_t kManagerList = 0x108, kManagerArmed = 0x120, kNodeHandle = 8, kDescCursor = 0x180, kDescCursorLen = 0x190, kDescCursorRoom = 0x194;
const unsigned kHeroFlag = 0x1000000;
// A hero plotted this long before the last plot of the map is still on it; the game rebuilds the picture several times a second.
const DWORD kSeenMs = 1200;
// A hero's triangle against the picture's height on screen, and at least this many of the units' dots (2x2 of the picture) high.
const float kTriangleOfPicture = 0.012f, kTriangleOfDot = 3.0f;
// The turn arrow's scale against the picture's height on screen.
const float kArrowOfPicture = 0.026f;
// The game's arrow of a turn (Visuals/FormDir): 36 directions, the start of the arrow at (162, 125) of each.
const float kArrowAx = 162, kArrowAy = 125;
const float kPi = 3.14159265f;

bool g_failed = false;

struct HeroState {
	DWORD seen = 0;
	bool selected = false;
};
std::map<unsigned short, HeroState> g_heroes;

// The heroes drawn last: the box a click takes and the feet.
struct HitMark {
	int l, t, r, b, x, y;
	unsigned short handle;
	bool selected;
};
std::vector<HitMark> g_hits;

// --- the entity file ---------------------------------------------------------------------------------------------------
std::string Attr(const std::string &tag, const char *name)
{
	const std::string key = std::string(" ") + name + "=\"";
	const size_t at = tag.find(key);
	if (at == std::string::npos) return std::string();
	const size_t from = at + key.size(), to = tag.find('"', from);
	return to == std::string::npos ? std::string() : tag.substr(from, to - from);
}

// The tags `<name ...>` of the text, each as its text.
std::vector<std::string> Tags(const std::string &xml, const char *name)
{
	std::vector<std::string> out;
	const std::string open = std::string("<") + name + " ";
	for (size_t at = xml.find(open); at != std::string::npos; at = xml.find(open, at + 1)) {
		const size_t end = xml.find('>', at);
		if (end == std::string::npos) break;
		out.push_back(xml.substr(at, end - at));
	}
	return out;
}

std::string Lower(std::string s)
{
	for (char &c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return s;
}

// --- the .rle sheets (sdk/tools/lib/rle.js) ----------------------------------------------------------------------------------
struct Cell {
	bool empty = true, mapped = false;
	int x0 = 0, y0 = 0, w = 0, h = 0, fmt = 0, flag = 0;
	uint32_t size = 0, at = 0;
};
struct Sheet {
	unsigned mode = 0, cols = 0, rows = 0;
	std::vector<Cell> cells;
	std::vector<char> bytes;
	std::vector<uint32_t> palette;
	const Cell *At(unsigned col, unsigned row) const
	{
		if (col >= cols || row >= rows) return nullptr;
		const Cell &c = cells[static_cast<size_t>(row) * cols + col];
		return c.empty ? nullptr : &c;
	}
};

uint32_t U32(const std::vector<char> &b, size_t p) { uint32_t v = 0; memcpy(&v, b.data() + p, 4); return v; }
uint16_t U16(const std::vector<char> &b, size_t p) { uint16_t v = 0; memcpy(&v, b.data() + p, 2); return v; }

bool ParseSheet(std::vector<char> &&b, Sheet &s)
{
	if (b.size() < 26 || memcmp(b.data(), "IMGRLE", 6) != 0) return false;
	s.mode = U32(b, 6);
	s.cols = U32(b, 18);
	s.rows = U32(b, 22);
	if (!s.cols || !s.rows || s.cols > 64 || s.rows > 256) return false;
	size_t p = 26;
	s.cells.resize(static_cast<size_t>(s.cols) * s.rows);
	for (Cell &c : s.cells) {
		if (p + 16 > b.size()) return false;
		const int x0 = static_cast<int>(U32(b, p)), y0 = static_cast<int>(U32(b, p + 4)), x1 = static_cast<int>(U32(b, p + 8)), y1 = static_cast<int>(U32(b, p + 12));
		p += 16;
		if (x0 > x1 || y0 > y1) continue;
		if (p + 34 > b.size() || memcmp(b.data() + p, "RLE2", 4) != 0) return false;
		c.empty = false;
		c.x0 = x0;
		c.y0 = y0;
		c.w = static_cast<int>(U32(b, p + 4));
		c.h = static_cast<int>(U32(b, p + 8));
		c.fmt = U16(b, p + 12);
		c.size = U32(b, p + 14);
		c.flag = static_cast<int>(U32(b, p + 22));
		c.mapped = memcmp(b.data() + p + 30, "pamm", 4) == 0;
		if (c.w <= 0 || c.h <= 0 || c.w > 1024 || c.h > 1024 || c.size > (1u << 22)) return false;
		if (c.mapped) {
			if (p + 38 > b.size()) return false;
			c.at = U32(b, p + 34);
			p += 38;
		} else {
			if (p + 30 + c.size > b.size()) return false;
			c.at = static_cast<uint32_t>(p + 30);
			p += 30 + c.size;
		}
	}
	if (p + 4 > b.size()) return false;
	const uint32_t n = U32(b, p);
	p += 4;
	if (n > 256 || p + n * 4 > b.size()) return false;
	for (uint32_t i = 0; i < n; i++) s.palette.push_back(U32(b, p + i * 4));
	s.bytes = std::move(b);
	return true;
}

bool CellData(const Sheet &s, const Cell &c, HANDLE mmp, std::vector<unsigned char> &out)
{
	out.resize(c.size);
	if (!c.mapped) {
		memcpy(out.data(), s.bytes.data() + c.at, c.size);
		return true;
	}
	if (mmp == INVALID_HANDLE_VALUE) return false;
	LARGE_INTEGER at;
	at.QuadPart = c.at;
	DWORD got = 0;
	return SetFilePointerEx(mmp, at, nullptr, FILE_BEGIN) && ReadFile(mmp, out.data(), c.size, &got, nullptr) && got == c.size;
}

uint32_t FromRgb555(uint16_t c) { return (((c >> 10) & 31) * 255 / 31) << 16 | (((c >> 5) & 31) * 255 / 31) << 8 | ((c & 31) * 255 / 31); }

// The cell in 0xRRGGBB with its alpha in the top byte (0 or 255); indices 0..63 of a player-coloured sheet are the owner's 64 shades.
bool DecodeCell(const Sheet &s, const Cell &c, const std::vector<unsigned char> &d, const uint16_t *shades, std::vector<uint32_t> &out)
{
	out.assign(static_cast<size_t>(c.w) * c.h, 0);
	const size_t n = d.size();
	for (int y = 0; y < c.h; y++) {
		size_t p = 0;
		if (c.flag) {
			if (static_cast<size_t>(y) * 4 + 4 > n) return false;
			uint32_t v = 0;
			memcpy(&v, d.data() + y * 4, 4);
			p = v;
		} else {
			if (static_cast<size_t>(y) * 2 + 2 > n) return false;
			uint16_t v = 0;
			memcpy(&v, d.data() + y * 2, 2);
			p = v;
		}
		int x = 0;
		while (x < c.w) {
			if (p + 2 > n) return false;
			const int skip = d[p], count = d[p + 1];
			p += 2;
			if (!skip && !count) break;
			x += skip;
			for (int k = 0; k < count; k++, x++) {
				uint32_t rgb = 0;
				if (c.fmt == 1) {
					if (p >= n) return false;
					const unsigned v = d[p++];
					if (s.mode == 2 && v < 64 && shades) rgb = FromRgb555(shades[v]);
					else if (v < s.palette.size()) rgb = s.palette[v] & 0xffffff;
				} else if (c.fmt == 3) {
					if (p + 2 > n) return false;
					uint16_t v = 0;
					memcpy(&v, d.data() + p, 2);
					p += 2;
					rgb = FromRgb555(v);
				} else {
					return false;
				}
				if (x < c.w) out[static_cast<size_t>(y) * c.w + x] = 0xff000000u | rgb;
			}
		}
	}
	return true;
}

// The cell shrunk by `f` around the feet (ax, ay of the sheet), averaged, premultiplied, in a dark line of a pixel.
ZoomHeroFrame Shrink(const std::vector<uint32_t> &src, const Cell &c, float ax, float ay, float f)
{
	ZoomHeroFrame out;
	const int pad = 1;
	const int u0 = static_cast<int>(std::floor((c.x0 - ax) * f)), u1 = static_cast<int>(std::ceil((c.x0 + c.w - ax) * f));
	const int v0 = static_cast<int>(std::floor((c.y0 - ay) * f)), v1 = static_cast<int>(std::ceil((c.y0 + c.h - ay) * f));
	const int iw = std::max(1, u1 - u0), ih = std::max(1, v1 - v0);
	out.w = iw + 2 * pad;
	out.h = ih + 2 * pad;
	out.ax = pad - u0;
	out.ay = pad - v0;
	std::vector<float> a(static_cast<size_t>(out.w) * out.h, 0.0f), cr(a.size(), 0.0f), cg(a.size(), 0.0f), cb(a.size(), 0.0f);
	for (int v = 0; v < ih; v++) {
		const int y0 = static_cast<int>(std::floor(ay + (v0 + v) / f)) - c.y0, y1 = std::max(y0 + 1, static_cast<int>(std::floor(ay + (v0 + v + 1) / f)) - c.y0);
		for (int u = 0; u < iw; u++) {
			const int x0 = static_cast<int>(std::floor(ax + (u0 + u) / f)) - c.x0, x1 = std::max(x0 + 1, static_cast<int>(std::floor(ax + (u0 + u + 1) / f)) - c.x0);
			float sa = 0, sr = 0, sg = 0, sb = 0;
			const int count = (y1 - y0) * (x1 - x0);
			for (int yy = std::max(0, y0); yy < std::min(c.h, y1); yy++)
				for (int xx = std::max(0, x0); xx < std::min(c.w, x1); xx++) {
					const uint32_t p = src[static_cast<size_t>(yy) * c.w + xx];
					if (!(p >> 24)) continue;
					sa += 1;
					sr += (p >> 16) & 0xff;
					sg += (p >> 8) & 0xff;
					sb += p & 0xff;
				}
			if (count <= 0 || !sa) continue;
			const size_t i = static_cast<size_t>(v + pad) * out.w + u + pad;
			a[i] = sa / count;
			cr[i] = sr / sa;
			cg[i] = sg / sa;
			cb[i] = sb / sa;
		}
	}
	out.px.assign(a.size(), 0);
	auto solid = [&](int x, int y) { return x >= 0 && y >= 0 && x < out.w && y < out.h && a[static_cast<size_t>(y) * out.w + x] >= 0.5f; };
	for (int y = 0; y < out.h; y++)
		for (int x = 0; x < out.w; x++) {
			const size_t i = static_cast<size_t>(y) * out.w + x;
			float pa = a[i];
			float pr = cr[i], pg = cg[i], pb = cb[i];
			if (pa < 0.5f && (solid(x - 1, y) || solid(x + 1, y) || solid(x, y - 1) || solid(x, y + 1))) {
				// The line under the figure's soft edge.
				const float line = 0.6f, under = line * (1 - pa);
				pr = (pr * pa) / (pa + under);
				pg = (pg * pa) / (pa + under);
				pb = (pb * pa) / (pa + under);
				pa = pa + under;
			}
			if (pa <= 0) continue;
			const uint32_t A = static_cast<uint32_t>(std::lround(std::min(1.0f, pa) * 255));
			auto ch8 = [&](float v) { return static_cast<uint32_t>(std::lround(std::min(255.0f, v) * A / 255.0f)); };
			out.px[i] = A << 24 | ch8(pr) << 16 | ch8(pg) << 8 | ch8(pb);
		}
	return out;
}

// --- a hero class's deaths -------------------------------------------------------------------------------------------------
// The animations of the class's entity that are a death, by their place (idx - 1): named so, or showing a death image on the figure's
// layer. A hero playing one leaves the map at once, as the game's dot.
struct ClassDeaths {
	bool tried = false;
	std::set<int> deaths;
};
std::map<void *, ClassDeaths> g_classes;

// The sheet `name` of the folder: its name is "arrows" in some and "arrows.rle" in others.
std::shared_ptr<Sheet> LoadSheet(const std::string &folder, const std::string &name)
{
	if (name.empty()) return nullptr;
	const std::string base = folder + name, low = Lower(name);
	const bool hasRle = low.size() > 4 && low.compare(low.size() - 4, 4, ".rle") == 0;
	const std::string tries[] = {base, hasRle ? base + ".mmp" : base + ".rle", hasRle ? std::string() : base + ".rle.mmp"};
	for (const std::string &path : tries) {
		std::vector<char> bytes;
		if (path.empty() || !ReadGameFile(path.c_str(), 1, bytes) || bytes.empty()) continue;
		auto sheet = std::make_shared<Sheet>();
		if (ParseSheet(std::move(bytes), *sheet)) return sheet;
	}
	return nullptr;
}

const std::set<int> &DeathsOf(void *cls)
{
	ClassDeaths &c = g_classes[cls];
	if (c.tried) return c.deaths;
	c.tried = true;
	const std::string entity = layout::StringValue(static_cast<const char *>(cls) + kClassEntity, 512);
	std::vector<char> bytes;
	if (entity.empty() || !ReadGameFile(entity.c_str(), 1, bytes) || bytes.empty()) {
		static int logged = 0;
		if (logged++ < 12) LogW("game", "big map: the entity of a hero (%s) could not be read; it stays on the map while it dies", entity.c_str());
		return c.deaths;
	}
	const std::string xml(bytes.begin(), bytes.end());
	std::string layerIdx;
	for (const std::string &layer : Tags(xml, "layer"))
		if (_stricmp(Attr(layer, "name").c_str(), "unit") == 0) {
			layerIdx = Attr(layer, "idx");
			break;
		}
	std::map<std::string, std::string> files;
	for (const std::string &tag : Tags(xml, "image")) files[Attr(tag, "idx")] = Lower(Attr(tag, "file"));
	for (size_t at = xml.find("<anim "); at != std::string::npos; at = xml.find("<anim ", at + 1)) {
		const size_t end = xml.find("</anim>", at);
		if (end == std::string::npos) break;
		const std::string block = xml.substr(at, end - at);
		const std::string head = block.substr(0, block.find('>'));
		const int index = atoi(Attr(head, "idx").c_str()) - 1;
		if (index < 0) continue;
		const std::string animName = Lower(Attr(head, "name"));
		if (animName == "die" || animName.find("death") != std::string::npos) c.deaths.insert(index);
		for (const std::string &replace : Tags(block, "replace"))
			if (Attr(replace, "layer") == layerIdx && files[Attr(replace, "image")].find("death") != std::string::npos) c.deaths.insert(index);
	}
	return c.deaths;
}

unsigned Column(float angle, unsigned cols)
{
	const float step = 2 * kPi / cols;
	return static_cast<unsigned>((static_cast<int>(std::lround(angle / step)) % static_cast<int>(cols) + cols) % cols);
}

bool ObjectPosition(char *object, int *pos)
{
	const uintptr_t vtable = *reinterpret_cast<uintptr_t *>(object);
	if (vtable < addr::kGameRdataBegin || vtable >= addr::kGameRdataEnd) return false;
	const uintptr_t fn = reinterpret_cast<uintptr_t *>(vtable)[0x3c / 4];
	if (fn < addr::kGameTextBegin || fn >= addr::kGameTextEnd) return false;
	return reinterpret_cast<ObjectPos_t>(fn)(object, nullptr, pos) != nullptr;
}

void *Manager() { return *reinterpret_cast<void **>(addr::kSelectionManager); }

// The selection that takes the player's orders, or null.
void *OrderingManager()
{
	void *manager = Manager();
	return manager && reinterpret_cast<Controllable_t>(addr::kIsSelectionControllable)(manager) ? manager : nullptr;
}

// The cursor of the order the selection would get on the hero under the mouse, held against the game's while the mouse stays on it.
SetCursor_t g_origSetCursor = nullptr;
std::string g_aim;
HitMark g_aimBox{};

// The cursor of the selection's default order on the target, as UpdateCursorForTarget picks it: the first selected that has one.
std::string AimCursor(char *target)
{
	void *manager = OrderingManager();
	void *registry = *reinterpret_cast<void **>(addr::kCmdRegistry);
	int pos[4] = {};
	if (!manager || !registry || At<void *>(manager, kManagerArmed) || !target || !ObjectPosition(target, pos)) return std::string();
	unsigned point[2] = {static_cast<unsigned>(pos[0]), static_cast<unsigned>(pos[1])};
	int ctrl = GetKeyState(VK_CONTROL) & 0x8000 ? 1 : 0;
	const FindDefault_t find = reinterpret_cast<FindDefault_t>((*reinterpret_cast<void ***>(registry))[0x18 / 4]);
	char **table = reinterpret_cast<char **>(addr::kHandleTable);
	char *head = At<char *>(manager, kManagerList);
	int guard = 0;
	for (char *node = head ? *reinterpret_cast<char **>(head) : nullptr; node && node != head && guard < 4096; node = *reinterpret_cast<char **>(node), guard++) {
		char *object = table[At<unsigned short>(node, kNodeHandle)];
		if (!object || object == target) continue;
		unsigned out[8] = {};
		const unsigned *found = find(registry, nullptr, out, object, target, point, &ctrl);
		char *desc = found ? reinterpret_cast<char *>(found[3]) : nullptr;
		if (!desc) continue;
		const unsigned len = At<unsigned>(desc, kDescCursorLen);
		if (!len || len > 64) continue;
		const char *name = At<unsigned>(desc, kDescCursorRoom) < 16 ? desc + kDescCursor : At<const char *>(desc, kDescCursor);
		return std::string(name, len);
	}
	return std::string();
}

void Aim(const HitMark *hit, char *target)
{
	const std::string name = hit ? AimCursor(target) : std::string();
	if (name.empty()) {
		g_aim.clear();
		return;
	}
	g_aimBox = *hit;
	if (name != g_aim && g_origSetCursor) g_origSetCursor(name.c_str());
	g_aim = name;
}

bool Aiming()
{
	if (g_aim.empty() || g_failed || !ZoomViewOpen()) return false;
	int mx = 0, my = 0;
	ZoomViewMouse(&mx, &my);
	return mx >= g_aimBox.l && mx <= g_aimBox.r && my >= g_aimBox.t && my <= g_aimBox.b;
}

void __cdecl HookSetCursor(const char *name)
{
	g_origSetCursor(Aiming() ? g_aim.c_str() : name);
}

// A hero's triangle, `size` high: its tip this far above its point and its base this far below, this wide each side.
float TipAbove(int size) { return size * 0.62f; }
float BaseBelow(int size) { return size * 0.38f; }
float HalfWidth(int size) { return size * 0.6f; }

// The game's turn arrow pointing along the angle, at the scale of a figure that high.
std::shared_ptr<const ZoomHeroAnim> ArrowFor(int size, float angle)
{
	static bool tried = false;
	static std::shared_ptr<Sheet> sheet;
	static std::map<std::pair<int, unsigned>, std::shared_ptr<const ZoomHeroAnim>> made;
	if (!tried) {
		tried = true;
		sheet = LoadSheet("Visuals/FormDir/", "arrows");
		if (!sheet) LogW("game", "big map: the turn arrow (Visuals/FormDir/arrows) could not be read");
	}
	if (!sheet) return nullptr;
	const unsigned col = Column(angle, sheet->cols);
	const auto key = std::make_pair(size, col);
	auto found = made.find(key);
	if (found != made.end()) return found->second;
	std::shared_ptr<const ZoomHeroAnim> out;
	const Cell *c = sheet->At(col, 0);
	const std::string path = ModsRleMmpPath();
	HANDLE mmp = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	std::vector<unsigned char> data;
	std::vector<uint32_t> pixels;
	if (c && CellData(*sheet, *c, mmp, data) && DecodeCell(*sheet, *c, data, nullptr, pixels)) {
		auto anim = std::make_shared<ZoomHeroAnim>();
		anim->frameMs = 1000;
		anim->frames.push_back(Shrink(pixels, *c, kArrowAx, kArrowAy, std::min(0.6f, size / 55.0f)));
		out = anim;
	}
	if (mmp != INVALID_HANDLE_VALUE) CloseHandle(mmp);
	made[key] = out;
	return out;
}

// The box a click takes on the triangle, a little round it, and its point.
HitMark HitFor(const ZoomHeroMark &m)
{
	const int half = static_cast<int>(HalfWidth(m.size)) + 3;
	return HitMark{m.x - half, m.y - static_cast<int>(TipAbove(m.size)) - 3, m.x + half, m.y + static_cast<int>(BaseBelow(m.size)) + 3, m.x, m.y, m.handle,
		m.selected};
}

// The heroes of the pile open under the mouse, by handle.
std::set<unsigned short> g_open;

// Heroes whose triangles cover each other show as one, the selected or the one in front, with how many they are. Under the mouse the pile
// fans out round its middle, each tied to where it stands, so each can be picked; it closes when the mouse leaves. The land keeps where
// they are.
void Gather(std::vector<ZoomHeroMark> &marks, int mx, int my)
{
	const size_t n = marks.size();
	std::vector<size_t> root(n);
	for (size_t i = 0; i < n; i++) root[i] = i;
	auto find = [&](size_t i) {
		while (root[i] != i) i = root[i] = root[root[i]];
		return i;
	};
	for (size_t i = 0; i < n; i++)
		for (size_t j = i + 1; j < n; j++) {
			const float dx = static_cast<float>(marks[i].x - marks[j].x), dy = static_cast<float>(marks[i].y - marks[j].y);
			if (std::hypot(dx, dy) < marks[i].size * 0.8f) root[find(i)] = find(j);
		}
	std::map<size_t, std::vector<size_t>> piles;
	for (size_t i = 0; i < n; i++) piles[find(i)].push_back(i);
	std::set<unsigned short> open;
	std::vector<bool> hidden(n, false);
	for (auto &entry : piles) {
		std::vector<size_t> &pile = entry.second;
		const size_t k = pile.size();
		if (k < 2) continue;
		const float size = static_cast<float>(marks[pile[0]].size);
		float cx = 0, cy = 0;
		bool wasOpen = false;
		size_t front = pile[0];
		for (size_t i : pile) {
			cx += marks[i].x;
			cy += marks[i].y;
			wasOpen = wasOpen || g_open.count(marks[i].handle);
			const ZoomHeroMark &a = marks[i], &b = marks[front];
			if (a.selected != b.selected ? a.selected : a.y > b.y) front = i;
		}
		cx /= k;
		cy /= k;
		// Far enough apart for the triangles not to touch.
		const float rx = std::max(size * 1.3f, size * 0.75f / std::sin(kPi / k)), ry = rx * 0.9f;
		const HitMark hit = HitFor(marks[front]);
		const bool over = mx >= hit.l && mx <= hit.r && my >= hit.t && my <= hit.b;
		const bool around = mx >= cx - rx - size && mx <= cx + rx + size && my >= cy - ry - size && my <= cy + ry + size;
		if (over || (wasOpen && around)) {
			// Each to the side it stands on, from the left round.
			std::sort(pile.begin(), pile.end(), [&](size_t a, size_t b) {
				const float ta = std::atan2(marks[a].y - cy, marks[a].x - cx), tb = std::atan2(marks[b].y - cy, marks[b].x - cx);
				return ta != tb ? ta < tb : marks[a].handle < marks[b].handle;
			});
			for (size_t t = 0; t < k; t++) {
				ZoomHeroMark &m = marks[pile[t]];
				const float angle = -kPi + t * 2 * kPi / k;
				m.tethered = true;
				m.fromX = m.x;
				m.fromY = m.y;
				m.x = static_cast<int>(std::lround(cx + rx * std::cos(angle)));
				m.y = static_cast<int>(std::lround(cy + ry * std::sin(angle)));
				open.insert(m.handle);
			}
			continue;
		}
		ZoomHeroMark &shown = marks[front];
		for (size_t i : pile) {
			if (i == front) continue;
			hidden[i] = true;
			if (shown.behindCount < 3) shown.behind[shown.behindCount++] = marks[i].rgb;
		}
	}
	g_open.swap(open);
	size_t kept = 0;
	for (size_t i = 0; i < n; i++)
		if (!hidden[i]) marks[kept++] = std::move(marks[i]);
	marks.resize(kept);
}

void Marks(std::vector<ZoomHeroMark> &out, std::vector<HitMark> &own)
{
	int rect[4] = {};
	char *dialog = *reinterpret_cast<char **>(addr::kZoomDialog);
	if (!dialog || !ZoomViewBitmap(rect)) return;
	char *bitmap = At<char *>(dialog, 0x14);
	if (!bitmap) return;
	const int bw = At<int>(bitmap, 8), bh = At<int>(bitmap, 0xc);
	if (bw < 16 || bh < 16 || rect[2] <= rect[0] || rect[3] <= rect[1]) return;
	const float sx = static_cast<float>(rect[2] - rect[0]) / bw, sy = static_cast<float>(rect[3] - rect[1]) / bh;
	const int size = std::max(10, static_cast<int>(std::lround(std::max((rect[3] - rect[1]) * kTriangleOfPicture, 2 * sy * kTriangleOfDot))));
	char **table = reinterpret_cast<char **>(addr::kHandleTable);
	char *base = dialog + (*reinterpret_cast<int **>(dialog))[3];
	const ToPixel_t toPixel = reinterpret_cast<ToPixel_t>((*reinterpret_cast<void ***>(base))[0x64 / 4]);
	const DWORD now = GetTickCount();
	for (auto it = g_heroes.begin(); it != g_heroes.end();) {
		if (now - it->second.seen > 4 * kSeenMs) {
			it = g_heroes.erase(it);
			continue;
		}
		const unsigned short handle = it->first;
		HeroState &hero = it->second;
		++it;
		char *object = table[handle];
		if (now - hero.seen > kSeenMs || !object || !(At<unsigned>(object, kObjFlags) & kHeroFlag)) continue;
		int pos[4] = {}, px[2] = {};
		if (!ObjectPosition(object, pos)) continue;
		const int *p = toPixel(base, nullptr, px, pos);
		void *cls = At<void *>(object, kObjClass);
		if (!p || !cls) continue;
		const float x = rect[0] + p[0] * sx, y = rect[1] + p[1] * sy;
		char *owner = At<char *>(object, kObjOwner);
		ZoomHeroMark m;
		m.x = static_cast<int>(std::lround(x));
		m.y = static_cast<int>(std::lround(y));
		m.size = size;
		m.rgb = owner ? FromRgb555(At<uint16_t>(owner, layout::kPlayerColor)) : 0xffffff;
		m.selected = hero.selected;
		m.handle = handle;
		// A dying hero leaves the map at once, as the game's dot.
		const std::set<int> &deaths = DeathsOf(cls);
		if (deaths.count(At<int>(object, kObjAnim)) || deaths.count(At<int>(object, kObjShown))) continue;
		out.push_back(std::move(m));
	}
	int mx = 0, my = 0;
	ZoomViewMouse(&mx, &my);
	Gather(out, mx, my);
	// The ones lower on the map in front.
	std::sort(out.begin(), out.end(), [](const ZoomHeroMark &a, const ZoomHeroMark &b) { return a.y < b.y; });
	for (const ZoomHeroMark &m : out) own.push_back(HitFor(m));
	// The one in front under the mouse lights up.
	const HitMark *aimed = nullptr;
	for (auto it = own.rbegin(); it != own.rend(); ++it) {
		if (mx < it->l || mx > it->r || my < it->t || my > it->b) continue;
		for (ZoomHeroMark &m : out)
			if (m.handle == it->handle) m.hover = true;
		// Over a hero the selection does not hold, the cursor of the order it would get, as on the land.
		if (!it->selected) aimed = &*it;
		break;
	}
	Aim(aimed, aimed ? table[aimed->handle] : nullptr);
}

// The hero's handle, or -1 for another object.
int HeroHandle(char *object)
{
	__try {
		return (At<unsigned>(object, kObjFlags) & kHeroFlag) ? At<unsigned short>(object, kObjHandle) : -1;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_failed = true;
		LogE("game", "big map: ERROR reading a hero the game plotted; heroes stay as marks");
		return -1;
	}
}

bool SafeMarks(std::vector<ZoomHeroMark> &out, std::vector<HitMark> &own)
{
	__try {
		Marks(out, own);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// --- drawing ---------------------------------------------------------------------------------------------------------------
void Blend(uint32_t &d, uint32_t rgb, float alpha)
{
	if (alpha <= 0) return;
	alpha = std::min(1.0f, alpha);
	const float ia = 1 - alpha;
	const uint32_t r = static_cast<uint32_t>(((rgb >> 16) & 0xff) * alpha + ((d >> 16) & 0xff) * ia + 0.5f);
	const uint32_t g = static_cast<uint32_t>(((rgb >> 8) & 0xff) * alpha + ((d >> 8) & 0xff) * ia + 0.5f);
	const uint32_t b = static_cast<uint32_t>((rgb & 0xff) * alpha + (d & 0xff) * ia + 0.5f);
	d = 0xff000000u | std::min(255u, r) << 16 | std::min(255u, g) << 8 | std::min(255u, b);
}

float Band(float d, float from, float to) { return std::max(0.0f, std::min(1.0f, std::min(d - from, to - d) + 0.5f)); }

uint32_t Mix(uint32_t rgb, uint32_t to, float t)
{
	t = std::max(0.0f, std::min(1.0f, t));
	auto ch = [&](int shift) { return static_cast<uint32_t>(((rgb >> shift) & 0xff) * (1 - t) + ((to >> shift) & 0xff) * t + 0.5f) << shift; };
	return ch(16) | ch(8) | ch(0);
}

// A hero's triangle on its point: flat in its colour, edged in white while selected, lighter under the mouse.
void DrawTriangle(uint32_t *buf, int w, int h, float cx, float cy, int size, uint32_t rgb, bool selected, bool hover)
{
	const float top = cy - TipAbove(size), bottom = cy + BaseBelow(size), half = HalfWidth(size);
	// The three corners, clockwise on the screen, and each side's outward normal.
	const float px[3] = {cx, cx + half, cx - half}, py[3] = {top, bottom, bottom};
	float nx[3], ny[3], nd[3];
	for (int i = 0; i < 3; i++) {
		const int j = (i + 1) % 3;
		const float ex = px[j] - px[i], ey = py[j] - py[i], len = std::max(1e-3f, std::hypot(ex, ey));
		nx[i] = ey / len;
		ny[i] = -ex / len;
		nd[i] = nx[i] * px[i] + ny[i] * py[i];
	}
	const uint32_t fill = hover ? Mix(rgb, 0xffffff, 0.35f) : rgb;
	const float edge = selected ? 1.8f : 0.0f;
	for (int y = std::max(0, static_cast<int>(top) - 3); y < std::min(h, static_cast<int>(bottom) + 4); y++)
		for (int x = std::max(0, static_cast<int>(cx - half) - 3); x < std::min(w, static_cast<int>(cx + half) + 4); x++) {
			const float fx = x + 0.5f, fy = y + 0.5f;
			// How far outside the triangle (negative inside), by its nearest side.
			float d = -1e9f;
			for (int i = 0; i < 3; i++) d = std::max(d, nx[i] * fx + ny[i] * fy - nd[i]);
			if (d > 0.5f) continue;
			uint32_t &p = buf[static_cast<size_t>(y) * w + x];
			Blend(p, fill, Band(d, -100.0f, -edge));
			if (selected) Blend(p, 0xffffff, Band(d, -edge, 0.0f));
		}
}

// The frame over the picture; `lift` takes it towards white (the hero under the mouse).
void DrawFrame(uint32_t *buf, int w, int h, int x, int y, const ZoomHeroFrame &f, float lift)
{
	const int left = x - f.ax, top = y - f.ay;
	for (int fy = 0; fy < f.h; fy++) {
		const int Y = top + fy;
		if (Y < 0 || Y >= h) continue;
		for (int fx = 0; fx < f.w; fx++) {
			const int X = left + fx;
			if (X < 0 || X >= w) continue;
			const uint32_t p = f.px[static_cast<size_t>(fy) * f.w + fx];
			const uint32_t a = p >> 24;
			if (!a) continue;
			uint32_t &d = buf[static_cast<size_t>(Y) * w + X];
			const uint32_t ia = 255 - a;
			auto lit = [&](uint32_t c) { return c + static_cast<uint32_t>((a - std::min(a, c)) * lift); };
			const uint32_t r = lit((p >> 16) & 0xff) + (((d >> 16) & 0xff) * ia + 127) / 255;
			const uint32_t g = lit((p >> 8) & 0xff) + (((d >> 8) & 0xff) * ia + 127) / 255;
			const uint32_t b = lit(p & 0xff) + ((d & 0xff) * ia + 127) / 255;
			d = 0xff000000u | std::min(255u, r) << 16 | std::min(255u, g) << 8 | std::min(255u, b);
		}
	}
}
}

namespace {
void Line(uint32_t *buf, int w, int h, float ax, float ay, float bx, float by, uint32_t rgb, float alpha)
{
	const int steps = static_cast<int>(std::max(std::fabs(bx - ax), std::fabs(by - ay))) + 1;
	for (int i = 0; i <= steps; i++) {
		const float t = static_cast<float>(i) / steps, x = ax + (bx - ax) * t, y = ay + (by - ay) * t;
		const int X = static_cast<int>(x), Y = static_cast<int>(y);
		if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
		Blend(buf[static_cast<size_t>(Y) * w + X], rgb, alpha);
	}
}

// A fanned hero's tie to where it stands: a thin dark line and a dot of its colour on the spot.
void DrawTie(uint32_t *buf, int w, int h, const ZoomHeroMark &m)
{
	Line(buf, w, h, static_cast<float>(m.x), static_cast<float>(m.y), static_cast<float>(m.fromX), static_cast<float>(m.fromY), 0, 0.55f);
	for (int y = m.fromY - 3; y <= m.fromY + 3; y++)
		for (int x = m.fromX - 3; x <= m.fromX + 3; x++) {
			if (x < 0 || y < 0 || x >= w || y >= h) continue;
			const float d = std::hypot(x + 0.5f - m.fromX, y + 0.5f - m.fromY);
			uint32_t &p = buf[static_cast<size_t>(y) * w + x];
			Blend(p, 0, Band(d, 1.6f, 2.8f));
			Blend(p, m.rgb, Band(d, -10.0f, 1.6f));
		}
}

}

bool ZoomHeroesPlotted(char *object, bool selected)
{
	if (g_failed || !object || !GetConfig().zoomHeroSprites) return false;
	const int handle = HeroHandle(object);
	if (handle < 0) return false;
	HeroState &hero = g_heroes[static_cast<unsigned short>(handle)];
	hero.seen = GetTickCount();
	hero.selected = selected;
	return true;
}

std::vector<ZoomHeroMark> ZoomHeroesMarks()
{
	std::vector<ZoomHeroMark> out;
	std::vector<HitMark> own;
	if (!g_failed && GetConfig().zoomHeroSprites && ZoomViewOpen() && !g_heroes.empty() && !SafeMarks(out, own)) {
		g_failed = true;
		out.clear();
		own.clear();
		LogE("game", "big map: ERROR drawing the heroes' figures; heroes stay as marks");
	}
	g_hits.swap(own);
	if (out.empty()) g_aim.clear();
	ZoomHeroMark arrow;
	int rect[4] = {}, ex = 0, ey = 0;
	if (!g_failed && ZoomViewTurnArrow(&arrow.x, &arrow.y, &ex, &ey) && ZoomViewBitmap(rect)) {
		arrow.arrow = true;
		arrow.size = std::max(14, static_cast<int>(std::lround((rect[3] - rect[1]) * kArrowOfPicture)));
		arrow.anim = ArrowFor(arrow.size, std::atan2(static_cast<float>(arrow.x - ex), static_cast<float>(ey - arrow.y)));
		if (arrow.anim) out.push_back(arrow);
	}
	return out;
}

namespace {
char *HeroObject(unsigned short handle)
{
	__try {
		char *object = reinterpret_cast<char **>(addr::kHandleTable)[handle];
		return object && (At<unsigned>(object, kObjFlags) & kHeroFlag) && At<unsigned short>(object, kObjHandle) == handle ? object : nullptr;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return nullptr;
	}
}
}

char *ZoomHeroesAt(int x, int y)
{
	if (g_failed || !ZoomViewOpen()) return nullptr;
	// The one in front first.
	for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
		if (x < it->l || x > it->r || y < it->t || y > it->b) continue;
		return HeroObject(it->handle);
	}
	return nullptr;
}

namespace {
bool OrderOn(unsigned short handle)
{
	__try {
		char *hero = HeroObject(handle);
		void *manager = OrderingManager();
		int pos[4] = {};
		if (!hero || !manager || !ObjectPosition(hero, pos)) return false;
		unsigned point[2] = {static_cast<unsigned>(pos[0]), static_cast<unsigned>(pos[1])};
		reinterpret_cast<DefaultCommand_t>(addr::kIssueDefaultCommand)(manager, nullptr, point, &handle);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		g_failed = true;
		LogE("game", "big map: ERROR ordering on a hero; the heroes' figures are off");
		return false;
	}
}
}

bool ZoomHeroesOrderAt(int x, int y)
{
	if (g_failed || !ZoomViewOpen()) return false;
	// The one in front first; one the selection holds gets the game's click on the land under it.
	for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
		if (x < it->l || x > it->r || y < it->t || y > it->b) continue;
		return !it->selected && OrderOn(it->handle);
	}
	return false;
}

void ZoomHeroesDraw(uint32_t *buf, int w, int h, const std::vector<ZoomHeroMark> &marks)
{
	if (!buf || w <= 0 || h <= 0) return;
	// The ties of a fanned pile under every figure.
	for (const ZoomHeroMark &m : marks)
		if (m.tethered) DrawTie(buf, w, h, m);
	for (const ZoomHeroMark &m : marks) {
		if (m.arrow) {
			if (m.anim) DrawFrame(buf, w, h, m.x, m.y, m.anim->frames[0], 0.0f);
			continue;
		}
		// The others of a pile peek out behind, up and to the right.
		const float step = m.size * 0.22f;
		for (int i = m.behindCount; i-- > 0;)
			DrawTriangle(buf, w, h, m.x + step * (i + 1), m.y - step * (i + 1), m.size, m.behind[i], false, false);
		DrawTriangle(buf, w, h, static_cast<float>(m.x), static_cast<float>(m.y), m.size, m.rgb, m.selected, m.hover);
	}
}

void InstallZoomHeroes(bool knownExe)
{
	if (knownExe && !HookFunction(addr::kSetCursorByName, &HookSetCursor, &g_origSetCursor))
		LogE("game", "big map: could not hook the cursor; a hero under the mouse keeps the move's");
}
