// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/terrainfix.h"

#include <windows.h>

#include <cstdint>

#include "addr/world.h"
#include "core/log.h"

namespace {
// Where the loop's mask pointer goes once it has run past the mask: it only reads, at most a row more, and the game takes it again from
// its locals for the next row.
alignas(16) uint8_t g_zeros[4096] = {};

LONG CALLBACK MaskOverread(EXCEPTION_POINTERS *ep)
{
	const EXCEPTION_RECORD *r = ep->ExceptionRecord;
	CONTEXT *c = ep->ContextRecord;
	if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2 || r->ExceptionInformation[0] != 0) return EXCEPTION_CONTINUE_SEARCH;
	if (c->Eip < addr::kTerrainBlitBlock || c->Eip >= addr::kTerrainBlitBlockEnd) return EXCEPTION_CONTINUE_SEARCH;
	const uint8_t *code = reinterpret_cast<const uint8_t *>(c->Eip);
	// movd mm1, [eax] or mov edx, [eax], reading at eax.
	const bool maskRead = (code[0] == 0x0f && code[1] == 0x6e && code[2] == 0x08) || (code[0] == 0x8b && code[1] == 0x10);
	const uintptr_t at = r->ExceptionInformation[1];
	if (!maskRead || at < c->Eax || at >= c->Eax + 4) return EXCEPTION_CONTINUE_SEARCH;
	c->Eax = static_cast<DWORD>(reinterpret_cast<uintptr_t>(g_zeros));
	return EXCEPTION_CONTINUE_EXECUTION;
}
}

void InstallTerrainFix(bool knownExe)
{
	if (!knownExe) return;
	if (!AddVectoredExceptionHandler(1, MaskOverread)) {
		LogE("game", "land: could not guard the transition masks' reading; the game may still crash drawing the land");
		return;
	}
	LogD("game", "land: reading past a transition mask gets zeros instead of a crash");
}

