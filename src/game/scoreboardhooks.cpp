// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/scoreboardhooks.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <mutex>
#include <utility>

#include "addr/state.h"
#include "addr/world.h"
#include "core/keypixel.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/worldhooks.h"

namespace {
typedef void(__fastcall *ChangeMode_t)(char *status);
typedef void(__fastcall *RefreshLayout_t)(char *status, void *edx, int spells);

// CVXTeamStatus: what the scoreboard shows (+0x24) and the shorter list of the other corner, which hides it (+0x28).
const ptrdiff_t kStatusMode = 0x24, kStatusShort = 0x28;
// CVXGame: not 0 in the games without a scoreboard.
const ptrdiff_t kGameKind = 0xa0;
const int kMargin = 10;

ChangeMode_t g_origPrev = nullptr, g_origNext = nullptr;
std::mutex g_lock;
std::shared_ptr<const ScoreboardPicture> g_picture;
bool g_changed = false;

int &ModeOf(char *status) { return *reinterpret_cast<int *>(status + kStatusMode); }
bool Short(const char *status) { return *reinterpret_cast<const int *>(status + kStatusShort) != 0; }

void Change(char *status, int step)
{
	const RefreshLayout_t refresh = reinterpret_cast<RefreshLayout_t>(addr::kTeamStatusRefreshLayout);
	refresh(status, nullptr, 1);
	ModeOf(status) = ScoreModeAfter(ModeOf(status), step);
	refresh(status, nullptr, 1);
}

void __fastcall HookPrev(char *status)
{
	if (Short(status)) g_origPrev(status);
	else Change(status, -1);
}

void __fastcall HookNext(char *status)
{
	if (Short(status)) g_origNext(status);
	else Change(status, 1);
}

int ReadMode()
{
	__try {
		char *status = *reinterpret_cast<char **>(addr::kTeamStatus);
		const char *game = *reinterpret_cast<const char **>(addr::kGame);
		if (!status || !game || !*reinterpret_cast<void **>(addr::kMap) || *reinterpret_cast<const int *>(game + kGameKind) || Short(status)) return 0;
		return ModeOf(status);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return 0;
	}
}

std::shared_ptr<const ScoreboardPicture> Picture()
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_picture;
}
}

void InstallScoreboard(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kTeamStatusPrevMode, &HookPrev, &g_origPrev) || !HookFunction(addr::kTeamStatusNextMode, &HookNext, &g_origNext)) {
		LogE("render", "scoreboard: its key could not be hooked; it goes through the game's own order");
	}
}

ScoreFigure ScoreboardFigure() { return ScoreFigureOf(ReadMode()); }

void ScoreboardSetPicture(std::shared_ptr<const ScoreboardPicture> picture)
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_picture = std::move(picture);
	g_changed = true;
}

void ScoreboardTick()
{
	{
		std::lock_guard<std::mutex> lock(g_lock);
		if (!g_changed) return;
		g_changed = false;
	}
	if (ReadMode()) WorldScoreboardPlace();
}

bool ScoreboardSize(int &w, int &h)
{
	const auto picture = Picture();
	if (!picture || !picture->w) return false;
	w = picture->w + kMargin;
	h = picture->h + kMargin;
	return true;
}

void ScoreboardPaint(const std::vector<uint16_t *> &rows, int x0, int y0, int x1, int y1, int left, int top)
{
	const auto picture = Picture();
	// The picture of the figure before is not shown under the key that changed it.
	if (!picture || picture->figure != ScoreboardFigure()) return;
	const int from = std::max(x0, left), to = std::min(x1, left + picture->w - 1);
	for (int y = std::max(y0, top); y <= std::min(y1, top + picture->h - 1); y++) {
		uint16_t *row = rows[static_cast<size_t>(y) - y0];
		const uint32_t *px = &picture->px[static_cast<size_t>(y - top) * picture->w];
		for (int x = from; row && x <= to; x++) row[x] = ArgbOver555(row[x], px[x - left]);
	}
}
