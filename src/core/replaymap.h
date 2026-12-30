// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

// The map a replay was played on, as its settings name it ("Scenarios/name", without the extension). Empty if the data is no replay.
std::string ReplayMapOf(const std::vector<char> &replay);
