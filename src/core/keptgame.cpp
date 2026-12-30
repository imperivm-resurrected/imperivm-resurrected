// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/keptgame.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {
const char kHead[] = "imperivm-game 1";

bool NextLine(const std::string &data, size_t &at, std::string &line)
{
	const size_t end = data.find('\n', at);
	if (end == std::string::npos) return false;
	line = data.substr(at, end - at);
	at = end + 1;
	return true;
}
}

std::string KeptGameEncode(const KeptGame &g)
{
	std::string out = std::string(kHead) + "\n" + std::to_string(g.startSec) + " " + std::to_string(g.endSec) + " " + (g.won ? "1" : "0") + "\n";
	for (const auto &civ : g.civs) out += std::to_string(civ.first) + " " + civ.second + "\n";
	return out + "\n" + StatsEncode(g.history, g.players);
}

bool KeptGameDecode(const std::string &data, KeptGame &out)
{
	out = KeptGame();
	size_t at = 0;
	std::string line;
	if (!NextLine(data, at, line) || line != kHead || !NextLine(data, at, line)) return false;
	long long start = 0, end = 0;
	int won = 0;
	if (sscanf_s(line.c_str(), "%lld %lld %d", &start, &end, &won) != 3 || start <= 0 || end < start) return false;
	out.startSec = start;
	out.endSec = end;
	out.won = won != 0;
	while (NextLine(data, at, line)) {
		if (line.empty()) return StatsDecode(data.substr(at), out.history, out.players);
		const size_t space = line.find(' ');
		const int index = atoi(line.c_str());
		if (space == std::string::npos || index < 0 || index >= kStatMaxPlayers) return false;
		out.civs[index] = line.substr(space + 1);
	}
	return false;
}

std::string KeptGameFile(int64_t startSec)
{
	char name[40];
	snprintf(name, sizeof(name), "%012lld.game", static_cast<long long>(startSec));
	return name;
}

std::vector<std::string> KeptGamesToDrop(std::vector<std::string> files)
{
	std::sort(files.begin(), files.end(), [](const std::string &a, const std::string &b) { return a > b; });
	files.erase(files.begin(), files.begin() + std::min(files.size(), kGamesKept));
	return files;
}
