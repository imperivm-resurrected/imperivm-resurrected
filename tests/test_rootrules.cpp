// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <map>

#include "mods/rootrules.h"

using namespace mods_impl;

static GameFileSet Game()
{
	return {"ui/icons/rhastatus.bmp", "ui/menu/button.bmp", "data/classes/rhastatus.sc.xml", "currentlang/tips.xml", "currentlang/voices/rhastatus/1.wav", "units/rhastatus/rhastatus.ent.xml"};
}

static void PathsAreComparedInTheGamesForm()
{
	CHECK_EQ(RootGamePath("gameres\\Icons\\RHastatus.bmp"), "ui/icons/rhastatus.bmp");
	CHECK_EQ(RootGamePath("UI/icons/RHastatus.bmp"), "ui/icons/rhastatus.bmp");
	CHECK_EQ(RootGamePath("/Data/Classes/X.sc.xml"), "data/classes/x.sc.xml");
	CHECK_EQ(RootGamePath("menuini/Menu.ini"), "data/interface/menu/menu.ini");
}

static void TheMenuSkinIsNeverGlobal()
{
	CHECK(RootIsMenuSkin("data/interface/menu/menu.ini"));
	CHECK(RootIsMenuSkin("ui/menu/button.bmp"));
	CHECK(RootIsMenuSkin("currentlang/menubackground.bmp"));
	CHECK(RootIsMenuSkin("currentlang/logo_hd.bmp"));
	CHECK(RootIsMenuSkin("currentlang/tips.xml"));
	CHECK(RootIsMenuSkin("currentlang/help.xml"));
	CHECK(!RootIsMenuSkin("currentlang/voices/rhastatus/1.wav"));
	CHECK(!RootIsMenuSkin("currentlang/game.loc.xml"));
	CHECK(!RootIsMenuSkin("ui/icons/rhastatus.bmp"));
	CHECK(!RootIsMenuSkin("currentlang/sub/tips.xml"));
}

static void OnlyWhatTheGameHasIsGlobal()
{
	const std::vector<std::string> root = {"gameres/icons/RHastatus.bmp", "gameres/icons/MyUnit.bmp", "ui\\icons\\rhastatus.bmp", "data/classes/RHastatus.sc.xml",
		"data/classes/GaulHero.sc.xml", "gameres/menu/button.bmp", "currentlang/tips.xml", "currentlang/voices/RHastatus/1.wav", "units/MyUnit/walk.rle"};
	const std::vector<std::string> global = RootGlobalFiles(root, Game());
	CHECK_EQ(global.size(), size_t(4));
	CHECK_EQ(global[0], "currentlang/voices/rhastatus/1.wav");
	CHECK_EQ(global[1], "data/classes/rhastatus.sc.xml");
	CHECK_EQ(global[2], "gameres/icons/rhastatus.bmp");
	CHECK_EQ(global[3], "ui/icons/rhastatus.bmp");
	CHECK(RootGlobalFiles({"gameres/icons/MyUnit.bmp"}, Game()).empty());
	CHECK(RootGlobalFiles(root, GameFileSet()).empty());
}

static void TheGlobalFilesApplyOnlyUnderTheOwnRuleset()
{
	CHECK(RootGlobalApplies("clash-a", "clash-a"));
	CHECK(RootGlobalApplies("Clash-A", "clash-a"));
	CHECK(!RootGlobalApplies("clash-a", "clash-b"));
	CHECK(!RootGlobalApplies("clash-a", ""));
}

static void TheLayerRefusesTheGlobalFilesUnderBothNames()
{
	const std::unordered_set<std::string> refusals = RootRefusals({"gameres/icons/rhastatus.bmp", "data/classes/rhastatus.sc.xml"});
	CHECK(RootRefuses(refusals, "ui/icons/RHastatus.bmp"));
	CHECK(RootRefuses(refusals, "gameres\\icons\\rhastatus.bmp"));
	CHECK(RootRefuses(refusals, "Data\\Classes\\RHastatus.sc.xml"));
	CHECK(!RootRefuses(refusals, "ui/icons/other.bmp"));
	CHECK(!RootRefuses(refusals, "data/classes/gaulhero.sc.xml"));
	CHECK(!RootRefuses(std::unordered_set<std::string>(), "ui/icons/rhastatus.bmp"));
}

