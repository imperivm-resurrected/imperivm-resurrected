// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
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
// Where a patron's light crosses the picture: the laurel and the name of a row, each with its colour, in pixels of it.
struct ScoreShine {
	int left = 0, name = 0, right = 0, top = 0, bottom = 0;
	PatronTier tier = PatronTier::None;
};
struct PaintedScoreboard {
	std::shared_ptr<const ScoreboardPicture> picture;
	std::vector<ScoreShine> shines;
	float scale = 1;
};
PaintedScoreboard PaintScoreboard(const ScoreboardView &view, int screenW, int screenH);
// The picture with the light where it is at that moment; the same one while it rests.
std::shared_ptr<const ScoreboardPicture> ShineScoreboard(const PaintedScoreboard &painted, uint32_t now);
