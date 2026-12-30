// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/supplyroutes.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <unordered_map>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/diplomacyrules.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/respawnsites.h"
#include "game/supplyflow.h"

namespace {
typedef int *(__fastcall *ObjectPos_t)(void *object, void *edx, int *out);
typedef unsigned(__fastcall *Height_t)(void *map, void *edx, unsigned *position);
typedef char *(__fastcall *Cast_t)(void *base, void *edx, const char *className);
typedef int(__fastcall *IsKindOf_t)(void *cls, void *edx, const char *name);

// CVXMap's settlements (a vector of pointers) and the handle of a settlement's building. CVXMapObj: its handle and class; CVXScriptClass: the
// radius of the ring round it.
const size_t kMapSettlements = 0x4c, kMapSettlementsEnd = 0x50, kSettlementBuilding = 0x8c, kObjClass = 0x3c, kClassRadius = 0x2e0;
// CVXTeleport: the handle of the other cave (GetDestination 005cd930) and the players that have gone through it (HasBeenTraversedBy 005cda20), by
// the bit of each (CVXPlayer +0x18).
const size_t kTeleportTo = 0x208, kTeleportSeen = 0x214, kPlayerBit = 0x18;
// CSelectionManager: the list of handles selected, each node's at +8.
const size_t kSelectedList = 0xf0 + 0x18, kSelectedHandle = 8;
const uint32_t kCaveColor = 0xe8dcc0;
// CVXWarehouse: its handle, its gold and food, and the handle of the one it supplies. CVXWagon: its handle and its load.
const size_t kSupplyHandle = 8, kSupplyGold = 0x18, kSupplyFood = 0x1c, kSupplyTo = 0x38, kWagonHandle = 8, kWagonLoad = 0x1cc;

typedef char *(__fastcall *CreateTransport_t)(char *supply, void *edx, int amount, int resource, int byShip);
CreateTransport_t g_createTransport = nullptr;

// The last mule each settlement sent, by the handle of its supply.
struct Sent {
	uint16_t to = 0, wagon = 0;
	uintptr_t wagonClass = 0;
	unsigned at = 0;
};
std::unordered_map<uint16_t, Sent> g_sent;
bool g_seen = false;
// The map whose routes are hidden, or null.
void *g_hiddenIn = nullptr;
unsigned g_seenAt = 0;

char *__fastcall HookCreateTransport(char *supply, void *edx, int amount, int resource, int byShip)
{
	char *wagon = g_createTransport(supply, edx, amount, resource, byShip);
	if (wagon) {
		g_sent[Field<uint16_t>(supply, kSupplyHandle)] = {Field<uint16_t>(supply, kSupplyTo), Field<uint16_t>(wagon, kWagonHandle),
			Field<uintptr_t>(wagon, 0), RespawnClock()};
	}
	return wagon;
}

char *AsTeleport(char *object)
{
	if (!object || !reinterpret_cast<IsKindOf_t>(addr::kIsKindOfName)(Field<void *>(object, kObjClass), nullptr, "Teleport")) return nullptr;
	char *base = object + Field<int>(Field<char *>(object, 4), 4) + 4;
	return reinterpret_cast<Cast_t>((*reinterpret_cast<void ***>(base))[1])(base, nullptr, *reinterpret_cast<const char **>(addr::kTeleportClassName));
}

bool Selected(const char *object)
{
	const char *manager = *reinterpret_cast<const char *const *>(addr::kSelectionManager);
	const char *list = manager ? Field<const char *>(manager, kSelectedList) : nullptr;
	int n = 0;
	for (const char *node = list ? Field<const char *>(list, 0) : nullptr; node && node != list && n < 16; node = Field<const char *>(node, 0), n++) {
		if (reinterpret_cast<const char *const *>(addr::kHandleTable)[Field<uint16_t>(node, kSelectedHandle)] == object) return true;
	}
	return false;
}
}