static void ThePackageEntryIsRecordedOnlyWhenItMountsSomething()
{
	CHECK(RootEntryMounted("clash-c", "clash-c", "", true, false));
	CHECK(RootEntryMounted("Clash-C", "clash-c", "", true, false));
	// the game's own rules, another package's ruleset, a layer of the package (it has its own id), a package without global files or with layers: not recorded
	CHECK(!RootEntryMounted("clash-c", "", "", true, false));
	CHECK(!RootEntryMounted("clash-c", "clash-d", "", true, false));
	CHECK(!RootEntryMounted("clash-c", "clash-c", "blue", true, false));
	CHECK(!RootEntryMounted("clash-c", "clash-c", "", false, false));
	CHECK(!RootEntryMounted("clash-c", "clash-c", "", true, true));
	CHECK_EQ(std::string(kSaveRulesetPackageField), "rulesetPackage");
}

static void TheIgnoredFilesDoNotMoveWithTheGamesLanguage()
{
	const std::vector<std::string> loose = {"units/RHastatus/rhastatus.ent.xml", "units/myunit/walk.rle"};
	const std::map<std::string, std::vector<std::string>> byLanguage = {
		{"english", {"currentlang/voices/rhastatus/1.wav", "currentlang/tips.xml", "currentlang/mine.wav"}},
		{"spanish", {"currentlang/voices/rhastatus/1.wav"}},
		{"italian", {"currentlang/mine.wav"}}};
	const std::vector<RootGlobalFile> all = RootGlobalFilesAllLanguages(loose, byLanguage, Game());
	// What the game sees for one language only (the old count): it moves with the language.
	size_t english = RootGlobalFiles({"units/RHastatus/rhastatus.ent.xml", "currentlang/voices/rhastatus/1.wav", "currentlang/tips.xml", "currentlang/mine.wav"}, Game()).size();
	size_t italian = RootGlobalFiles({"units/RHastatus/rhastatus.ent.xml", "currentlang/mine.wav"}, Game()).size();
	CHECK_EQ(english, size_t(2));
	CHECK_EQ(italian, size_t(1));
	// Every language: the loose file once, the voice of english and of spanish. The skin file and the names the game lacks are not there.
	CHECK_EQ(all.size(), size_t(3));
	CHECK_EQ(all[0].path, "units/rhastatus/rhastatus.ent.xml");
	CHECK_EQ(all[0].lang, "");
	CHECK_EQ(RootGlobalFileRel(all[0]), "units/rhastatus/rhastatus.ent.xml");
	CHECK_EQ(all[1].lang, "english");
	CHECK_EQ(RootGlobalFileRel(all[1]), "local/english/voices/rhastatus/1.wav");
	CHECK_EQ(RootGlobalFileRel(all[2]), "local/spanish/voices/rhastatus/1.wav");
	CHECK(RootGlobalFilesAllLanguages({}, {}, Game()).empty());
	CHECK(RootGlobalFilesAllLanguages(loose, byLanguage, GameFileSet()).empty());
}

static void TheGamesOwnBytesAreANoteNotAProblem()
{
	const std::vector<RootGlobalFile> all = {{"units/a.rle", ""}, {"units/b.rle", ""}, {"currentlang/voices/v.wav", "english"}, {"currentlang/voices/v.wav", "spanish"}};
	RootIgnoredSummary s = RootIgnoredSummarize(all, {"units/a.rle", "local/spanish/voices/v.wav"});
	CHECK_EQ(s.same.size(), size_t(2));
	CHECK_EQ(s.differ.size(), size_t(2));
	CHECK_EQ(s.differ[0], "units/b.rle");
	CHECK_EQ(s.differ[1], "currentlang/voices/v.wav");
	// Nothing compared as the same (not read yet, or all different): all of it is lost.
	s = RootIgnoredSummarize(all, {});
	CHECK_EQ(s.differ.size(), size_t(4));
	CHECK(s.same.empty());
	// Twelve of fourteen identical, as in Imperivm Legacy: two problems, twelve notes.
	std::vector<RootGlobalFile> legacy;
	std::vector<std::string> same;
	for (int i = 0; i < 14; i++) {
		legacy.push_back({"units/ghero1/f" + std::to_string(i) + ".rle.mmp", ""});
		if (i < 12) same.push_back(legacy.back().path);
	}
	s = RootIgnoredSummarize(legacy, same);
	CHECK_EQ(s.same.size(), size_t(12));
	CHECK_EQ(s.differ.size(), size_t(2));
	CHECK(RootIgnoredSummarize({}, {}).differ.empty());
}

int main()
{
	TheIgnoredFilesDoNotMoveWithTheGamesLanguage();
	TheGamesOwnBytesAreANoteNotAProblem();
	PathsAreComparedInTheGamesForm();
	TheMenuSkinIsNeverGlobal();
	OnlyWhatTheGameHasIsGlobal();
	TheGlobalFilesApplyOnlyUnderTheOwnRuleset();
	TheLayerRefusesTheGlobalFilesUnderBothNames();
	ThePackageEntryIsRecordedOnlyWhenItMountsSomething();
	return test::Summary("rootrules");
}
