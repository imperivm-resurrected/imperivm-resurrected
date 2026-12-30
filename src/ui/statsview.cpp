// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/statsview.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>

#include "ui/emptystate.h"
#include "ui/finalboardview.h"
#include "ui/fullscreen.h"
#include "ui/gameart.h"
#include "ui/leaguemastery.h"
#include "ui/leagueui.h"
#include "ui/playername.h"
#include "ui/widgets.h"

namespace ui {
namespace {

// What a hit of the viewer does, in its argument with a value of its own.
enum Press { kPressView, kPressMetric, kPressZoomOut, kPressTeams, kPressPlayer, kPressChart };
constexpr int kPressValues = 64;
int ArgOf(Press what, int value) { return what * kPressValues + value; }

struct Category {
	const char *name;
	struct Metric {
		StatMetric id;
		const char *label;
	} metrics[4];
};

// After the board, one tab each.
const Category kCategories[] = {
	{"Combat", {{kStatKilled, "Kills"}, {kStatLost, "Losses"}, {kStatDamageDealt, "Damage dealt"}, {kStatDamageTaken, "Damage taken"}}},
	{"Army", {{kStatUnitsAlive, "Units alive"}, {kStatUnitsBuilt, "Units produced"}, {kStatUnitsMax, "Largest army"}, {kStatLevelMax, "Highest level"}}},
	{"Conquest", {{kStatCaptures, "Captures"}, {kStatGoldTotal, "Total gold"}, {kStatGoldSpent, "Gold spent"}, {kStatFoodSpent, "Food spent"}}},
};

constexpr size_t kMaxListedPlayers = 8;

std::vector<StatsPlayerInfo> ListedPlayers(const StatsSnapshot *data, const std::vector<int> &only)
{
	std::vector<StatsPlayerInfo> players;
	if (!data) return players;
	for (const StatsPlayerInfo &info : data->players) {
		if (only.empty() || std::find(only.begin(), only.end(), info.index) != only.end()) players.push_back(info);
		// The table holds the 8 players of a match, as many as the game's own statistics list.
		if (players.size() == kMaxListedPlayers) break;
	}
	return players;
}

ChartSpan LimitsOf(const StatsHistory &history, const std::vector<StatsPlayerInfo> &players)
{
	ChartSpan limits = {history.LastMs(), history.LastMs()};
	for (const StatsPlayerInfo &info : players) {
		const std::vector<StatSample> &samples = history.Samples(info.index);
		if (!samples.empty()) limits.from = std::min<int64_t>(limits.from, samples.front().ms);
	}
	return limits;
}

int64_t MinSpanOf(const StatsHistory &history) { return static_cast<int64_t>(history.IntervalMs()) * 3; }

COLORREF ColorOf(const StatsPlayerInfo &info) { return RGB(info.rgb >> 16 & 255, info.rgb >> 8 & 255, info.rgb & 255); }

std::string TeamName(const StatsTeam &team)
{
	std::string name;
	for (const StatsPlayerInfo &info : team.members) {
		if (!name.empty()) name += " + ";
		name += info.name;
	}
	return name;
}

int LastValue(const StatsHistory &history, int player, StatMetric metric)
{
	const std::vector<StatSample> &samples = history.Samples(player);
	return samples.empty() ? 0 : samples.back().values[metric];
}

// One row of the board: a player, or a team with all its members.
struct BoardRow {
	std::string name;
	COLORREF color = 0;
	bool mine = false, out = false;
	std::vector<StatsPlayerInfo> members;
	int values[4] = {};
};

struct Viewer {
	Painter &p;
	const StatsPane &s;
	const StatsFilters &f;
	const StatsSnapshot &data;
	const StatsHistory &history;
	std::vector<StatsPlayerInfo> players;
	int bottom;

	bool Hidden(const BoardRow &row) const
	{
		return (f.hidden >> row.members.front().index & 1) != 0;
	}

