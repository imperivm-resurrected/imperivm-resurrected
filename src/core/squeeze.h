// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

// Data compressed in memory, with its size in front.
std::string Squeeze(const std::string &data);
bool Unsqueeze(const std::string &squeezed, std::string &data);
