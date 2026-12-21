// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/gateblocks.h"

#include <windows.h>

#include <cstdint>

#include "addr/engine.h"
#include "addr/world.h"
#include "core/blockline.h"
#include "core/log.h"
#include "game/gamehook.h"

// A formation goes round the gates that are shut to it: the first time one looks for a way, the game finds which of the links between the
// map's areas each gate cuts (CVXSmartPathfinder::ComputeBlockedPortals 00412540), and for every link of the map it makes a list of points
// from scratch. On a big map that stopped the game for 0.2 s. Here the same links are gone through where they are.
namespace {
// The answers compared with the game's own.
const int kChecks = 2;

template <class T> T &At(void *p, size_t offset) { return *reinterpret_cast<T *>(static_cast<char *>(p) + offset); }

template <class T> struct Vector {
	void *proxy;
	T *first, *last, *end;
	int Size() const { return first ? static_cast<int>(last - first) : 0; }
};
struct Link {
	uint16_t area, portal;
};
struct Area {
	LinePoint centre;
	Vector<Link> links;
	char rest[0x2c - 0x18];
};
// From one area to another: the points between their centres.
struct Portal {
	char head[4];
	Vector<LinePoint> points;
};
// What a gate cuts: the portals' numbers.
struct Blocks {
	char head[8];
	Vector<int> portals;
};
static_assert(sizeof(Area) == 0x2c && sizeof(Portal) == 0x14 && sizeof(Blocks) == 0x18, "the game's own sizes");

// The finder's graph, with its areas and portals.
const size_t kFinderGraph = 8, kGraphAreas = 0x70, kGraphPortals = 0x80;

typedef void(__fastcall *Compute_t)(void *finder, void *edx, void *gate, Blocks *blocks);
typedef void(__fastcall *BlockLine_t)(void *gate, void *edx, LinePoint *a, LinePoint *b);
typedef void(__fastcall *InsertInt_t)(Vector<int> *list, void *edx, int *where, unsigned count, const int *value);
typedef void(__cdecl *Free_t)(void *memory);
Compute_t g_origCompute = nullptr;
int g_checked = 0;
bool g_on = true;

void Compute(void *finder, void *gate, Blocks *blocks)
{
	LinePoint a = {}, b = {};
	reinterpret_cast<BlockLine_t>(addr::kGateBlockLine)(gate, nullptr, &a, &b);
	void *graph = At<void *>(finder, kFinderGraph);
	const Vector<Area> &areas = At<Vector<Area>>(graph, kGraphAreas);
	const Vector<Portal> &portals = At<Vector<Portal>>(graph, kGraphPortals);
	const int count = areas.Size();
	for (int i = 0; i < count; i++) {
		const Area &from = areas.first[i];
		const int links = from.links.Size();
		for (int k = 0; k < links; k++) {
			const Link link = from.links.first[k];
			// Each link is in both areas.
			if (link.area <= i) continue;
			const Vector<LinePoint> &points = portals.first[link.portal].points;
			const int n = points.Size();
			LinePoint p = from.centre;
			bool cut = false;
			for (int j = 0; j <= n && !cut; j++) {
				const LinePoint q = j < n ? points.first[j] : areas.first[link.area].centre;
				cut = SegmentsMeet(a, b, p, q);
				p = q;
			}
			if (!cut) continue;
			const int portal = link.portal;
			reinterpret_cast<InsertInt_t>(addr::kIntVectorInsert)(&blocks->portals, nullptr, blocks->portals.last, 1, &portal);
		}
	}
}

double Ms()
{
	LARGE_INTEGER t, f;
	QueryPerformanceCounter(&t);
	QueryPerformanceFrequency(&f);
	return t.QuadPart * 1000.0 / f.QuadPart;
}

void __fastcall HookCompute(void *finder, void *edx, void *gate, Blocks *blocks)
{
	if (!g_on || blocks->portals.Size()) {
		g_origCompute(finder, edx, gate, blocks);
		return;
	}
	const double start = Ms();
	Compute(finder, gate, blocks);
	if (g_checked >= kChecks) return;
	g_checked++;
	const double ours = Ms() - start;
	Blocks theirs = {};
	g_origCompute(finder, edx, gate, &theirs);
	const int n = theirs.portals.Size();
	bool same = n == blocks->portals.Size();
	for (int i = 0; i < n && same; i++) same = theirs.portals.first[i] == blocks->portals.first[i];
	LogD("game", "gates: the links one cuts (%d) found in %.2f ms, and in %.2f ms by the game", n, ours, Ms() - start - ours);
	if (!same) {
		LogE("game", "gates: %d links cut by one and the game says %d; the game's are used from now on", blocks->portals.Size(), n);
		g_on = false;
		blocks->portals.last = blocks->portals.first;
		g_origCompute(finder, edx, gate, blocks);
	}
	if (theirs.portals.first) reinterpret_cast<Free_t>(addr::kGameFree)(theirs.portals.first);
}
}

void InstallGateBlocks(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kComputeBlockedPortals, &HookCompute, &g_origCompute)) LogE("game", "gates: the links they cut could not be hooked");
}
