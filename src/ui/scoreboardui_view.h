// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <memory>
#include <vector>

#include "core/league.h"
#include "core/scoreboard.h"
#include "game/scoreboardhooks.h"
#include "net/patrons.h"

// The players of the scoreboard with what each wears beside the name, and its picture.
struct ScoreLook {
	PatronTier patron = PatronTier::None;
	LeagueBadge badge;
	ClanMark clan;
};
struct ScoreboardView {
	ScoreFigure figure = ScoreFigure::None;
	std::vector<ScoreTeam> teams;
	// By the index of the player.
	std::vector<ScoreLook> looks;
};
std::shared_ptr<const ScoreboardPicture> PaintScoreboard(const ScoreboardView &view, int screenW, int screenH);
