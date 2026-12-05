// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <set>

#include "core/teamcolors.h"

namespace {

// [PlayerColors] of the game, id1 to id12: red, yellow, green, cyan, magenta, brown, teal, orange, forest, blue, purple, peach.
const uint32_t kVanilla[kTeamColorPalette] = {0xff0000, 0xffff00, 0x00ff00, 0x00ffff, 0xff7fff, 0x783c14,
	0x009b9b, 0xff7f00, 0x007f00, 0x0000ff, 0x7f00ff, 0xffb978};
enum { kRed, kYellow, kGreen, kCyan, kMagenta, kBrown, kTeal, kOrange, kForest, kBlue, kPurple, kPeach };

bool Distinct(const std::array<int, kTeamColorSlots> &out, const bool (&used)[kTeamColorSlots])
{
	std::set<int> seen;
	for (int i = 0; i < kTeamColorSlots; i++) {
		if (!used[i]) {
			if (out[i] != -1) return false;
			continue;
		}
		if (out[i] < 0 || out[i] >= kTeamColorPalette || !seen.insert(out[i]).second) return false;
	}
	return true;
}

bool In(int c, std::initializer_list<int> family)
{
	for (int f : family) {
		if (c == f) return true;
	}
	return false;
}

void FourAgainstFour()
{
	const int team[kTeamColorSlots] = {1, 2, 1, 2, 1, 2, 1, 2};
	const bool used[kTeamColorSlots] = {true, true, true, true, true, true, true, true};
	const auto out = TeamColorsFor(kVanilla, team, used);
	CHECK(Distinct(out, used));
	// Warm against cool, each team led by its own colour.
	CHECK_EQ(out[0], static_cast<int>(kRed));
	CHECK_EQ(out[1], static_cast<int>(kBlue));
	for (int i = 0; i < kTeamColorSlots; i += 2) CHECK(In(out[i], {kRed, kOrange, kBrown, kPeach}));
	for (int i = 1; i < kTeamColorSlots; i += 2) CHECK(In(out[i], {kBlue, kCyan, kTeal, kPurple}));
}

void FourTeams()
{
	const int team[kTeamColorSlots] = {1, 1, 2, 2, 3, 3, 4, 4};
	const bool used[kTeamColorSlots] = {true, true, true, true, true, true, true, true};
	const auto out = TeamColorsFor(kVanilla, team, used);
	CHECK(Distinct(out, used));
	CHECK_EQ(out[0], static_cast<int>(kRed));
	CHECK_EQ(out[2], static_cast<int>(kBlue));
	CHECK_EQ(out[4], static_cast<int>(kGreen));
	CHECK_EQ(out[6], static_cast<int>(kYellow));
	CHECK(In(out[5], {kForest, kTeal, kCyan}));
}

void WithoutTeamsAndEmptySlots()
{
	const int team[kTeamColorSlots] = {1, 0, 2, 0, 1, 0, 0, 0};
	const bool used[kTeamColorSlots] = {true, true, true, false, true, true, false, false};
	const auto out = TeamColorsFor(kVanilla, team, used);
	CHECK(Distinct(out, used));
	CHECK_EQ(out[3], -1);
	CHECK_EQ(out[6], -1);
	CHECK_EQ(out[0], static_cast<int>(kRed));
	CHECK_EQ(out[2], static_cast<int>(kBlue));
	// Those without a team stay clear of red and blue.
	CHECK(!In(out[1], {kOrange, kBrown, kPeach, kPurple}));
}

void CommunityModPalette()
{
	// The Community Mod makes id7 a dark red instead of teal.
	uint32_t palette[kTeamColorPalette];
	for (int i = 0; i < kTeamColorPalette; i++) palette[i] = kVanilla[i];
	palette[kTeal] = 0x9a000a;
	const int team[kTeamColorSlots] = {1, 2, 1, 2, 1, 2, 1, 2};
	const bool used[kTeamColorSlots] = {true, true, true, true, true, true, true, true};
	const auto out = TeamColorsFor(palette, team, used);
	CHECK(Distinct(out, used));
	// The dark red goes to the reds, never to the blues.
	for (int i = 1; i < kTeamColorSlots; i += 2) CHECK(out[i] != static_cast<int>(kTeal));
	CHECK(In(out[2], {kTeal, kBrown, kPeach, kOrange}));
}

}

