// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

#include "core/league.h"

// The gold crown of who leads a clan or the crested helmet of an officer, in a square of `size` pixels: premultiplied BGRA, top row first.
// Empty for the rest.
std::vector<uint32_t> ClanRolePixels(ClanRole role, int size);
