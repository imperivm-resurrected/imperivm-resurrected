// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <vector>

#include "core/clanemblem.h"

// The metal frame a clan's level gives its emblem: a border that follows the shape of the shield, what crowns it and, at its foot, the
// plate its level is written on. Pictures only, premultiplied BGRA, top row first; it goes over the emblem, whose own box
// (kClanBoxW x kClanBoxH) is at (kClanFrameX, kClanFrameY) of this one.
constexpr int kClanFrameW = 148, kClanFrameH = 170, kClanFrameX = 24, kClanFrameY = 34;
std::vector<uint32_t> ClanFramePixels(int shape, ClanFrame frame, int w, int h);
// The middle of the plate in that box, and the ink that reads on it.
double ClanPlateY(int shape);
uint32_t ClanPlateInk(ClanFrame frame);
