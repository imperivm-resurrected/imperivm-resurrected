// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/supplyroutes.h"

#include <cstddef>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "game/diplomacyrules.h"
#include "game/gamelayout.h"

namespace {
typedef int *(__fastcall *ObjectPos_t)(void *object, void *edx, int *out);
typedef unsigned(__fastcall *Height_t)(void *map, void *edx, unsigned *position);
}

// Its slot 0x3c, as the game's own route drawing asks it, called only when its table and the function are the game's.
bool MapObjectPosition(char *object, int &x, int &y)
{
	const uintptr_t vtable = *reinterpret_cast<uintptr_t *>(object);
	if (vtable < addr::kGameRdataBegin || vtable >= addr::kGameRdataEnd) return false;
	const uintptr_t fn = reinterpret_cast<uintptr_t *>(vtable)[0x3c / 4];
	if (fn < addr::kGameTextBegin || fn >= addr::kGameTextEnd) return false;
	int out[4] = {};
	const int *p = reinterpret_cast<ObjectPos_t>(fn)(object, nullptr, out);
	if (!p) return false;
	x = p[0];
	y = p[1];
	return true;
}

void MapProject(void *map, int wx, int wy, int &x, int &y)
{
	unsigned position[] = {static_cast<unsigned>(wx), static_cast<unsigned>(wy)};
	x = wx;
	y = ((wy * 0xb5) >> 8) - static_cast<int>(reinterpret_cast<Height_t>(addr::kGetHeightAt)(map, nullptr, position));
}

// As CVXZoomMap::DrawLinkArrows (006124f0) finds them: the sender's owner shares its control with this player, the sender's supply
// (+0x5c) names an entry (+0x38) whose settlement (+0xc) is another one, still standing (+0x8c, its building), whose owner the sender has
// a ceasefire with.
void ReadSupplyRoutes(std::vector<SupplyRoute> &routes)
{
	routes.clear();
	char *map = *reinterpret_cast<char **>(addr::kMap);
	char *game = *reinterpret_cast<char **>(addr::kGame);
	if (!map || !game) return;
	char *local = layout::LocalPlayer(game);
	if (!local) return;
	const int viewer = Field<int>(local, layout::kPlayerId);
	if (viewer < 0 || viewer >= layout::kPlayerCount) return;
	char **table = reinterpret_cast<char **>(addr::kHandleTable);
	auto handle = [table](char *object, size_t offset) { return table[*reinterpret_cast<unsigned short *>(object + offset)]; };
	char **it = *reinterpret_cast<char ***>(map + 0x4c), **end = *reinterpret_cast<char ***>(map + 0x50);
	for (int n = 0; it && it != end && n < 1024; ++it, ++n) {
		char *from = *it;
		if (!from) continue;
		char *owner = *reinterpret_cast<char **>(from + 0x90);
		if (!owner || !(Field<unsigned>(owner, layout::kPlayerDiplomacy + viewer * 4) & diplomacy::kControl)) continue;
		char *building = handle(from, 0x8c), *supply = handle(from, 0x5c);
		if (!building || !supply) continue;
		char *entry = handle(supply, 0x38);
		char *to = entry ? handle(entry, 0xc) : nullptr;
		if (!to || to == from) continue;
		char *toBuilding = handle(to, 0x8c), *toOwner = *reinterpret_cast<char **>(to + 0x90);
		if (!toBuilding || !toOwner) continue;
		const int toId = Field<int>(toOwner, layout::kPlayerId);
		if (toId < 0 || toId >= layout::kPlayerCount || !(Field<unsigned>(owner, layout::kPlayerDiplomacy + toId * 4) & diplomacy::kCeasefire)) continue;
		int ax = 0, ay = 0, bx = 0, by = 0;
		if (!MapObjectPosition(building, ax, ay) || !MapObjectPosition(toBuilding, bx, by)) continue;
		SupplyRoute r;
		MapProject(map, ax, ay, r.ax, r.ay);
		MapProject(map, bx, by, r.bx, r.by);
		r.rgb = Rgb555ToRgb(Field<unsigned>(owner, layout::kPlayerColor) & 0x7fff);
		routes.push_back(r);
	}
}
