// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "ui/coverart.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>

#include "core/clanemblem_data.h"
#include "core/log.h"
#include "core/uiport.h"
#include "ui/brandart.h"
#include "ui/clanemblemart.h"
#include "ui/fullscreen.h"
#include "ui/uikit.h"

using namespace ui;

namespace {

// A piece of a cover; it is kept at most `keep` wide.
struct Piece {
	const wchar_t *folder, *file;
	int x, y, w, h, keep;
};
constexpr Piece Face(const wchar_t *file, int cx, int cy, int d) { return {L"adventures", file, cx - d / 2, cy - d / 2, d, d, 320}; }
constexpr Piece Land(const wchar_t *folder, const wchar_t *file, int x, int y, int w) { return {folder, file, x, y, w, w * 775 / 1000, 700}; }

// The heroes in the order of the game's civilizations, then the landscapes in that of Landscape.
const int kFaces = 8;
const Piece kPieces[] = {
	Face(L"4_Great_Loses_Gaul.jpg", 1015, 390, 560),
	Face(L"1_Great_Battles_Zama.jpg", 355, 370, 600),
	Face(L"1_Great_Losses_Rome.jpg", 1075, 385, 520),
	Face(L"2_Great_loses_Spain.jpg", 1085, 425, 530),
	Face(L"4_Great_Battles_Egypt.jpg", 285, 390, 500),
	Face(L"6_Great_loses_Boudicca.jpg", 955, 400, 540),
	Face(L"3_Great_Losses_Egypt.jpg", 1040, 415, 580),
	Face(L"5_Great_Loses_German.jpg", 1104, 450, 560),
	Land(L"adventures", L"2_Great_loses_Spain.jpg", 110, 200, 650),
	Land(L"adventures", L"6_Great_loses_Boudicca.jpg", 75, 215, 640),
	Land(L"adventures", L"3_Great_Losses_Egypt.jpg", 65, 440, 600),
	Land(L"adventures", L"5_Great_Loses_German.jpg", 70, 410, 650),
	Land(L"campaigns", L"imperivm2-hannibals-campaigns.jpg", 70, 592, 340),
	Land(L"conquest", L"mediterranean\\map.jpg", 420, 330, 1150),
	Land(L"adventures", L"2_Great_Battles_Numantia.jpg", 700, 300, 560),
	Land(L"adventures", L"3_Great_Battles_Alesia.jpg", 640, 300, 560),
};
const int kPieceCount = static_cast<int>(sizeof(kPieces) / sizeof(kPieces[0]));

struct Kept {
	enum State { None, Reading, Ready, Missing } state = None;
	std::shared_ptr<const BattleImage> art;
};
std::mutex g_mx;
Kept g_kept[kPieceCount];
std::deque<int> g_todo;
bool g_working = false;

std::shared_ptr<const BattleImage> Cut(const Piece &piece)
{
	Picture pic;
	if (!LoadPicture(ModArtFile(piece.folder, piece.file), pic) || piece.x < 0 || piece.y < 0 || piece.x + piece.w > pic.w || piece.y + piece.h > pic.h) return nullptr;
	BattleImage out;
	out.w = piece.w;
	out.h = piece.h;
	out.bgra.resize(static_cast<size_t>(piece.w) * piece.h);
	for (int y = 0; y < piece.h; y++) std::memcpy(&out.bgra[static_cast<size_t>(y) * piece.w], &pic.px[static_cast<size_t>(piece.y + y) * pic.w + piece.x], static_cast<size_t>(piece.w) * 4);
	return std::make_shared<const BattleImage>(ShrinkBattleImage(std::move(out), piece.keep));
}

void Read()
{
	for (;;) {
		int i = 0;
		{
			std::lock_guard<std::mutex> lock(g_mx);
			if (g_todo.empty()) {
				g_working = false;
				return;
			}
			i = g_todo.front();
			g_todo.pop_front();
		}
		std::shared_ptr<const BattleImage> art = Cut(kPieces[i]);
		if (!art) LogW("ui", "cover art: %ls\\%ls cannot be read", kPieces[i].folder, kPieces[i].file);
		{
			std::lock_guard<std::mutex> lock(g_mx);
			g_kept[i].state = art ? Kept::Ready : Kept::Missing;
			g_kept[i].art = std::move(art);
		}
		// The menus draw only when something changes.
		UiWakeGameThread();
	}
}

Kept PieceOf(int i)
{
	bool start = false;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (g_kept[i].state != Kept::None) return g_kept[i];
		g_kept[i].state = Kept::Reading;
		g_todo.push_back(i);
		start = !g_working;
		g_working = true;
	}
	if (start) std::thread(Read).detach();
	return {Kept::Reading, nullptr};
}

const BattleImage &Eagle()
{
	static const BattleImage art = [] {
		int symbol = 0;
		while (symbol < kClanSymbolCount - 1 && std::strcmp(kClanSymbols[symbol].id, "aguila") != 0) symbol++;
		return CoinSymbol(ClanSymbolPixels(symbol, 0xffffff, 0xffffff, 200), 200);
	}();
	return art;
}

}

void DrawLandscape(Painter &p, int x, int y, int w, int h, Landscape which, LandscapeLook look)
{
	const RECT r = p.R(x, y, w, h);
	const int pw = r.right - r.left, ph = r.bottom - r.top, i = kFaces + static_cast<int>(which);
	if (pw <= 0 || ph <= 0 || i >= kPieceCount || !RectVisible(p.dc, &r)) return;
	const Kept art = PieceOf(i);
	if (art.state != Kept::Ready) return;
	static std::mutex mx;
	static std::map<std::tuple<int, LandscapeLook, int, int>, std::vector<uint32_t>> kept;
	std::lock_guard<std::mutex> lock(mx);
	const auto key = std::make_tuple(i, look, pw, ph);
	if (kept.size() > 14 && !kept.count(key)) kept.clear();
	std::vector<uint32_t> &px = kept[key];
	if (px.empty()) px = LandscapePixels(*art.art, look, pw, ph);
	BlendPixels(p.dc, r.left, r.top, px.data(), pw, ph);
}

void DrawCoin(Painter &p, int x, int y, int size, int race, int level, bool locked)
{
	const int n = std::max(8, p.S(size)), left = p.S(x), top = p.S(y);
	const RECT at = {left, top, left + n, top + n};
	if (!RectVisible(p.dc, &at)) return;
	level = std::max(0, std::min(4, level));
	const Kept face = race >= 0 && race < kFaces ? PieceOf(race) : Kept{Kept::Missing, nullptr};
	const bool reading = face.state == Kept::Reading;
	static std::mutex mx;
	static std::map<std::tuple<int, int, bool, int>, std::vector<uint32_t>> kept;
	std::lock_guard<std::mutex> lock(mx);
	// While its face is being read it is smooth, under a number of its own.
	const auto key = std::make_tuple(reading ? -2 : face.art ? race : -1, level, locked, n);
	if (kept.size() > 160 && !kept.count(key)) kept.clear();
	std::vector<uint32_t> &px = kept[key];
	if (px.empty()) px = CoinPixels(reading ? nullptr : face.art ? face.art.get() : &Eagle(), level, locked, n);
	BlendPixels(p.dc, left, top, px.data(), n, n);
}
