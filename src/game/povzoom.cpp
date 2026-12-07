// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <cstdint>

#include "addr/engine.h"
#include "addr/state.h"
#include "addr/world.h"
#include "game/povzoom.h"

namespace {
// ShowZoomMap and HideZoomMap in RegisterZoomMapScriptFunctions dispatch these local UI methods. Slot 0x34 reads visibility.
constexpr int kShow = 0x10 / 4, kHide = 0x14 / 4, kShown = 0x34 / 4;
constexpr int kSlots[] = {kShow, kHide, kShown};
using ZoomAction = void(__fastcall *)(void *);
using ZoomShown = int(__fastcall *)(void *);

void *ReplayMap(const void *game)
{
	__try {
		if (!game || game != *reinterpret_cast<void **>(addr::kGame) || !reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)()) return nullptr;
		void *map = *reinterpret_cast<void **>(addr::kZoomMapGlobal);
		if (!map) return nullptr;
		const uintptr_t table = *reinterpret_cast<uintptr_t *>(map);
		if (table < addr::kGameRdataBegin || table > addr::kGameRdataEnd - (kShown + 1) * sizeof(uintptr_t)) return nullptr;
		const auto *slots = reinterpret_cast<const uintptr_t *>(table);
		for (int slot : kSlots) {
			if (slots[slot] < addr::kGameTextBegin || slots[slot] >= addr::kGameTextEnd) return nullptr;
		}
		return map;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

bool MapVisible(void *map)
{
	return reinterpret_cast<ZoomShown>((*reinterpret_cast<void ***>(map))[kShown])(map) != 0;
}
}

bool PovZoomFollow(const void *game, int player, bool strategicMap)
{
	static const void *lastGame = nullptr, *lastMap = nullptr;
	static PovZoomState state;
	if (player < 0 && !state.Following()) return false;
	void *map = ReplayMap(game);
	if (!map || game != lastGame || map != lastMap) {
		state = {};
		lastGame = game;
		lastMap = map;
	}
	if (!map) return false;
	__try {
		return state.Update(player, strategicMap, MapVisible(map), [map](bool show) {
			reinterpret_cast<ZoomAction>((*reinterpret_cast<void ***>(map))[show ? kShow : kHide])(map);
			return MapVisible(map);
		});
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		state = {};
		return false;
	}
}
