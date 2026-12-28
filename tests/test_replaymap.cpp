// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "core/replaymap.h"

namespace {
// The start of a real replay of the game's 1.40: magic, build, kind, version of its settings and the map.
std::vector<char> Replay(const std::string &map, char kind = 4)
{
	std::string data("gsxv\x00\x28\x01\x00", 8);
	data += std::string{kind, 0, 0, 0, 0x4b, 0, static_cast<char>(map.size()), 0, 0, 0} + map + std::string("\x01\x00\x00", 3);
	return std::vector<char>(data.begin(), data.end());
}
}

int main()
{
	CHECK_EQ(ReplayMapOf(Replay("Scenarios/iwc_010031C")), std::string("Scenarios/iwc_010031C"));
	CHECK_EQ(ReplayMapOf(Replay("Packs/RandomMap")), std::string("Packs/RandomMap"));
	CHECK_EQ(ReplayMapOf(Replay("Scenarios/iwc_010031C", 1)), std::string());
	CHECK_EQ(ReplayMapOf({}), std::string());
	std::vector<char> cut = Replay("Scenarios/iwc_010031C");
	cut.resize(24);
	CHECK_EQ(ReplayMapOf(cut), std::string());
	return test::Summary("replaymap");
}
