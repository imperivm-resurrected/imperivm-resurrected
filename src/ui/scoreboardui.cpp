// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/scoreboardui.h"
#include "ui/scoreboardui_view.h"
#include "ui/gamemenuui.h"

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
const DWORD kReadEveryMs = 250, kSeatsEveryMs = 2000, kPaintEveryMs = 1000, kLightEveryMs = 33;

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
	static PaintedScoreboard last;
	static std::shared_ptr<const ScoreboardPicture> shown;
	static DWORD paintedAt = 0, litAt = 0;
	static int paintedW = 0, paintedH = 0;
	std::shared_ptr<const ScoreboardView> view;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		view = g_view;
	}
	// The board of the end of a game and its statistics go over that corner.
	if (GameMenuUiShowsBoard()) view = nullptr;
	if (!view) {
		if (shown) ScoreboardSetPicture(nullptr);
		last = {};
		shown = nullptr;
		return;
	}
	const DWORD now = GetTickCount();
	// Its figures change once a second, as the game's did.
	const bool same = last.picture && last.picture->figure == view->figure && w == paintedW && h == paintedH;
	if (!same || now - paintedAt >= kPaintEveryMs) {
		paintedAt = now;
		paintedW = w;
		paintedH = h;
		PaintedScoreboard painted = PaintScoreboard(*view, w, h);
		// The same one again keeps its picture, which is how the rest knows that nothing changed.
		if (same && painted.picture && last.picture->w == painted.picture->w && last.picture->px == painted.picture->px) painted.picture = last.picture;
		last = std::move(painted);
	}
	else if (now - litAt < kLightEveryMs) return;
	litAt = now;
	std::shared_ptr<const ScoreboardPicture> picture = last.picture ? ShineScoreboard(last, now) : nullptr;
	if (picture == shown) return;
	shown = picture;
	ScoreboardSetPicture(std::move(picture));
}
