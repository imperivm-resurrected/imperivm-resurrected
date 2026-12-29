// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/scoreboard.h"

#include <algorithm>
#include <iterator>

#include "core/teamcolors.h"

ScoreFigure ScoreFigureOf(int mode)
{
	switch (mode) {
	case 1: return ScoreFigure::Combat;
	case 2:
	case 4: return ScoreFigure::General;
	case 3: return ScoreFigure::Economy;
	default: return ScoreFigure::None;
	}
}

int ScoreModeAfter(int mode, int step)
{
	static const int kOrder[] = {0, 4, 1, 3};
	const int count = static_cast<int>(std::size(kOrder));
	const int *at = std::find(std::begin(kOrder), std::end(kOrder), mode == 2 ? 4 : mode);
	const int from = at == std::end(kOrder) ? 0 : static_cast<int>(at - kOrder);
	return kOrder[((from + step) % count + count) % count];
}

namespace {
// The teams go by alliances: each takes the colour of the room's team of its players, and one agreed during the match a free one. In the order
// of the players, for the colours to stay while the figures change.
void GiveColors(std::vector<ScoreTeam> &teams)
{
	std::vector<ScoreTeam *> order;
	for (ScoreTeam &t : teams) {
		if (teams.size() == 2 || t.players.size() > 1) order.push_back(&t);
	}
	std::sort(order.begin(), order.end(), [](const ScoreTeam *a, const ScoreTeam *b) { return a->id < b->id; });
	bool taken[kTeamCount + 1] = {};
	for (ScoreTeam *t : order) {
		for (int c = 1; c <= kTeamCount && !t->color; c++) {
			if (!taken[c] && std::any_of(t->players.begin(), t->players.end(), [c](const ScorePlayer &p) { return p.roomTeam == c; })) t->color = c;
		}
		taken[t->color] = true;
	}
	if (teams.size() == 2) {
		if (!teams[0].color || !teams[1].color) teams[0].color = teams[1].color = 0;
		return;
	}
	for (ScoreTeam *t : order) {
		for (int c = 1; c <= kTeamCount && !t->color; c++) {
			if (!taken[c]) t->color = c;
		}
		taken[t->color] = true;
	}
}
}

std::vector<ScoreTeam> ScoreTeams(const std::vector<ScorePlayer> &players, bool average)
{
	std::vector<ScoreTeam> teams;
	for (const ScorePlayer &p : players) {
		auto at = std::find_if(teams.begin(), teams.end(), [&](const ScoreTeam &t) { return t.id == p.team; });
		if (at == teams.end()) {
			teams.emplace_back();
			at = std::prev(teams.end());
			at->id = p.team;
		}
		at->own = at->own || p.local;
		at->players.push_back(p);
	}
	for (ScoreTeam &t : teams) {
		std::stable_sort(t.players.begin(), t.players.end(), [](const ScorePlayer &a, const ScorePlayer &b) {
			return a.out != b.out ? b.out : !a.out && a.value > b.value;
		});
		long long total = 0;
		int in = 0;
		for (const ScorePlayer &p : t.players) {
			if (p.out) continue;
			total += p.value;
			in++;
		}
		t.total = static_cast<int>(average && in ? total / in : total);
	}
	std::stable_sort(teams.begin(), teams.end(), [](const ScoreTeam &a, const ScoreTeam &b) { return a.own != b.own ? a.own : a.total > b.total; });
	GiveColors(teams);
	return teams;
}

bool ScoreFaceToFace(const std::vector<ScoreTeam> &teams) { return teams.size() == 2; }

bool ScoreFreeForAll(const std::vector<ScoreTeam> &teams)
{
	return teams.size() > 2 && std::all_of(teams.begin(), teams.end(), [](const ScoreTeam &t) { return t.players.size() == 1; });
}
