// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

namespace ui {
// A computer's desktop with its windows and its bar, for the drawings of the options: w x h pixels, 0xRRGGBB.
std::vector<uint32_t> DesktopPicture(int w, int h);
// A window of another program, by itself.
std::vector<uint32_t> ProgramPicture(int w, int h);
}
