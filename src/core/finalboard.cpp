// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/finalboard.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace {
constexpr int kDamageWeight = 45, kKillWeight = 25, kCaptureWeight = 15, kRatioWeight = 15;

int Share(int value, int best, int weight) { return best > 0 ? static_cast<int>(static_cast<int64_t>(std::max(0, value)) * weight * 10 / best) : 0; }

std::string Lower(std::string s)
{
	for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

int Figure(const BoardPlayer &p, int by) { return by == kBoardByKills ? p.killed : p.values[by]; }
int Figure(const BoardTeam &t, int by)
{
	switch (by) {
	case kBoardByKills: return t.killed;
	case kBoardRatio: return BoardRatio(t.killed, t.lost);
	case kBoardDamage: return t.damage;
	case kBoardCaptures: return t.captures;
	case kBoardGold: return t.gold;
	case kBoardFood: return t.food;
	default: {
		int most = 0;
		for (const BoardPlayer &p : t.players) most = std::max(most, Figure(p, by));
		return most;
	}
	}
}
}

int BoardRatio(int killed, int lost)
{
	return static_cast<int>(std::min<int64_t>(static_cast<int64_t>(std::max(0, killed)) * 100 / std::max(1, lost), INT32_MAX));
}

const BoardPlayer *FinalBoard::Player(int index) const
{
	for (const BoardTeam &team : teams) {
		for (const BoardPlayer &p : team.players) {
			if (p.info.index == index) return &p;
		}
	}
	return nullptr;
}

int BoardMerit(const BoardPlayer &p, const FinalBoard &board, int mostKilled)
{
	return Share(p.values[kBoardDamage], board.best[kBoardDamage], kDamageWeight) + Share(p.killed, mostKilled, kKillWeight) +
		Share(p.values[kBoardCaptures], board.best[kBoardCaptures], kCaptureWeight) + Share(p.values[kBoardRatio], board.best[kBoardRatio], kRatioWeight);
}

FinalBoard FinalBoardOf(const StatsHistory &history, const std::vector<StatsPlayerInfo> &players, int winner)
{
	FinalBoard board;
	if (winner < 0) winner = StatsWinningTeam(history, players);
	int mostKilled = 0;
	for (const StatsTeam &team : StatsTeams(players)) {
		BoardTeam t;
		t.id = team.id;
		t.won = winner >= 0 && team.id == winner;
		for (const StatsPlayerInfo &info : team.members) {
			const std::vector<StatSample> &samples = history.Samples(info.index);
			if (samples.empty()) continue;
			const StatSample &last = samples.back();
			BoardPlayer p;
			p.info = info;
			p.killed = last.values[kStatKilled];
			p.lost = last.values[kStatLost];
			p.out = !StatsStillInGame(history, info.index);
			p.values[kBoardRatio] = BoardRatio(p.killed, p.lost);
			p.values[kBoardDamage] = last.values[kStatDamageDealt];
			p.values[kBoardCaptures] = last.values[kStatCaptures];
			p.values[kBoardLevel] = last.values[kStatLevelMax];
			p.values[kBoardGold] = last.values[kStatGoldTotal];
			// The game does not add up the food a player gets: what was spent and what is left. A player out of the game has none left.
			for (const StatSample &s : samples) p.values[kBoardFood] = std::max(p.values[kBoardFood], s.values[kStatFoodSpent] + s.values[kStatFoodHeld]);
			for (int c = 0; c < kBoardColumns; c++) board.best[c] = std::max(board.best[c], p.values[c]);
			mostKilled = std::max(mostKilled, p.killed);
			t.mine = t.mine || info.local;
			t.killed += p.killed;
			t.lost += p.lost;
			t.damage += p.values[kBoardDamage];
			t.captures += p.values[kBoardCaptures];
			t.gold += p.values[kBoardGold];
			t.food += p.values[kBoardFood];
			t.players.push_back(p);
		}
		if (t.players.empty()) continue;
		std::stable_sort(t.players.begin(), t.players.end(), [](const BoardPlayer &a, const BoardPlayer &b) { return a.values[kBoardDamage] > b.values[kBoardDamage]; });
		t.out = std::all_of(t.players.begin(), t.players.end(), [](const BoardPlayer &p) { return p.out; });
		board.players += static_cast<int>(t.players.size());
		board.grouped = board.grouped || t.players.size() > 1;
		board.teams.push_back(std::move(t));
	}
	board.captures = board.best[kBoardCaptures] > 0;
	std::stable_sort(board.teams.begin(), board.teams.end(), [](const BoardTeam &a, const BoardTeam &b) {
		if (a.won != b.won) return a.won;
		if (a.mine != b.mine) return a.mine;
		return a.damage > b.damage;
	});
	for (size_t i = 0; i < board.teams.size(); i++) board.teams[i].number = static_cast<int>(i) + 1;
	int most = 0;
	for (const BoardTeam &team : board.teams) {
		if (winner >= 0 && !team.won) continue;
		for (const BoardPlayer &p : team.players) {
			const int merit = BoardMerit(p, board, mostKilled);
			if (merit <= most) continue;
			most = merit;
			board.mvp = p.info.index;
		}
	}
	return board;
}

void SortBoard(FinalBoard &board, int by, bool desc)
{
	if (by < kBoardByName || by >= kBoardColumns) return;
	const auto before = [&](const auto &a, const auto &b) { return desc ? Figure(a, by) > Figure(b, by) : Figure(a, by) < Figure(b, by); };
	const auto named = [&](const BoardPlayer &a, const BoardPlayer &b) {
		const std::string x = Lower(a.info.name), y = Lower(b.info.name);
		return desc ? x > y : x < y;
	};
	for (BoardTeam &team : board.teams) {
		if (by == kBoardByName) std::stable_sort(team.players.begin(), team.players.end(), named);
		else std::stable_sort(team.players.begin(), team.players.end(), before);
	}
	if (by == kBoardByName) {
		std::stable_sort(board.teams.begin(), board.teams.end(), [&](const BoardTeam &a, const BoardTeam &b) { return named(a.players.front(), b.players.front()); });
	}
	else std::stable_sort(board.teams.begin(), board.teams.end(), before);
}
