// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/rulesetauto.h"

#include <algorithm>
#include <cctype>

namespace {
bool SameText(const std::string &a, const std::string &b)
{
	return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return tolower(x) == tolower(y); });
}

AutoDecision Keep(const char *why)
{
	AutoDecision d;
	d.why = why;
	return d;
}

AutoDecision Use(const AutoEntry &target, const std::string &why)
{
	AutoDecision d;
	d.apply = true;
	d.target = target;
	d.why = why;
	return d;
}
}

bool AutoSameEntry(const AutoEntry &a, const AutoEntry &b)
{
	if (a.pack.empty() || b.pack.empty()) return a.pack.empty() && b.pack.empty();
	return SameText(a.pack, b.pack) && SameText(a.id, b.id);
}

std::string AutoEntryLabel(const AutoEntry &e)
{
	if (e.pack.empty()) return "Original";
	return e.id.empty() ? e.pack : e.pack + ":" + e.id;
}

AutoDecision AutoDecide(const AutoGame &g)
{
	if (!g.enabled) return Keep("[Mods] AutoRuleset=0");
	if (g.kind == GameKind::kEditor) return Keep("the editor keeps the rules chosen");
	if (g.kind == GameKind::kUnknown) return Keep("not a kind of game that is known");
	if (g.kind == GameKind::kMultiplayer) return Keep("an online game plays the room's rules");
	if (g.saved) {
		if (!g.savedKnown) return Keep("the saved game or replay has no usable note of its ruleset (older version, or other content): the rules chosen are kept");
		return Use(g.savedEntry, "the ruleset it was saved with");
	}
	if (g.kind == GameKind::kSkirmish) return Keep("a skirmish plays the room's rules");
	if (g.mapPack.empty()) return Use(AutoEntry(), "its map is the game's or a loose file: the game's own rules");
	if (g.packEntries.empty()) return Use(AutoEntry(), "its pack \"" + g.mapPack + "\" has no ruleset: the game's own rules");
	if (g.packEntries.size() == 1) return Use(g.packEntries[0], "the ruleset of its pack \"" + g.mapPack + "\"");
	std::string names;
	for (const AutoEntry &e : g.packEntries) names += (names.empty() ? "" : ", ") + AutoEntryLabel(e);
	for (const AutoEntry &e : g.packEntries) {
		if (AutoSameEntry(e, g.current)) return Use(e, "its pack \"" + g.mapPack + "\" has " + std::to_string(g.packEntries.size()) + " rulesets (" + names + "): the one already chosen");
	}
	return Use(g.packEntries[0], "its pack \"" + g.mapPack + "\" has " + std::to_string(g.packEntries.size()) + " rulesets (" + names + "): the first one");
}

AutoStep AutoPlanStep(const AutoState &state, const AutoEntry &mounted, const AutoDecision &decision)
{
	AutoStep step;
	step.next = state;
	if (decision.apply) {
		step.target = decision.target;
		if (AutoSameEntry(mounted, decision.target)) return step;
		step.change = true;
		step.next.active = true;
		if (!state.active) step.next.baseline = mounted;
		return step;
	}
	if (!state.active) return step;
	step.target = state.baseline;
	step.next.active = false;
	step.change = !AutoSameEntry(mounted, state.baseline);
	return step;
}
