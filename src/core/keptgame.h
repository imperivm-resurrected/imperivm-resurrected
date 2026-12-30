// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/statshistory.h"

// How many of the last games keep all their numbers, on this computer and on the league.
constexpr size_t kGamesKept = 5;

// One of the last games of this computer, with everything its statistics show: when the local player started and ended it (seconds since
// 1970), as the notes of the games say it (MatchNote), and the civilization of each player by their index, as the league writes them.
struct KeptGame {
	int64_t startSec = 0, endSec = 0;
	bool won = false;
	std::map<int, std::string> civs;
	StatsHistory history;
	std::vector<StatsPlayerInfo> players;
};
std::string KeptGameEncode(const KeptGame &g);
// False for a damaged file, or of another version.
bool KeptGameDecode(const std::string &data, KeptGame &out);
// The name of its file, which sorts by when it started; and which of the files there are go so that the newest kGamesKept stay.
std::string KeptGameFile(int64_t startSec);
std::vector<std::string> KeptGamesToDrop(std::vector<std::string> files);
