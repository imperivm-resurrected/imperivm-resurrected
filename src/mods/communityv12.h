// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>

namespace communityv12 {

inline constexpr char kFolder[] = "resurrected-community-v12";
inline constexpr char kMarker[] = ".resurrected-community-v12";
inline constexpr uint64_t kGbId = 730058;
inline constexpr uint64_t kGbFile = 1908860;

bool Installed(const std::string &folder);
void Install();

}