	void Chip(int x, int y, int w, int h, const std::string &label, bool active, int arg)
	{
		const bool hot = !active && p.Hover(x, y, w, h, s.mx, s.my);
		p.WellSegment(x, y, w, h, active, hot);
		p.Font(3);
		p.Text(x + 4, y, w - 8, h, label, active || hot ? pal::text : pal::textDim, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		if (!active) p.AddHit(x, y, w, h, s.action, arg);
	}

	// How a row got to its value, and with `marks` when its players fell.
	ChartSeries Line(const BoardRow &row, StatMetric metric, bool marks)
	{
		ChartSeries line;
		line.name = row.name;
		line.color = row.color;
		line.thick = row.mine;
		for (const StatsPoint &point : StatsTeamSeries(history, row.members, metric)) line.points.push_back({point.ms, point.value});
		for (const StatsElimination &e : marks ? StatsEliminations(history, row.members) : std::vector<StatsElimination>()) {
			const auto after = std::upper_bound(line.points.begin(), line.points.end(), static_cast<int64_t>(e.ms), [](int64_t t, const ChartPoint &c) { return t < c.at; });
			if (!line.points.empty()) line.marks.push_back({e.ms, after == line.points.begin() ? after->value : (after - 1)->value});
		}
		return line;
	}

	// The table on top says the totals; the chart below shows how the selected column got there.
	void Board(std::vector<BoardRow> rows, bool marks, int top)
	{
		const int headH = s.screen ? 38 : 34, count = std::max(1, static_cast<int>(rows.size())), colGap = 14, padIn = 16, mainX = s.x, mainW = s.w, nameW = std::min(340, mainW * 26 / 100);
		// The chart keeps its room under them.
		const int rowH = std::max(28, std::min(s.screen ? 46 : 40, (bottom - top - headH - (s.screen ? 260 : 220)) / count));
		const Category &category = kCategories[f.view - 1];
		const int selected = std::max(0, std::min(3, f.metric));
		std::stable_sort(rows.begin(), rows.end(), [&](const BoardRow &a, const BoardRow &b) {
			return f.sortAscending ? a.values[selected] < b.values[selected] : a.values[selected] > b.values[selected];
		});
		const int tableH = headH + count * rowH + 4;
		PaintGlassCard(p, mainX, top, mainW, tableH, s.card);
		const int colX = mainX + padIn + nameW, colW = (mainW - padIn * 2 - nameW - colGap * 3) / 4;
		int best[4] = {}, lowest[4] = {};
		for (int c = 0; c < 4 && !rows.empty(); c++) lowest[c] = rows.front().values[c];
		for (const BoardRow &row : rows) {
			for (int c = 0; c < 4; c++) {
				best[c] = std::max(best[c], row.values[c]);
				lowest[c] = std::min(lowest[c], row.values[c]);
			}
		}
		const auto leads = [&](const BoardRow &row, int c) {
			if (rows.size() < 2 || best[c] == lowest[c]) return false;
			const StatMetric metric = category.metrics[c].id;
			// For these, having less is what is good.
			if (metric == kStatLost || metric == kStatDamageTaken) return row.values[c] == lowest[c];
			return row.values[c] == best[c];
		};
		for (int c = 0; c < 4; c++) {
			const int x = colX + c * (colW + colGap);
			const bool on = c == selected, hot = !on && p.Hover(x - 6, top, colW + 12, headH, s.mx, s.my);
			if (on) PaintTint(p, x - 6, top + 1, colW + 12, tableH - 2, pal::raised, s.highlight);
			else if (hot) PaintTint(p, x - 6, top + 1, colW + 12, headH - 2, pal::selected, s.highlight);
			p.Font(4);
			p.Text(x, top + (headH - 20) / 2 + 1, colW - 14, 20, category.metrics[c].label, on || hot ? pal::text : pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
			if (on) {
				if (f.sortAscending) p.ArrowUp(x + colW - 11, top + headH / 2 - 3, 9, 7, pal::text);
				else p.ArrowDown(x + colW - 11, top + headH / 2 - 3, 9, 7, pal::text);
			}
			p.AddHit(x - 6, top, colW + 12, headH, s.action, ArgOf(kPressMetric, c));
		}
		int y = top + headH;
		std::vector<ChartSeries> series;
		for (const BoardRow &row : rows) {
			p.Fill(mainX + 14, y, mainW - 28, 1, pal::hairline);
			// A press on the name takes its line off the chart, or puts it back.
			const bool off = Hidden(row);
			if (p.Hover(mainX + 1, y, nameW + padIn - 8, rowH, s.mx, s.my)) PaintTint(p, mainX + 1, y + 1, nameW + padIn - 8, rowH - 1, pal::selected, s.highlight);
			int nx = mainX + padIn;
			// Hollow while its line is off.
			p.Fill(mainX + 1, y + 1, 6, rowH - 1, row.color);
			if (off) p.Fill(mainX + 2, y + 2, 4, rowH - 3, pal::bg);
			if (rowH >= 32 && row.members.size() == 1) {
				const auto civ = data.civs.find(row.members.front().index);
				DrawGameArt(p, nx, y + 4, rowH - 8, CivPortrait(civ == data.civs.end() ? std::string() : civ->second), off ? GameArtLook::Faded : GameArtLook::Tile);
				nx += GameArtWidth(rowH - 8) + 8;
			}
			p.Font(row.mine ? 1 : 3);
			p.AddHit(mainX + 1, y, nameW + padIn - 8, rowH, s.action, ArgOf(kPressPlayer, row.members.front().index));
			PlayerNameLook look;
			look.ink = off || row.out ? pal::textDim : pal::text;
			look.action = s.steam;
			look.arg = row.members.front().index;
			look.mx = s.mx;
			look.my = s.my;
			const auto id = s.ids && row.members.size() == 1 ? s.ids->find(look.arg) : std::map<int, uint64_t>::const_iterator();
			const bool known = s.ids && row.members.size() == 1 && id != s.ids->end();
			PaintPlayerName(p, nx, y + (rowH - 28) / 2, mainX + padIn + nameW - 14 - nx, 28, row.name, known ? id->second : 0, look);
			for (int c = 0; c < 4; c++) {
				const int x = colX + c * (colW + colGap), percent = best[c] > 0 ? static_cast<int>(static_cast<int64_t>(row.values[c]) * 100 / best[c]) : 0;
				const bool leader = leads(row, c);
				if (leader) {
					PaintTint(p, x - 6, y + 1, colW + 12, rowH - 2, pal::selected, s.highlight);
					p.Frame(x - 6, y + 1, colW + 12, rowH - 2, kBoardGoldInk);
				}
				p.Font(leader ? 1 : 3);
				p.Text(x, y + 2, colW, rowH - 11, ShortFigure(row.values[c]), leader ? kBoardGoldInk : pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
				p.Fill(x, y + rowH - 8, colW, 4, leader ? pal::raised : pal::bg);
				const int filled = colW * std::max(0, std::min(100, percent)) / 100;
				if (filled > 0) p.Fill(x, y + rowH - 8, filled, 4, row.color);
			}
			y += rowH;

			if (!off) series.push_back(Line(row, category.metrics[selected].id, marks));
		}
		Chart(series, top + tableH + 10, category.metrics[selected].label);
	}

	void Chart(const std::vector<ChartSeries> &series, int top, const char *title)
	{
		constexpr int titleH = 30;
		PaintGlassCard(p, s.x, top, s.w, bottom - top, s.card);
		PaintSectionLabel(p, s.x + 16, top + 8, s.w / 2, 20, title);
		const ChartSpan limits = LimitsOf(history, players), part = ChartShown(f.chart, limits);
		if (f.chart.zoom.Set()) {
			const int outW = 200, outX = s.x + s.w - outW - 10;
			p.Font(3);
			TextAsIs(p, outX - 200, top + 5, 190, 26, StatsFormatTime(static_cast<uint32_t>(part.from)) + " - " + StatsFormatTime(static_cast<uint32_t>(part.to)), pal::text, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
			Chip(outX, top + 5, outW, 26, "See the whole game", false, ArgOf(kPressZoomOut, 0));
		}
		ChartSpec chart;
		chart.x = s.x;
		chart.y = top + titleH;
		chart.w = s.w;
		chart.h = bottom - chart.y;
		chart.limits = limits;
		chart.minSpan = MinSpanOf(history);
		chart.view = &f.chart;
		chart.action = s.action;
		chart.arg = ArgOf(kPressChart, 0);
		chart.atText = [](int64_t ms) { return StatsFormatTime(static_cast<uint32_t>(ms)); };
		chart.valueText = [](int value) { return ShortFigure(value); };
		chart.markName = Tr("Defeated");
		chart.empty = Tr(series.empty() ? "Every line is hidden." : "The game was too short for a chart.");
		chart.mx = s.mx;
		chart.my = s.my;
		chart.tipTop = s.y;
		PaintLineChart(p, chart, series);
	}

	void Players(int top)
	{
		std::vector<BoardRow> rows;
		for (const StatsPlayerInfo &info : players) {
			BoardRow row;
			row.name = info.name;
			row.color = ColorOf(info);
			row.mine = info.local;
			row.out = !StatsStillInGame(history, info.index);
			row.members.push_back(info);
			for (int c = 0; c < 4; c++) row.values[c] = LastValue(history, info.index, kCategories[f.view - 1].metrics[c].id);
			rows.push_back(row);
		}
		Board(rows, true, top);
	}

	void Teams(int top)
	{
		std::vector<BoardRow> rows;
		for (const StatsTeam &team : StatsTeams(players)) {
			BoardRow row;
			row.name = TeamName(team);
			row.color = ColorOf(team.members.front());
			row.members = team.members;
			row.mine = std::any_of(team.members.begin(), team.members.end(), [](const StatsPlayerInfo &info) { return info.local; });
			row.out = std::none_of(team.members.begin(), team.members.end(), [&](const StatsPlayerInfo &info) { return StatsStillInGame(history, info.index); });
			for (int c = 0; c < 4; c++) {
				const StatMetric metric = kCategories[f.view - 1].metrics[c].id;
				std::vector<int> values;
				for (const StatsPlayerInfo &info : team.members) {
					if (!history.Samples(info.index).empty()) values.push_back(LastValue(history, info.index, metric));
				}
				row.values[c] = StatsCombine(metric, values);
			}
			rows.push_back(row);
		}
		Board(rows, false, top);
	}

	// The board, and under it how strong each one was at every moment, with when each fell.
	void Summary(int top)
	{
		constexpr int kLeastChart = 170, kLeastBoard = 290;
		const FinalBoard board = FinalBoardOf(history, players, data.winner);
		FinalBoardPane pane;
		pane.x = s.x;
		pane.y = top;
		pane.w = s.w;
		pane.h = FinalBoardHeight(board, s.screen);
		pane.board = &board;
		pane.civs = &data.civs;
		pane.screen = s.screen;
		pane.card = s.card;
		pane.ids = s.ids;
		pane.action = s.steam;
		pane.table = s.table;
		pane.mx = s.mx;
		pane.my = s.my;
		const int left = bottom - top - pane.h - 10;
		// Its rows give the chart some of their room before it goes.
		if (left < kLeastChart) pane.h = std::max(kLeastBoard, bottom - top - 10 - kLeastChart);
		const bool chart = bottom - top - pane.h - 10 >= kLeastChart;
		if (!chart) pane.h = bottom - top;
		PaintFinalBoard(p, pane);
		if (!chart) return;
		std::vector<ChartSeries> series;
		for (const StatsPlayerInfo &info : players) {
			BoardRow row;
			row.name = info.name;
			row.color = ColorOf(info);
			row.mine = info.local;
			row.members = {info};
			if (!Hidden(row)) series.push_back(Line(row, kStatArmyStrength, true));
		}
		Chart(series, top + pane.h + 10, "Army strength");
	}
};

}

void PaintStatsView(Painter &p, const StatsPane &s)
{
	static const StatsSnapshot none;
	static const StatsFilters plain;
	const StatsSnapshot &data = s.data ? *s.data : none;
	const StatsFilters &f = s.filters ? *s.filters : plain;
	const int tabH = s.screen ? 44 : 38;
	Viewer v = {p, s, f, data, data.history, ListedPlayers(&data, s.only), s.y + s.h};
	if (data.history.Empty()) {
		PaintGlassCard(p, s.x, s.y, s.w, s.h, s.card);
		PaintEmptyThing(p, s.x, s.y, s.w, s.h, Tr("The game has only just begun."), "standard");
		return;
	}
	std::vector<TabSpec> tabs = {{"Summary", s.action, ArgOf(kPressView, kViewBoard), f.view == kViewBoard, true}};
	for (int i = 0; i < static_cast<int>(std::size(kCategories)); i++) tabs.push_back({kCategories[i].name, s.action, ArgOf(kPressView, i + 1), f.view == i + 1, true});
	const int tabW = std::min(180, s.w * 60 / 100 / static_cast<int>(tabs.size()));
	PaintTabs(p, s.x, s.y, tabs, s.mx, s.my, tabW, tabH);
	p.Fill(s.x, s.y + tabH, s.w, 1, pal::lineStrong);
	const int top = s.y + tabH + 12;
	if (f.view == kViewBoard) {
		v.Summary(top);
		return;
	}
	// Without allies a team is just a player, and it would repeat the same.
	const std::vector<StatsTeam> teams = StatsTeams(v.players);
	const bool anyTeam = std::any_of(teams.begin(), teams.end(), [](const StatsTeam &team) { return team.members.size() > 1; });
	if (anyTeam) {
		constexpr int w = 120, h = 30;
		const int x = s.x + s.w - 2 * w - 4, y = s.y + (tabH - h) / 2;
		v.Chip(x, y, w, h, "By player", !f.teams, ArgOf(kPressTeams, 0));
		v.Chip(x + w + 4, y, w, h, "By team", f.teams, ArgOf(kPressTeams, 1));
	}
	if (anyTeam && f.teams) v.Teams(top);
	else v.Players(top);
}

void StatsViewPress(StatsFilters &f, int arg, const RECT &hit, int mouseX)
{
	const int value = arg % kPressValues;
	switch (arg / kPressValues) {
	case kPressView:
		if (f.view != value) f.metric = 0;
		f.view = value;
		f.sortAscending = false;
		break;
	case kPressMetric:
		f.sortAscending = f.metric == value && !f.sortAscending;
		f.metric = value;
		break;
	case kPressZoomOut: f.chart.zoom = ChartSpan(); break;
	case kPressTeams: f.teams = value != 0; break;
	case kPressPlayer: f.hidden ^= 1u << value; break;
	case kPressChart: ChartPress(f.chart, hit, mouseX); break;
	default: break;
	}
}

void StatsViewRelease(StatsFilters &f, const StatsSnapshot *data, const std::vector<int> &only, int mouseX)
{
	if (data) ChartRelease(f.chart, mouseX, LimitsOf(data->history, ListedPlayers(data, only)), MinSpanOf(data->history));
	else f.chart.dragX = -1;
}

}