// Weighted as the room weighs two colours a player picks (game/roomcolors.cpp): shades of one team must not be too close for it.
bool FarEnough(uint32_t a, uint32_t b)
{
	const int dr = static_cast<int>((a >> 16) & 0xff) - static_cast<int>((b >> 16) & 0xff);
	const int dg = static_cast<int>((a >> 8) & 0xff) - static_cast<int>((b >> 8) & 0xff);
	const int db = static_cast<int>(a & 0xff) - static_cast<int>(b & 0xff);
	return 2 * dr * dr + 4 * dg * dg + 3 * db * db >= 3 * 60 * 60;
}

void ShadesOfEachTeam()
{
	const int team[kTeamColorSlots] = {1, 1, 1, 1, 2, 2, 0, 3};
	const bool used[kTeamColorSlots] = {true, true, true, true, true, true, true, false};
	const auto out = TeamShadesFor(team, used);
	// Without a team or a player: the palette's colour.
	CHECK_EQ(out[6], 0u);
	CHECK_EQ(out[7], 0u);
	// The four of team 1 are reds, all of them told apart; team 2 is blue.
	for (int i = 0; i < 4; i++) {
		CHECK(((out[i] >> 16) & 0xff) > (out[i] & 0xff));
		for (int j = i + 1; j < 4; j++) CHECK(FarEnough(out[i], out[j]));
	}
	CHECK((out[4] & 0xff) > ((out[4] >> 16) & 0xff));
	CHECK(FarEnough(out[4], out[5]));
	// Every shade of every team against every other.
	int all[kTeamColorSlots] = {1, 1, 1, 1, 2, 2, 2, 2};
	const bool full[kTeamColorSlots] = {true, true, true, true, true, true, true, true};
	for (int a = 1; a <= 4; a++) {
		for (int b = 1; b <= 4; b++) {
			for (int i = 0; i < 4; i++) all[i] = a;
			for (int i = 4; i < 8; i++) all[i] = b;
			const auto s = TeamShadesFor(all, full);
			for (int i = 0; i < kTeamColorSlots; i++) {
				for (int j = i + 1; j < kTeamColorSlots; j++) {
					if (a != b || (i < 4) == (j < 4)) CHECK(s[i] == s[j] || FarEnough(s[i], s[j]));
				}
			}
		}
	}
}

int main()
{
	CHECK(IsReservedPlayerColor(0xffffff));
	CHECK(IsReservedPlayerColor(0x808080));
	CHECK(IsReservedPlayerColor(0xf0f4ee));
	CHECK(IsReservedPlayerColor(0x000000));
	CHECK(IsReservedPlayerColor(0x010101));
	CHECK(IsReservedPlayerColor(0x070307));
	CHECK(IsReservedPlayerColor(0x101010));
	CHECK(!IsReservedPlayerColor(0x000018));
	for (uint32_t rgb : kVanilla) CHECK(!IsReservedPlayerColor(rgb));
	uint32_t mostlyGrey[kTeamColorPalette];
	for (auto &rgb : mostlyGrey) rgb = 0x909090;
	mostlyGrey[0] = 0;
	mostlyGrey[1] = 0x010101;
	mostlyGrey[4] = 0xee5500;
	const int teams[kTeamColorSlots] = {1, 0};
	const bool used[kTeamColorSlots] = {true, true};
	const auto picks = TeamColorsFor(mostlyGrey, teams, used);
	CHECK_EQ(picks[0], 4);
	CHECK_EQ(picks[1], -1);
	ShadesOfEachTeam();
	FourAgainstFour();
	FourTeams();
	WithoutTeamsAndEmptySlots();
	CommunityModPalette();
	return test::Summary("teamcolors");
}
