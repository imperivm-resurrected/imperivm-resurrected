// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/autoruleset.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>

#include "addr/state.h"
#include "core/config.h"
#include "core/log.h"
#include "game/gamelayout.h"
#include "mods/rulesetauto.h"
#include "mods/mods.h"

namespace {
// A game started and its data has not been freed yet: the ruleset is not given back while it lives (or while the next one is being made).
std::atomic<bool> g_gameEnded{false};

// settings+0xdac: the settings are those of a game being loaded (see game/loadneeded.cpp).
const size_t kSettingsLoading = 0xdac;

const char *OutcomeName(AutoOutcome o)
{
	switch (o) {
	case AutoOutcome::kSwitched: return "switched";
	case AutoOutcome::kCannot: return "kept, not switched";
	case AutoOutcome::kFailed: return "kept, mounting failed";
	default: return "nothing to change";
	}
}
}

void AutoRulesetAtStart(void *game)
{
	g_gameEnded = false;
	if (!game) return;
	const char *settings = *reinterpret_cast<char *const *>(addr::kGameSettings);
	AutoGame g;
	g.enabled = GetConfig().autoRuleset;
	g.kind = GameKindOfVtable(*reinterpret_cast<const uintptr_t *>(game));
	g.saved = settings && (*reinterpret_cast<const int *>(addr::kLoadingSavedGame) || *reinterpret_cast<const int *>(addr::kLoadRequest) ||
		*reinterpret_cast<const int *>(addr::kReplayRequest) || Field<int>(settings, kSettingsLoading));
	if (g.enabled && g.saved) {
		const std::string save = layout::StringValue(reinterpret_cast<const char *>(addr::kSaveName), 260);
		g.savedKnown = !save.empty() && ModsSavedRuleset(save, g.savedEntry);
	}
	else if (g.enabled && settings && (g.kind == GameKind::kAdventure || g.kind == GameKind::kConquest)) {
		// The map of an adventure or a conquest is a file; the pack that has it decides (a map of the game or a loose one has none).
		const MapOrigin origin = ModsMapOrigin(layout::StringValue(settings + 8, 260));
		if (origin.kind == kMapMod) {
			g.mapPack = origin.modFolder;
			g.packEntries = ModsAutoPackEntries(g.mapPack);
		}
	}
	AutoDecision decision;
	std::string detail;
	const AutoOutcome outcome = ModsAutoRulesetStart(g, decision, detail);
	LogI("content", "auto ruleset (%s game%s): %s: %s (%s)", GameKindName(g.kind), g.saved ? ", saved or replay" : "",
		decision.apply ? ("plays " + AutoEntryLabel(decision.target)).c_str() : "the rules mounted are kept", decision.why.c_str(),
		(std::string(OutcomeName(outcome)) + ": " + detail).c_str());
}

void AutoRulesetGameEnded()
{
	g_gameEnded = true;
}

void AutoRulesetTick()
{
	// Not while a game exists: the old one is torn down (and the next one not yet made) when the engine has freed the data of one and kGame is null.
	if (!g_gameEnded || *reinterpret_cast<void *const *>(addr::kGame) || !ModsAutoRulesetActive()) return;
	g_gameEnded = false;
	std::string detail;
	const AutoOutcome outcome = ModsAutoRulesetGiveBack(detail);
	LogI("content", "auto ruleset: the game ended, the rules the player had come back (%s: %s)", OutcomeName(outcome), detail.c_str());
}
