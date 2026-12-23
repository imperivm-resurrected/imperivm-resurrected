// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/zoomsharp.h"

#define NOMINMAX
#include <windows.h>
#include <intrin.h>

#include <cstdint>

#include "addr/engine.h"
#include "addr/state.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/log.h"
#include "game/controls.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "game/worldcam.h"
#include "game/zoomheroes.h"
#include "hooks/codepatch.h"

namespace {
typedef void(__cdecl *Generate_t)(void *file, void *progress);

Generate_t g_origGenerate = nullptr;
// Read by ShiftStub: set while InitMapView makes the picture of a map that has none.
volatile int g_sharpNow = 0;
bool g_sharpFailed = false;

void *g_origPlotDot = nullptr;
uintptr_t g_objColorFn = addr::kZoomMapGetObjColor;

// The shift of GenerateMiniMapImage, in place of `sar eax, 0Ah; xor ecx, ecx` (EAX: the world's width plus its rounding). One more bit
// of shift is one zoom set finer and twice the picture's width; it is taken only while the result still asks for zoom8 or coarser
// (width >> 11 at least 4), the finest set the game ships.
__declspec(naked) void ShiftStub()
{
	__asm {
		cmp g_sharpNow, 0
		je plain
		mov ecx, eax
		sar ecx, 11
		cmp ecx, 4
		jl plain
		mov eax, ecx
		xor ecx, ecx
		ret
	plain:
		sar eax, 10
		xor ecx, ecx
		ret
	}
}

void __cdecl HookGenerate(void *file, void *progress)
{
	const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress());
	// With the zoom the big map is not seen: its picture is the game's, which takes less of the loading.
	const bool zoom = ControlsLiveMap() && WorldCamPresenterReady();
	const bool sharp = !zoom && !g_sharpFailed && from >= addr::kInitMapView && from < addr::kInitMapViewEnd;
	const DWORD t0 = GetTickCount();
	g_sharpNow = sharp ? 1 : 0;
	__try {
		g_origGenerate(file, progress);
	}
	__finally {
		g_sharpNow = 0;
	}
	if (!sharp) return;
	static int logged = 0;
	if (logged++ >= 8) return;
	char *map = *reinterpret_cast<char **>(addr::kMap);
	char *picture = map ? At<char *>(map, 0x3c) : nullptr;
	if (picture) LogI("game", "big map: sharp picture %d x %d made in %lu ms", At<int>(picture, 8), At<int>(picture, 0xc), GetTickCount() - t0);
	else LogW("game", "big map: no picture after making the sharp one");
}

__declspec(naked) unsigned __cdecl ObjectColor(char *object)
{
	__asm {
		push esi
		mov esi, [esp+8]
		call dword ptr [g_objColorFn]
		pop esi
		ret
	}
}

// ZoomMapGetObjColor's colours for an object in the selection (or a troop of a hero in it): white, or blue in one mode of the game.
const unsigned short kSelectedWhite = 0x7fff, kSelectedBlue = 0x2fef;

// Each object the game plots on the big map, before it draws its dot: the heroes are drawn over the picture (game/zoomheroes.h), and
// their dot is left out. 1 to leave it out.
int __cdecl NotePlotted(char *object)
{
	if (!object) return 0;
	unsigned short color = 0;
	__try {
		color = static_cast<unsigned short>(ObjectColor(object));
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
	return ZoomHeroesPlotted(object, color == kSelectedWhite || color == kSelectedBlue) ? 1 : 0;
}

__declspec(naked) void HookPlotUnitDot()
{
	__asm {
		push eax
		push eax
		call NotePlotted
		add esp, 4
		test eax, eax
		pop eax
		jnz skip
		jmp dword ptr [g_origPlotDot]
	skip:
		ret
	}
}
}

void InstallZoomSharp(bool knownExe)
{
	if (!knownExe) return;
	static const uint8_t kShift[5] = {0xc1, 0xf8, 0x0a, 0x33, 0xc9};
	uint8_t call[5];
	CallBytes(call, addr::kMiniMapShiftSite, reinterpret_cast<uintptr_t>(&ShiftStub));
	if (!HookFunction(addr::kGenerateMiniMapImage, &HookGenerate, &g_origGenerate)) {
		LogE("game", "big map: could not hook the making of its picture; it stays at the game's size");
	} else if (!PatchCode(addr::kMiniMapShiftSite, kShift, call, sizeof(call))) {
		g_sharpFailed = true;
		LogE("game", "big map: the code that sizes its picture is not the expected one; it stays at the game's size");
	}
	if (!HookFunction(addr::kZoomMapPlotUnitDot, &HookPlotUnitDot, &g_origPlotDot)) {
		LogE("game", "big map: could not hook the drawing of units; heroes stay as the game's dots");
	}
}
