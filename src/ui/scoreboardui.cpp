// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/scoreboardui.h"
#include "ui/scoreboardui_view.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "game/gamestats.h"
#include "net/matchseats.h"

namespace {
const DWORD kReadEveryMs = 250, kSeatsEveryMs = 2000, kPaintEveryMs = 1000;

std::mutex g_lock;
std::shared_ptr<const ScoreboardView> g_view;

StatMetric MetricOf(ScoreFigure figure)
{
	switch (figure) {
	case ScoreFigure::Combat: return kStatMilitary;
	case ScoreFigure::Economy: return kStatDevelopment;
	default: return kStatScore;
	}
}

std::shared_ptr<const ScoreboardView> Read(ScoreFigure figure, const std::array<uint64_t, 8> &ids)
{
	std::vector<StatsLivePlayer> live;
	uint32_t clock = 0;
	static StatSample samples[kStatMaxPlayers];
	bool active[kStatMaxPlayers] = {};
	if (!GameStatsLive(live, clock) || !GameStatsReadAll(samples, active)) return nullptr;
	std::vector<ScorePlayer> players;
	for (const StatsLivePlayer &p : live) {
		// The eight seats, as the game does: past them come the natives and wild tribes of the map.
		if (!p.playable || p.info.index >= static_cast<int>(ids.size()) || !active[p.info.index]) continue;
		ScorePlayer s;
		s.index = p.info.index;
		s.team = p.info.team;
		s.value = samples[p.info.index].values[MetricOf(figure)];
		s.rgb = p.info.rgb;
		s.name = p.info.name;
		s.local = p.info.local;
		s.out = p.state == 2;
		s.roomTeam = p.roomTeam;
		players.push_back(std::move(s));
	}
	auto view = std::make_shared<ScoreboardView>();
	view->figure = figure;
	view->teams = ScoreTeams(players, figure == ScoreFigure::Combat);
	view->looks.resize(kStatMaxPlayers);
	for (size_t i = 0; i < ids.size(); i++) {
		if (ids[i]) view->looks[i] = {PatronOf(ids[i]).tier, PlayerBadgeOf(ids[i]), PlayerClanOf(ids[i])};
	}
	return view;
}
}

void ScoreboardUiGameTick()
{
	ScoreboardTick();
	static ScoreFigure shown = ScoreFigure::None;
	static DWORD readAt = 0, seatsAt = 0;
	static std::array<uint64_t, 8> ids = {};
	const ScoreFigure figure = ScoreboardFigure();
	const DWORD now = GetTickCount();
	if (figure == ScoreFigure::None) {
		if (shown == figure) return;
		shown = figure;
		std::lock_guard<std::mutex> lock(g_lock);
		g_view = nullptr;
		return;
	}
	if (figure == shown && now - readAt < kReadEveryMs) return;
	if (shown == ScoreFigure::None || now - seatsAt >= kSeatsEveryMs) {
		seatsAt = now;
		ids = MatchSeatIds();
		std::vector<uint64_t> known;
		std::copy_if(ids.begin(), ids.end(), std::back_inserter(known), [](uint64_t id) { return id != 0; });
		if (!known.empty()) PatronsWatch(known);
	}
	shown = figure;
	readAt = now;
	auto view = Read(figure, ids);
	std::lock_guard<std::mutex> lock(g_lock);
	g_view = std::move(view);
}

void ScoreboardUiFrame(int w, int h)
{
	static std::shared_ptr<const ScoreboardPicture> last;
	static DWORD paintedAt = 0;
	static int paintedW = 0, paintedH = 0;
	std::shared_ptr<const ScoreboardView> view;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		view = g_view;
	}
	if (!view) {
		if (last) ScoreboardSetPicture(nullptr);
		last = nullptr;
		return;
	}
	const DWORD now = GetTickCount();
	// Its figures change once a second, as the game's did.
	if (last && last->figure == view->figure && w == paintedW && h == paintedH && now - paintedAt < kPaintEveryMs) return;
	paintedAt = now;
	paintedW = w;
	paintedH = h;
	auto picture = PaintScoreboard(*view, w, h);
	if (last && picture && last->figure == picture->figure && last->w == picture->w && last->px == picture->px) return;
	last = picture;
	ScoreboardSetPicture(std::move(picture));
}
