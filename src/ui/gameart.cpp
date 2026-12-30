// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "ui/gameart.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <tuple>

#include "core/log.h"
#include "core/winpath.h"
#include "ui/fullscreen.h"
#include "ui/gamesprites.h"

using namespace ui;

namespace {

// The pictures, read together the first time one is drawn.
const std::vector<BattleImage> &Arts()
{
	static const std::vector<BattleImage> arts = [] {
		std::vector<BattleImage> out;
		const std::string path = winpath::GameDir() + "\\Packs\\UI.pak";
		std::vector<PakEntry> entries;
		if (!ReadPakIndex(path, entries)) {
			LogW("ui", "game art: UI.pak cannot be read, so the screens go without its pictures");
			return out;
		}
		GameFile pak(path);
		for (int i = 0; GameArtFile(i); i++) {
			out.emplace_back();
			std::vector<uint8_t> file;
			const PakEntry *entry = FindGameFile(entries, std::string("UI\\") + GameArtFile(i));
			if (!entry || !pak.Read(entry->offset, entry->size, file) || !DecodeBattleBmp(file.data(), file.size(), out.back())) {
				out.back() = BattleImage();
				LogW("ui", "game art: UI.pak has no picture %s", GameArtFile(i));
			}
		}
		return out;
	}();
	return arts;
}

}

void DrawGameArt(Painter &p, int x, int y, int h, const char *name, GameArtLook look)
{
	int i = 0;
	while (GameArtName(i) && std::strcmp(GameArtName(i), name) != 0) i++;
	if (!GameArtName(i)) return;
	const int ph = std::max(8, p.S(h)), pw = std::max(7, p.S(GameArtWidth(h, look))), left = p.S(x), top = p.S(y);
	const RECT at = {left, top, left + pw, top + ph};
	if (!RectVisible(p.dc, &at)) return;
	static std::mutex mx;
	static std::map<std::tuple<int, GameArtLook, int, int>, std::vector<uint32_t>> kept;
	std::lock_guard<std::mutex> lock(mx);
	const std::vector<BattleImage> &arts = Arts();
	if (i >= static_cast<int>(arts.size()) || !arts[i].w) return;
	if (kept.size() > 300) kept.clear();
	std::vector<uint32_t> &px = kept[std::make_tuple(i, look, pw, ph)];
	if (px.empty()) px = GameArtPixels(arts[i], GameArtBack(i), look, pw, ph);
	BlendPixels(p.dc, left, top, px.data(), pw, ph);
}

void DrawGameArtAt(Painter &p, int cx, int cy, int h, const char *name, GameArtLook look)
{
	DrawGameArt(p, cx - GameArtWidth(h, look) / 2, cy - h / 2, h, name, look);
}
