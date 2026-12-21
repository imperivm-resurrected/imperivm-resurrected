// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "hooks/lzisfix.h"

#include <cstdint>

#include "addr/engine.h"
#include "core/log.h"
#include "hooks/codepatch.h"

namespace {
// LzisCompress, as it is in the game (distance = current position - position in the hash slot; 0 = empty slot):
//   6429a8  cmp eax,0x8000
//   6429b1  jg   642a49      ; 0f 8f 92 00 00 00 -> ja (0f 87 ...)
//   642a02  cmp edx,0x8000
//   642a08  jg   642a49      ; 7f 3f             -> ja (77 3f)
// Every other compare in the function is on lengths, small values, or already unsigned (jb/jae on the addresses).
const uint8_t kNearBefore[] = {0x0f, 0x8f, 0x92, 0x00, 0x00, 0x00};
const uint8_t kNearAfter[] = {0x0f, 0x87, 0x92, 0x00, 0x00, 0x00};
const uint8_t kChainBefore[] = {0x7f, 0x3f};
const uint8_t kChainAfter[] = {0x77, 0x3f};
}

void InstallLzisFix(bool knownExe)
{
	if (!knownExe) return;
	const bool nearDone = PatchCode(addr::kLzisWindowCheckNear, kNearBefore, kNearAfter, sizeof(kNearBefore));
	const bool chainDone = PatchCode(addr::kLzisWindowCheckChain, kChainBefore, kChainAfter, sizeof(kChainBefore));
	if (nearDone && chainDone) LogI("game", "lzis fix: the save compressor compares addresses as unsigned (a buffer above 2 GB no longer crashes it)");
	else LogW("game", "lzis fix: the code of the save compressor is not the one expected (%d, %d); it can crash on a buffer above 2 GB", nearDone, chainDone);
}