void InstallSupplyRoutes(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kCreateTransport, &HookCreateTransport, &g_createTransport)) {
		g_createTransport = nullptr;
		LogE("game", "supply routes: could not follow the mules; every route is shown as if it were sending");
	}
}

void SupplyRoutesForget()
{
	g_sent.clear();
	g_seen = false;
	g_hiddenIn = nullptr;
}

bool SupplyRoutesHidden() { return g_hiddenIn && g_hiddenIn == *reinterpret_cast<void **>(addr::kMap); }

void SupplyRoutesToggleHidden()
{
	g_hiddenIn = SupplyRoutesHidden() ? nullptr : *reinterpret_cast<void **>(addr::kMap);
	LogD("game", "supply routes %s on the map (Alt)", g_hiddenIn ? "hidden" : "shown");
}

bool SupplyIsFlowing(const char *supply)
{
	if (!g_createTransport) return true;
	const unsigned now = RespawnClock();
	if (!g_seen || now < g_seenAt) {
		g_seen = true;
		g_seenAt = now;
	}
	SupplyFlow f;
	f.sinceSeen = now - g_seenAt;
	f.stock = std::max(Field<int>(supply, kSupplyGold), Field<int>(supply, kSupplyFood));
	const auto last = g_sent.find(Field<uint16_t>(supply, kSupplyHandle));
	if (last != g_sent.end() && last->second.to == Field<uint16_t>(supply, kSupplyTo) && last->second.at <= now) {
		const char *wagon = reinterpret_cast<const char *const *>(addr::kHandleTable)[last->second.wagon];
		f.sent = true;
		f.sinceSent = now - last->second.at;
		f.onRoad = wagon && Field<uintptr_t>(wagon, 0) == last->second.wagonClass && Field<int>(wagon, kWagonLoad) > 0;
	}
	return SupplyFlows(f);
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
		r.flows = SupplyIsFlowing(supply);
		r.own = owner == local;
		routes.push_back(r);
	}
}

void ReadCaveLinks(std::vector<SupplyRoute> &links, bool pointed, float px, float py, float reach)
{
	links.clear();
	char *map = *reinterpret_cast<char **>(addr::kMap);
	char *game = *reinterpret_cast<char **>(addr::kGame);
	const char *local = map && game ? layout::LocalPlayer(game) : nullptr;
	if (!local) return;
	const unsigned bit = Field<unsigned>(local, kPlayerBit);
	char **table = reinterpret_cast<char **>(addr::kHandleTable);
	char **it = Field<char **>(map, kMapSettlements), **end = Field<char **>(map, kMapSettlementsEnd);
	for (int n = 0; it && it != end && n < 1024; ++it, ++n) {
		char *building = *it ? table[Field<uint16_t>(*it, kSettlementBuilding)] : nullptr;
		char *cave = AsTeleport(building);
		if (!cave) continue;
		char *other = table[Field<uint16_t>(cave, kTeleportTo)], *otherCave = AsTeleport(other);
		if (!otherCave || other == building || !((Field<unsigned>(cave, kTeleportSeen) | Field<unsigned>(otherCave, kTeleportSeen)) & bit)) continue;
		int ax = 0, ay = 0, bx = 0, by = 0;
		if (!MapObjectPosition(building, ax, ay) || !MapObjectPosition(other, bx, by)) continue;
		SupplyRoute r;
		MapProject(map, ax, ay, r.ax, r.ay);
		const float radius = std::max(reach, static_cast<float>(Field<int>(Field<char *>(building, kObjClass), kClassRadius)));
		const float dx = px - r.ax, dy = (py - r.ay) * 256.0f / 181.0f;
		if (!(pointed && dx * dx + dy * dy <= radius * radius) && !Selected(building)) continue;
		MapProject(map, bx, by, r.bx, r.by);
		r.rgb = kCaveColor;
		links.push_back(r);
	}
}
