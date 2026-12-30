// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <cstddef>

#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/mapfog.h"
#include "game/povfog.h"
#include "game/worldhooks.h"

namespace {
// CVXGame settings and CVXFog's local drawing options. The replay loader clears both drawing flags for the neutral viewer.
constexpr size_t kGameNoFog = 0x208, kGameFog = 0x44d4;
constexpr size_t kFogRect = 0xa8, kFogShades = 0xc8, kFogNextShades = 0xcc, kFogVisible = 0xd4, kExplorationVisible = 0xd8;
const void *g_game = nullptr;
int g_player = -1;
bool g_ready = false;

using Refresh = void(__fastcall *)(void *);
using DrawFog = void(__fastcall *)(void *, void *, void *, void *);
using UpdateFog = int(__fastcall *)(void *, void *, int);
using HidesObject = int(__fastcall *)(void *, void *, void *);
using MoveFog = int(__fastcall *)(void *);
using UpdateZoom = void *(__fastcall *)(void *);
DrawFog g_draw = nullptr;
UpdateFog g_update = nullptr;
HidesObject g_hides = nullptr;
MoveFog g_move = nullptr;
UpdateZoom g_zoom = nullptr;
Refresh g_outline = nullptr;

char *Game() { return *reinterpret_cast<char **>(addr::kGame); }

void __fastcall DrawWorldFog(void *fog, void *edx, void *surface, void *rect)
{
	// The continuous zoom draws its own fog over its world (game/worldhooks.h).
	if (WorldSilencePainting()) return;
	WithPovFog([&] { g_draw(fog, edx, surface, rect); });
}

int __fastcall UpdateWorldFog(void *fog, void *edx, int elapsed)
{
	return WithPovFog([&] { return g_update(fog, edx, elapsed); });
}

int __fastcall WorldFogHidesObject(void *fog, void *edx, void *object)
{
	return WithPovFog([&] { return g_hides(fog, edx, object); });
}

int __fastcall MoveWorldFog(void *fog)
{
	return WithPovFog([&] { return g_move(fog); });
}

void *__fastcall UpdateZoomMap(void *zoom)
{
	return WithPovFog([&] { return g_zoom(zoom); });
}

// On a timer of its own, out of the map's update: as the neutral viewer it showed again every outline that the update had hidden.
void __fastcall UpdateOutlineIcon(void *icon)
{
	WithPovFog([&] { g_outline(icon); });
}

void RefreshView(char *fog, void *manager)
{
	if (g_player >= 0 && Field<void *>(fog, kFogShades) && Field<void *>(fog, kFogNextShades)) {
		using Resample = void(__fastcall *)(void *, void *, const void *, int);
		reinterpret_cast<Resample>(addr::kWorldFogResample)(fog, nullptr, fog + kFogRect, 1);
	}
	reinterpret_cast<Refresh>(addr::kWorldFogRefreshObjects)(fog);
	reinterpret_cast<Refresh>(addr::kVisibleMgrInvalidateMap)(manager);
}
}

PovFogView BeginPovFog()
{
	char *game = Game();
	if (g_player < 0 || !game || game != g_game) return {};
	char *fog = Field<char *>(game, kGameFog);
	if (!fog) return {};
	const PovFogView view = {game, fog, layout::LocalPlayer(game), Field<int>(fog, kFogVisible), Field<int>(fog, kExplorationVisible)};
	// Only the visual routines borrow the followed player. The replay still simulates and receives input as the neutral viewer.
	At<char *>(game, layout::kGameLocalPlayer) = layout::PlayerAt(game, g_player);
	At<int>(fog, kFogVisible) = Field<int>(game, kGameNoFog) == 0;
	At<int>(fog, kExplorationVisible) = 1;
	return view;
}

void EndPovFog(const PovFogView &view)
{
	if (!view.game || view.game != Game() || view.fog != Field<char *>(view.game, kGameFog)) return;
	At<char *>(view.game, layout::kGameLocalPlayer) = view.player;
	At<int>(view.fog, kFogVisible) = view.fogVisible;
	At<int>(view.fog, kExplorationVisible) = view.explorationVisible;
}

void PovFogFollow(const void *game, int player)
{
	if (!g_ready) return;
	if (!game || static_cast<unsigned>(player) >= layout::kSettingsEntryCount) player = -1;
	if (game == g_game && player == g_player) return;
	if (player >= 0 || g_player >= 0) ZoomFogViewerChanged();
	const bool redraw = player >= 0 || (g_player >= 0 && game == g_game);
	g_game = game;
	g_player = player;
	if (!redraw || game != Game()) return;
	char *fog = Field<char *>(game, kGameFog);
	void *manager = *reinterpret_cast<void **>(addr::kVisibleMgr);
	if (fog && manager) WithPovFog([&] { RefreshView(fog, manager); });
}

void InstallPovFog(bool knownExe)
{
	if (!knownExe) return;
	g_ready = HookFunction(addr::kWorldFogDraw, &DrawWorldFog, &g_draw) &&
		HookFunction(addr::kWorldFogHidesObject, &WorldFogHidesObject, &g_hides) &&
		HookFunction(addr::kWorldFogViewChanged, &MoveWorldFog, &g_move) &&
		HookFunction(addr::kWorldFogUpdate, &UpdateWorldFog, &g_update) &&
		HookFunction(addr::kZoomMapUpdate, &UpdateZoomMap, &g_zoom) &&
		HookFunction(addr::kZoomOutlineIconUpdateVisibility, &UpdateOutlineIcon, &g_outline);
	LogAt(g_ready ? kLogInfo : kLogError, "spectator", "player fog: %s", g_ready ? "ready" : "NOT available");
}
