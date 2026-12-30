// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Liga Steam contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "hooks/savepack.h"

#include <cstdint>

#include "addr/engine.h"
#include "core/log.h"
#include "hooks/codepatch.h"

// LzisCompress looks back at most 32 KB for text it has already seen. A place never used is null, and from above 2 GB the distance to it
// is negative for a signed comparison: it passed for near, and the game read address zero. Both comparisons become unsigned (jg to ja).
void InstallSavePackFix()
{
	const uint8_t first[] = {0x3d, 0x00, 0x80, 0x00, 0x00, 0x89, 0x5c, 0x24, 0x30, 0x0f, 0x8f, 0x92, 0x00, 0x00, 0x00};
	const uint8_t firstFixed[] = {0x3d, 0x00, 0x80, 0x00, 0x00, 0x89, 0x5c, 0x24, 0x30, 0x0f, 0x87, 0x92, 0x00, 0x00, 0x00};
	const uint8_t next[] = {0x81, 0xfa, 0x00, 0x80, 0x00, 0x00, 0x7f, 0x3f};
	const uint8_t nextFixed[] = {0x81, 0xfa, 0x00, 0x80, 0x00, 0x00, 0x77, 0x3f};
	const bool both = PatchCode(addr::kLzisFirstDistance, first, firstFixed, sizeof(first)) &&
		PatchCode(addr::kLzisNextDistance, next, nextFixed, sizeof(next));
	if (both) LogI("boot", "saves: they are compressed from any address");
	else LogW("boot", "saves: the code that compresses them is not the expected one, saving above 2 GB can close the game");
}
