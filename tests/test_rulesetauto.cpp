// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "mods/rulesetauto.h"

namespace {

AutoEntry E(const char *pack = "", const char *id = "") { return AutoEntry{pack, id}; }

AutoGame NewGame(GameKind kind, const char *pack = "", std::vector<AutoEntry> entries = {}, AutoEntry current = AutoEntry())
{
	AutoGame g;
	g.kind = kind;
	g.mapPack = pack;
	g.packEntries = std::move(entries);
	g.current = std::move(current);
	return g;
}

AutoGame SavedGame(GameKind kind, bool known, AutoEntry saved = AutoEntry())
{
	AutoGame g;
	g.kind = kind;
	g.saved = true;
	g.savedKnown = known;
	g.savedEntry = std::move(saved);
	return g;
}

void AnAdventureOfAPackUsesItsRuleset()
{
	AutoDecision d = AutoDecide(NewGame(GameKind::kAdventure, "cgwar", {E("cgwar", "war")}, E("community", "12")));
	CHECK(d.apply);
	CHECK(AutoSameEntry(d.target, E("cgwar", "war")));
	d = AutoDecide(NewGame(GameKind::kConquest, "cgwar", {E("cgwar", "war")}));
	CHECK(d.apply && AutoSameEntry(d.target, E("cgwar", "war")));
}

void SeveralRulesetsSayWhatWasChosen()
{
	const std::vector<AutoEntry> two = {E("cgwar", "a"), E("cgwar", "b")};
	AutoDecision d = AutoDecide(NewGame(GameKind::kAdventure, "cgwar", two, E("CGWAR", "B")));
	CHECK(d.apply && AutoSameEntry(d.target, E("cgwar", "b")));
	CHECK(d.why.find("2 rulesets (cgwar:a, cgwar:b)") != std::string::npos);
	CHECK(d.why.find("already chosen") != std::string::npos);
	d = AutoDecide(NewGame(GameKind::kAdventure, "cgwar", two, E("community", "12")));
	CHECK(d.apply && AutoSameEntry(d.target, E("cgwar", "a")));
	CHECK(d.why.find("the first one") != std::string::npos);
}

void AMapOfTheGameOrAPackWithoutRulesetIsOriginal()
{
	AutoDecision d = AutoDecide(NewGame(GameKind::kAdventure, "", {}, E("community", "12")));
	CHECK(d.apply && d.target.pack.empty());
	d = AutoDecide(NewGame(GameKind::kConquest, "plain", {}, E("community", "12")));
	CHECK(d.apply && d.target.pack.empty());
	CHECK(d.why.find("\"plain\" has no ruleset") != std::string::npos);
	CHECK(AutoEntryLabel(d.target) == "Original");
}

void TheRoomsRulesetIsLeftAlone()
{
	CHECK(!AutoDecide(NewGame(GameKind::kSkirmish)).apply);
	CHECK(!AutoDecide(NewGame(GameKind::kMultiplayer, "cgwar", {E("cgwar", "war")})).apply);
	CHECK(!AutoDecide(NewGame(GameKind::kEditor, "cgwar", {E("cgwar", "war")})).apply);
	CHECK(!AutoDecide(NewGame(GameKind::kUnknown)).apply);
	AutoGame off = NewGame(GameKind::kAdventure, "cgwar", {E("cgwar", "war")});
	off.enabled = false;
	CHECK(!AutoDecide(off).apply);
	CHECK(AutoDecide(off).why.find("AutoRuleset=0") != std::string::npos);
}

void ASavedGameOrReplayHasTheRulesetItWasSavedWith()
{
	for (GameKind kind : {GameKind::kSkirmish, GameKind::kAdventure, GameKind::kConquest}) {
		AutoDecision d = AutoDecide(SavedGame(kind, true, E("cgwar", "war")));
		CHECK(d.apply && AutoSameEntry(d.target, E("cgwar", "war")));
		// Saved with the game's own rules: Original, not what is mounted.
		d = AutoDecide(SavedGame(kind, true));
		CHECK(d.apply && d.target.pack.empty());
		// An old save without a usable note: today's behaviour.
		CHECK(!AutoDecide(SavedGame(kind, false)).apply);
	}
	// A saved online game belongs to its room.
	CHECK(!AutoDecide(SavedGame(GameKind::kMultiplayer, true, E("cgwar", "war"))).apply);
}

void TheSameEntryIgnoresCase()
{
	CHECK(AutoSameEntry(E("CGWar", "War"), E("cgwar", "war")));
	CHECK(AutoSameEntry(E(""), E("", "x")));
	CHECK(!AutoSameEntry(E("cgwar"), E("")));
	CHECK(!AutoSameEntry(E("cgwar"), E("cgwar", "war")));
}

// The steps a session takes, committing the state as the DLL does when the switch worked.
struct Session {
	AutoState state;
	AutoEntry mounted;
	int switches = 0;
	bool Game(const AutoDecision &d)
	{
		const AutoStep step = AutoPlanStep(state, mounted, d);
		if (step.change) {
			mounted = step.target;
			switches++;
		}
		state = step.next;
		return step.change;
	}
	bool End() { return Game(AutoDecision()); }
};

AutoDecision Apply(const AutoEntry &e)
{
	AutoDecision d;
	d.apply = true;
	d.target = e;
	return d;
}

void WhatThePlayerHadComesBackAfterTheGame()
{
	Session s;
	s.mounted = E("community", "12");
	CHECK(s.Game(Apply(E("cgwar", "war"))));
	CHECK(s.state.active && AutoSameEntry(s.state.baseline, E("community", "12")));
	CHECK(AutoSameEntry(s.mounted, E("cgwar", "war")));
	CHECK(s.End());
	CHECK(AutoSameEntry(s.mounted, E("community", "12")));
	CHECK(!s.state.active);
	// Nothing to give back the second time.
	CHECK(!s.End());
	CHECK(s.switches == 2);
}

void ASwitchThatIsAlreadyMountedChangesNothing()
{
	Session s;
	s.mounted = E("cgwar", "war");
	CHECK(!s.Game(Apply(E("cgwar", "war"))));
	CHECK(!s.state.active);
	CHECK(!s.End());
	CHECK(s.switches == 0);
}

void TwoGamesInARowKeepTheFirstBaseline()
{
	Session s;
	s.mounted = E("community", "12");
	CHECK(s.Game(Apply(E("cgwar", "war"))));
	// No end between them (a load from the in-game menu): the baseline is still the player's.
	CHECK(s.Game(Apply(E())));
	CHECK(s.mounted.pack.empty());
	CHECK(AutoSameEntry(s.state.baseline, E("community", "12")));
	CHECK(s.Game(Apply(E())) == false);
	CHECK(s.End());
	CHECK(AutoSameEntry(s.mounted, E("community", "12")));
}

void ASkirmishAfterAFailedGiveBackGetsTheRoomsRulesBack()
{
	Session s;
	s.mounted = E("community", "12");
	s.Game(Apply(E("cgwar", "war")));
	// The give-back at the end of the game could not be made (the state is not committed): the next game that leaves the rules alone does it.
	const AutoStep failed = AutoPlanStep(s.state, s.mounted, AutoDecision());
	CHECK(failed.change && AutoSameEntry(failed.target, E("community", "12")));
	CHECK(s.state.active);
	CHECK(s.Game(AutoDecide(NewGame(GameKind::kSkirmish))));
	CHECK(AutoSameEntry(s.mounted, E("community", "12")));
}

void AGivenBackBaselineThatIsAlreadyMountedOnlyClearsTheState()
{
	Session s;
	s.mounted = E("community", "12");
	s.Game(Apply(E("cgwar", "war")));
	s.mounted = E("community", "12"); // the player chose it again meanwhile
	CHECK(!s.End());
	CHECK(!s.state.active);
}
}

int main()
{
	AnAdventureOfAPackUsesItsRuleset();
	SeveralRulesetsSayWhatWasChosen();
	AMapOfTheGameOrAPackWithoutRulesetIsOriginal();
	TheRoomsRulesetIsLeftAlone();
	ASavedGameOrReplayHasTheRulesetItWasSavedWith();
	TheSameEntryIgnoresCase();
	WhatThePlayerHadComesBackAfterTheGame();
	ASwitchThatIsAlreadyMountedChangesNothing();
	TwoGamesInARowKeepTheFirstBaseline();
	ASkirmishAfterAFailedGiveBackGetsTheRoomsRulesBack();
	AGivenBackBaselineThatIsAlreadyMountedOnlyClearsTheState();
	return test::Summary("rulesetauto");
}
