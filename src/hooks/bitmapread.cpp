// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "hooks/bitmapread.h"

#include <cstdint>

#include "addr/engine.h"
#include "core/log.h"
#include "hooks/codepatch.h"

namespace {
// LoadBitmapFromStream sets its palette to null here, but not its header's buffer and its bitmap: with a file it cannot read as a .bmp
// it freed whatever the stack had in them. The notes of the Imperivm II campaigns name an .rle icon. All three become null; the eax
// and ecx of the read that follows stay as they are.
__declspec(naked) void ClearLocals()
{
	__asm {
		mov dword ptr [esp + 0x4c], 0
		mov dword ptr [esp + 0x20], 0
		mov dword ptr [esp + 0x24], 0
		ret
	}
}
}

void InstallBitmapReadFix()
{
	const uint8_t original[] = {0xc7, 0x44, 0x24, 0x48, 0x00, 0x00, 0x00, 0x00};
	uint8_t patch[] = {0xe8, 0x00, 0x00, 0x00, 0x00, 0x90, 0x90, 0x90};
	CallBytes(patch, addr::kBitmapReadLocals, reinterpret_cast<uintptr_t>(&ClearLocals));
	if (PatchCode(addr::kBitmapReadLocals, original, patch, sizeof(patch))) LogI("boot", "pictures: a file that is not a .bmp is left out");
	else LogW("boot", "pictures: the code that reads a .bmp is not the expected one, left as is");
}
