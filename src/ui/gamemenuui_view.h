// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "game/gamestats.h"
#include "ui/statsview.h"
#include "ui/uikit.h"

namespace ui { struct PanelRender; }

namespace gamemenuui {

enum Action { kActNone, kActButton, kActYes, kActNo, kActStats, kActSteam, kActTable };

struct Row {
	int id = 0;
	std::string label;
	// The one of the row of buttons under the board, where a word has to do.
	std::string shortLabel;
	bool enabled = true;
	bool strong = false;
	bool startsGroup = false;
};

struct View {
	int mouseX = -1, mouseY = -1;
	std::string title = "MENU";
	int titleSpacing = 6;
	std::vector<std::string> notes;
	std::vector<Row> rows;
	std::string question;
	ui::StatsFilters stats;
	std::vector<int> statsPlayers;
	// The Steam account of the players that is known, by their index.
	std::map<int, uint64_t> ids;
	std::shared_ptr<const StatsSnapshot> statsData;
};

constexpr int kMenuW = 460, kConfirmW = 560, kConfirmH = 220, kStatsW = 1240, kStatsH = 800, kBoardW = 1240;
constexpr int kStatsClose = 8;

int MenuHeight(const View &v);
// The end of a game goes with its board, unless there is nothing to put on it.
bool HasBoard(const View &v);
int BoardHeight(const View &v);
void PaintEndBoard(ui::Painter &p, const View &v);
void PaintMenu(ui::Painter &p, const View &v);
void PaintConfirm(ui::Painter &p, const View &v);
void PaintStatistics(ui::Painter &p, const View &v);

}
