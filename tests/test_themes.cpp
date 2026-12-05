// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstdint>
#include <string>
#include <vector>

#include "core/config.h"
#include "mods/fingerprint.h"
#include "mods/modrules.h"
#include "mods/profilehash.h"
#include "mods/themes.h"
#include "net/modlist.h"
#include "net/roomcontent.h"

using namespace mods_impl;

namespace {

bool ColorOf(const ThemeSpec &s, const char *name, uint32_t &rgb)
{
	for (const auto &c : s.colors) {
		if (c.first == name) {
			rgb = c.second;
			return true;
		}
	}
	return false;
}

uint32_t Color(const ThemeSpec &s, const char *name)
{
	uint32_t rgb = 0xdeadbeef;
	ColorOf(s, name, rgb);
	return rgb;
}

bool Warned(const ThemeSpec &s, const char *part)
{
	for (const std::string &w : s.warnings) {
		if (w.find(part) != std::string::npos) return true;
	}
	return false;
}

void ColoursParse()
{
	uint32_t v = 0;
	CHECK(ThemeParseColor("#c4161c", v));
	CHECK_EQ(v, 0xc4161cu);
	CHECK(ThemeParseColor("#C4161C", v));
	CHECK_EQ(v, 0xc4161cu);
	CHECK(!ThemeParseColor("c4161c", v));
	CHECK(!ThemeParseColor("#c4161", v));
	CHECK(!ThemeParseColor("#c4161cff", v));
	CHECK(!ThemeParseColor("#gggggg", v));
	CHECK(!ThemeParseColor("", v));
}

void AnAccentSetsTheRedFamily()
{
	const ThemeSpec s = ThemeParse(R"({"accent":"#b8892b"})");
	CHECK(s.readable);
	CHECK(s.warnings.empty());
	CHECK_EQ(Color(s, "red"), 0xb8892bu);
	// 80 %, 55 % and 30 % toward white of each channel.
	CHECK_EQ(Color(s, "redPressed"), 0x936d22u);
	CHECK_EQ(Color(s, "redLocked"), 0x654b17u);
	CHECK_EQ(Color(s, "redText"), 0xcdac6au);
	// The errors follow redText, which an accent changes.
	CHECK_EQ(Color(s, "bad"), Color(s, "redText"));
	// The state colours and the surfaces are not part of an accent.
	uint32_t unused = 0;
	CHECK(!ColorOf(s, "ok", unused));
	CHECK(!ColorOf(s, "warn", unused));
	CHECK(!ColorOf(s, "bg", unused));
}

void ANamedColourWinsOverTheAccent()
{
	const ThemeSpec s = ThemeParse(R"({"colors":{"redText":"#ffffff","bg":"#000000"},"accent":"#b8892b"})");
	CHECK_EQ(Color(s, "red"), 0xb8892bu);
	CHECK_EQ(Color(s, "redText"), 0xffffffu);
	CHECK_EQ(Color(s, "bg"), 0u);
	CHECK_EQ(Color(s, "bad"), 0xffffffu);
	const ThemeSpec own = ThemeParse(R"({"colors":{"redText":"#ffffff","bad":"#ff0000"}})");
	CHECK_EQ(Color(own, "bad"), 0xff0000u);
	// A theme that never sets redText leaves bad alone.
	uint32_t unused = 0;
	CHECK(!ColorOf(ThemeParse(R"({"colors":{"red":"#ff0000"}})"), "bad", unused));
}

void WhatIsWrongIsIgnoredAndSaid()
{
	const ThemeSpec s = ThemeParse(R"({"colors":{"bg":"#101010","nope":"#ffffff","text":"white","panel":7},"fonts":{"display":{"family":""},"mono":{"family":"X"}},"bogus":1,"accent":"red"})");
	CHECK(s.readable);
	CHECK_EQ(Color(s, "bg"), 0x101010u);
	uint32_t unused = 0;
	CHECK(!ColorOf(s, "nope", unused));
	CHECK(!ColorOf(s, "text", unused));
	CHECK(!ColorOf(s, "panel", unused));
	CHECK(!ColorOf(s, "red", unused));
	CHECK(Warned(s, "colors.nope"));
	CHECK(Warned(s, "colors.text"));
	CHECK(Warned(s, "colors.panel"));
	CHECK(Warned(s, "fonts.display"));
	CHECK(Warned(s, "fonts.mono"));
	CHECK(Warned(s, "bogus"));
	CHECK(Warned(s, "accent"));
	CHECK(s.fonts.display.empty());
}

void NotAnObjectIsNotReadable()
{
	CHECK(!ThemeParse("").readable);
	CHECK(!ThemeParse("[1,2]").readable);
	CHECK(!ThemeParse("{ not json").readable);
	CHECK(!ThemeParse(std::string(kThemeFileMax + 1, ' ') + "{}").readable);
	const ThemeSpec empty = ThemeParse("{}");
	CHECK(empty.readable);
	CHECK(empty.colors.empty());
	CHECK(empty.warnings.empty());
}

void Typefaces()
{
	const ThemeSpec s = ThemeParse(R"({"fonts":{"display":{"family":"Cinzel","file":"fonts/Cinzel.ttf"},"body":{"family":"Georgia"},"ui":{"family":"Lato","file":"Lato.OTF"}}})");
	CHECK(s.warnings.empty());
	CHECK_EQ(s.fonts.display, "Cinzel");
	CHECK_EQ(s.fonts.body, "Georgia");
	CHECK_EQ(s.fonts.ui, "Lato");
	CHECK(s.fonts.uiStrong.empty());
	CHECK_EQ(s.fonts.files.size(), size_t(2));
	// A file must stay inside the theme's folder and be a font.
	for (const char *bad : {"../x.ttf", "/x.ttf", "C:\\x.ttf", "x.exe", "x.ttf.dll", "con.ttf"}) {
		const ThemeSpec t = ThemeParse(std::string(R"({"fonts":{"body":{"family":"A","file":")") + bad + "\"}}}");
		CHECK(Warned(t, "fonts.body"));
		CHECK(t.fonts.body.empty());
		CHECK(t.fonts.files.empty());
	}
	// A family has to fit the 32 characters of a LOGFONT.
	CHECK(Warned(ThemeParse(R"({"fonts":{"body":{"family":"0123456789012345678901234567890123"}}})"), "fonts.body"));
}

void DeclarationsFollowTheRulesetRules()
{
	std::vector<ThemeDecl> decls = {{"caesar", ""}, {"Bad Id", ""}, {"caesar", "themes/other"}, {"escape", "../x"}, {"outside", "rulesets/x"},
		{"night", "themes/dark/night"}, {"dark", "themes/dark"}, {"plain", "Themes\\plain\\"}, {"", ""}};
	const std::vector<ThemeIssue> issues = ThemeResolve(decls);
	CHECK_EQ(decls.size(), size_t(3));
	CHECK_EQ(decls[0].id, "caesar");
	CHECK_EQ(decls[0].path, "themes/caesar");
	CHECK_EQ(decls[1].id, "night");
	CHECK_EQ(decls[2].id, "plain");
	CHECK_EQ(decls[2].path, "themes/plain");
	int bad = 0, twice = 0, path = 0, overlap = 0;
	for (const ThemeIssue &i : issues) {
		bad += i.problem == ThemeProblem::kBadId;
		twice += i.problem == ThemeProblem::kDuplicate;
		path += i.problem == ThemeProblem::kBadPath;
		overlap += i.problem == ThemeProblem::kOverlap;
		if (i.problem == ThemeProblem::kOverlap) CHECK_EQ(i.other, "night");
	}
	CHECK_EQ(bad, 2);
	CHECK_EQ(twice, 1);
	CHECK_EQ(path, 2);
	CHECK_EQ(overlap, 1);
}

void TheChoiceNamesPackageAndTheme()
{
	CHECK_EQ(ThemeKey("caesar-mod-civs", "caesar"), "caesar-mod-civs/caesar");
	std::string mod, theme;
	CHECK(ThemeKeySplit("caesar-mod-civs/caesar", mod, theme));
	CHECK_EQ(mod, "caesar-mod-civs");
	CHECK_EQ(theme, "caesar");
	CHECK(!ThemeKeySplit("", mod, theme));
	CHECK(!ThemeKeySplit("caesar", mod, theme));
	CHECK(!ThemeKeySplit("/caesar", mod, theme));
	CHECK(!ThemeKeySplit("caesar/", mod, theme));
}

// ---- A theme is not part of what two players must share ----

ModInfo Package(bool withTheme)
{
	ModInfo m;
	m.folder = "Caesar";
	m.id = "caesar-mod-civs";
	m.name = "Caesar Mod";
	m.version = "1.0";
	m.kind = kModRules;
	m.gameplay = true;
	m.gameplayHash = "aaaa1111bbbb2222cccc3333dddd4444";
	m.gbId = 7;
	if (withTheme) {
		m.themes.push_back({"caesar", "Caesar", "The mod's own look", "themes/caesar"});
		m.themeProblems.push_back("Theme \"x\" ignored");
		m.totalBytes += 1 << 20;
	}
	return m;
}

void ThemeFilesAreNeverGameplay()
{
	for (const char *p : {"themes/caesar/theme.json", "themes/caesar/logo.png", "themes/caesar/backdrop.jpg", "themes/caesar/data/const.ini",
			 "themes/caesar/units/legion.xml", "themes/caesar/civs/caesar.json", "themes/caesar/rulesets/x/data/a.ini", "themes/caesar/modes/m.json"}) {
		CHECK(IsThemePath(p));
		CHECK(!IsGameplayPath(p));
		CHECK(!IsContentPath(p));
	}
	CHECK(!IsThemePath("themes"));
	CHECK(!IsThemePath("themes.json"));
	CHECK(!IsThemePath("data/themes/a.xml"));
	CHECK(!IsThemePath("rulesets/x/themes/a.png"));
}

void ThemeFilesDoNotMoveTheGameplayHash()
{
	// What ScanMod does with them: gameplay stays false for a file of themes/, so the hash that rooms compare is the same with or without.
	std::vector<FingerprintFile> files = {{"data/const.ini", "11", true}, {"units/a.xml", "22", true}, {"sound/m.ogg", "33", false}};
	const Fingerprint without = ComputeFingerprint(files);
	files.push_back({"themes/caesar/theme.json", "44", IsGameplayPath("themes/caesar/theme.json")});
	files.push_back({"themes/caesar/data/const.ini", "55", IsGameplayPath("themes/caesar/data/const.ini")});
	const Fingerprint with = ComputeFingerprint(files);
	CHECK_EQ(with.gameplay, without.gameplay);
	CHECK(with.all != without.all);
	files.back().sha = "56";
	CHECK_EQ(ComputeFingerprint(files).gameplay, without.gameplay);
}

void ThemesAreNotInTheProfileHashOrTheLobby()
{
	ModProfile profile;
	profile.name = "mine";
	profile.mods = {"Caesar"};
	CHECK_EQ(ProfileGameplayHash(profile, {Package(true)}), ProfileGameplayHash(profile, {Package(false)}));
	CHECK(!ProfileGameplayHash(profile, {Package(true)}).empty());
	// The line carries the package's size, which counts the theme's files (a guest sees how much it has to download); nothing else of the theme is on it.
	int optionalA = -1, optionalB = -1, optionalC = -1;
	ModInfo sameSize = Package(true);
	sameSize.totalBytes = Package(false).totalBytes;
	const std::string without = EncodeModList({Package(false)}, "", optionalB);
	CHECK_EQ(EncodeModList({sameSize}, "", optionalC), without);
	CHECK(EncodeModList({Package(true)}, "", optionalA) != without);
	CHECK_EQ(optionalA, optionalB);
	CHECK_EQ(optionalC, optionalB);
	CHECK(without.find("themes/") == std::string::npos);
}

void TheRoomKeyIsTheGameplayKeyAlone()
{
	// The room compares the keys it is given, and the keys come from the gameplay hash (above): two players whose themes differ share a key.
	RoomContentFacts f;
	f.roomKey = ProfileGameplayHash({"mine", {"Caesar"}, {}, {}, {}}, {Package(true)});
	f.ownKey = ProfileGameplayHash({"mine", {"Caesar"}, {}, {}, {}}, {Package(false)});
	CHECK(CompareRoomContent(f) == RoomContent::kSame);
}

}

void NoThemeIsChosenUntilThePlayerChoosesOne()
{
	// Apply (ui/theme.cpp) takes the theme only from [Game] Theme of imperivm-mod.ini, which nothing writes but the options screen (optionsui.cpp
	// CommitTheme) and which reads as "" when the key is missing (core/config.cpp). A package that declares a theme, enabled in the profile, does not set it:
	// the first run with a mod, or a profile that holds a themed one, shows the default look.
	const Config fresh;
	CHECK(fresh.theme.empty());
	const ModInfo themed = Package(true);
	CHECK(!themed.themes.empty());
	CHECK(fresh.theme != themed.id + "/" + themed.themes[0].id);
}

}

int main()
{
	NoThemeIsChosenUntilThePlayerChoosesOne();
	ColoursParse();
	AnAccentSetsTheRedFamily();
	ANamedColourWinsOverTheAccent();
	WhatIsWrongIsIgnoredAndSaid();
	NotAnObjectIsNotReadable();
	Typefaces();
	DeclarationsFollowTheRulesetRules();
	TheChoiceNamesPackageAndTheme();
	ThemeFilesAreNeverGameplay();
	ThemeFilesDoNotMoveTheGameplayHash();
	ThemesAreNotInTheProfileHashOrTheLobby();
	TheRoomKeyIsTheGameplayKeyAlone();
	return test::Summary("themes");
}
