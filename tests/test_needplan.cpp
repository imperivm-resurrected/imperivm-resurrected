// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "mods/needplan.h"

namespace {

NeedPack Pack(const char *folder, std::vector<int> civs, std::vector<std::string> requires = {}, const char *keep = "")
{
	NeedPack p;
	p.folder = folder;
	p.civs = std::move(civs);
	p.requires = std::move(requires);
	p.keepWhy = keep;
	return p;
}

std::vector<bool> Loads(const std::vector<NeedPack> &packs, const std::vector<int> &played, const NeedFacts &facts)
{
	std::vector<bool> out;
	for (const NeedVerdict &v : NeedPlan(packs, played, &facts)) out.push_back(v.load);
	return out;
}

std::vector<bool> Loads(const std::vector<NeedPack> &packs, const std::vector<int> &played)
{
	std::vector<bool> out;
	for (const NeedVerdict &v : NeedPlan(packs, played)) out.push_back(v.load);
	return out;
}

void OnlyThePacksOfTheSeatsLoad()
{
	const std::vector<NeedPack> packs = {Pack("asvr", {10, 11}), Pack("caesar", {20, 21}), Pack("greek", {30})};
	CHECK(Loads(packs, {11, 30}) == std::vector<bool>({true, false, true}));
	// The game's own civilizations need no pack.
	CHECK(Loads(packs, {0, 3, 7}) == std::vector<bool>({false, false, false}));
	CHECK(Loads(packs, {}) == std::vector<bool>({false, false, false}));
}

void PacksWithoutCivilizationsAndTheRulesetStay()
{
	const std::vector<NeedPack> packs = {Pack("maps", {}), Pack("rules", {40}, {}, "its ruleset is in use"), Pack("caesar", {20})};
	CHECK(Loads(packs, {}) == std::vector<bool>({true, true, false}));
}

void WhatAKeptPackRequiresStays()
{
	const std::vector<NeedPack> packs = {Pack("a", {10}, {"B"}), Pack("b", {11}, {"c"}), Pack("c", {12}), Pack("d", {13})};
	// a is played: b (case-insensitive) and then c come with it; d does not.
	CHECK(Loads(packs, {10}) == std::vector<bool>({true, true, true, false}));
	CHECK(NeedPlan(packs, {10})[2].why == "required by b");
	// Nothing requires a: left alone it is left out.
	CHECK(Loads(packs, {13}) == std::vector<bool>({false, false, false, true}));
}

void OnlyWhatNobodyElseHasIsHidden()
{
	const std::vector<std::string> left = {"data/classes/dacswordsman.sc.xml", "data/classes/shared.sc.xml", "data/classes/ingame.sc.xml", "data/subai/dac.vs", "gameres/icons/a.bmp"};
	const std::vector<std::string> kept = {"data/classes/shared.sc.xml"};
	const std::set<std::string> hidden = NeedHidden({&left}, {&kept}, [](const std::string &p) { return p == "data/classes/ingame.sc.xml"; });
	// A class a kept pack or the game also has is served as with everything loaded; scripts and pictures are not touched.
	CHECK(hidden == std::set<std::string>({"data/classes/dacswordsman.sc.xml"}));
}

void TheGeneratorIsTheGames()
{
	// CRandomLcg32::GetRandomRange: seed = seed * 0x19660d + 0x3c6ef35f, then the high half of (hi - lo + 1) * seed, plus lo.
	NeedRandom r(1);
	const uint32_t next = 1u * 0x19660du + 0x3c6ef35fu;
	CHECK_EQ(r.Range(0, 7), static_cast<int>((8ull * next) >> 32));
	CHECK_EQ(r.state, next);
	// Always inside the range, and a single value draws nothing.
	NeedRandom s(12345);
	for (int i = 0; i < 1000; i++) {
		const int v = s.Range(3, 9);
		CHECK(v >= 3 && v <= 9);
	}
	const uint32_t before = s.state;
	CHECK_EQ(s.Range(5, 5), 5);
	CHECK_EQ(s.state, before);
}

void TheSameSeedDrawsTheSame()
{
	NeedRandom a(777), b(777);
	for (int i = 0; i < 50; i++) CHECK_EQ(a.Range(0, 111), b.Range(0, 111));
}

// A process that plays the games in order, as HookLoadGameData does: ask, reload if the registry holds other classes, read. Returns the games that reloaded.
struct Process {
	NeedHeld held;
	std::vector<bool> reloads;
	NeedChange Play(const std::set<std::string> &wanted, bool ok = true)
	{
		const NeedChange change = NeedReloadFor(held, wanted);
		reloads.push_back(change.reload);
		// The reload empties the registry; the read then fills it with what the match wants.
		held = NeedHeldAfter(wanted, ok);
		return change;
	}
};

const std::set<std::string> kAll, kHideB = {"b1", "b2", "b3"}, kHideA = {"a1", "a2"}, kHideAB = {"a1", "a2", "b1", "b2", "b3"};

void TheFirstGameOfTheProcessReadsWithoutReload()
{
	Process p;
	CHECK(!p.Play(kHideB).reload);
	Process q;
	CHECK(!q.Play(kAll).reload);
}

void TheSameSetDoesNotReload()
{
	Process p;
	p.Play(kHideB);
	p.Play(kHideB);
	p.Play(kHideB);
	CHECK(p.reloads == std::vector<bool>({false, false, false}));
	Process q;
	q.Play(kAll);
	q.Play(kAll);
	CHECK(q.reloads == std::vector<bool>({false, false}));
}

void ANeededPackThatIsAbsentReloads()
{
	// The second match of the report: the first left out B's classes, the second plays B.
	Process p;
	p.Play(kHideB);
	const NeedChange c = p.Play(kHideA);
	CHECK(c.reload);
	CHECK_EQ(c.missing, 3u); // b1..b3 are held back and needed now
	CHECK_EQ(c.extra, 2u);   // a1, a2 are held and not needed
}

void AClassNoLongerNeededReloads()
{
	// Fewer packs than the match before: nothing is missing, but the classes held and not played are freed.
	Process p;
	p.Play(kHideA);
	const NeedChange c = p.Play(kHideAB);
	CHECK(c.reload);
	CHECK_EQ(c.missing, 0u);
	CHECK_EQ(c.extra, 3u);
}

void AGameThatReadsEverythingNeverInheritsAPartialSet()
{
	// Saved game, replay, campaign, conquest, editor, scenario, spectator, rejoin: they want nothing hidden.
	Process p;
	p.Play(kHideB);
	const NeedChange full = p.Play(kAll);
	CHECK(full.reload);
	CHECK_EQ(full.missing, 3u);
	// And the match after a full game, which plays a partial set, frees what it does not play.
	const NeedChange partial = p.Play(kHideB);
	CHECK(partial.reload);
	CHECK_EQ(partial.extra, 3u);
	CHECK(p.reloads == std::vector<bool>({false, true, true}));
}

void ASequenceOfGames()
{
	Process p;
	p.Play(kHideB);   // skirmish: A
	p.Play(kHideB);   // another skirmish: A, same set
	p.Play(kHideA);   // skirmish: B
	p.Play(kAll);     // editor
	p.Play(kAll);     // campaign
	p.Play(kHideAB);  // skirmish: neither
	p.Play(kAll);     // saved game
	CHECK(p.reloads == std::vector<bool>({false, false, true, true, false, true, true}));
}

void AReadThatFailedReloadsTheNextGame()
{
	Process p;
	p.Play(kHideB, false);
	CHECK(p.held.state == NeedHeld::kUnknown);
	CHECK(p.Play(kHideB).reload);
	CHECK(!p.Play(kHideB).reload);
}
}

NeedFacts Names(const char *xml, const char *script = "")
{
	NeedFacts f;
	NeedCollectNames(xml, false, f);
	NeedCollectNames(script, true, f);
	return f;
}

NeedPack WithClasses(const char *folder, std::vector<int> civs, std::set<std::string> classes)
{
	NeedPack p = Pack(folder, std::move(civs));
	p.classes = std::move(classes);
	return p;
}

void ANameIsAQuotedString()
{
	const NeedFacts f = Names("<scriptobj\r\n\tclass=\"GSpearman\"\r\n\tnum=\"12\" x=\"4762\" y=\"-3.5\" player=\"4\"/>\r\n<scriptobj class=\"1CCamelRider\" flags=\"0xA8400008\"/>",
		"Place(\"Column Alone1\", GetPoint(\"A_Camp\"), 4); // \"a note\"\n");
	CHECK(f.names.count("gspearman") == 1);
	CHECK(f.names.count("1ccamelrider") == 1);
	CHECK(f.names.count("column alone1") == 1);
	CHECK(f.names.count("a_camp") == 1);
	CHECK(f.names.count("class") == 0);
	// A number is no class.
	CHECK(f.names.count("12") == 0 && f.names.count("4762") == 0 && f.names.count("-3.5") == 0);
	CHECK(f.prefixes.empty());
}

void AScriptsStringEndsWithItsLine()
{
	// The quote that opens nothing must not swallow the line after it and so hide its names.
	const NeedFacts f = Names("", "Say(\"broken);\nPlace(\"GArcher\", p);\n");
	CHECK(f.names.count("garcher") == 1);
	// An xml string may span lines (a description) and the names after it are still read.
	const NeedFacts x = Names("<p description=\"one\r\ntwo\" class=\"RHastatus\"/>");
	CHECK(x.names.count("rhastatus") == 1);
	CHECK(x.names.count("class=") == 0);
	// An escaped quote does not end the string; a string too long to be a name is dropped but does not break the next.
	const NeedFacts e = Names("", "Print(\"say \\\"hi\\\" now\"); Place(\"RArcher\");\n");
	CHECK(e.names.count("rarcher") == 1);
	const NeedFacts l = Names(("<a t=\"" + std::string(300, 'x') + "\" class=\"GSwordsman\"/>").c_str());
	CHECK(l.names.count("gswordsman") == 1 && l.names.size() == 1);
}

void AScriptThatBuildsANameLeavesAPrefix()
{
	const NeedFacts f = Names("", "u = Place(\"KHero\" + (rand(3)+1) + heros[rand(4)], p, 4);\nName(\"Group\"+i);\nx = \"K\" + 1; y = \"B\" + 2;\n");
	CHECK(f.prefixes == std::set<std::string>({"khero", "group"}));
	// Joined in a map's xml it is no script.
	CHECK(Names("<a b=\"x\"/>").prefixes.empty());
}

void APackIsKeptByWhatTheMapNames()
{
	const std::vector<NeedPack> packs = {WithClasses("cgwar", {30}, {"kwarrior", "khero1a", "kgate0"}), WithClasses("legacy", {60}, {"lropriest", "snake"}),
		WithClasses("asvr", {10}, {"abrbarracks"})};
	CHECK(Loads(packs, {}, Names("<o class=\"GSpearman\"/>")) == std::vector<bool>({false, false, false}));
	CHECK(Loads(packs, {}, Names("<o class=\"KWarrior\"/>")) == std::vector<bool>({true, false, false}));
	CHECK(Loads(packs, {}, Names("", "Place(\"LRoPriest\", p);\n")) == std::vector<bool>({false, true, false}));
	// A name a script builds: "KHero" + n can be khero1a.
	CHECK(Loads(packs, {}, Names("", "Place(\"KHero\" + n, p);\n")) == std::vector<bool>({true, false, false}));
	// A seat that plays a civilization keeps its pack as before; the facts only add.
	CHECK(Loads(packs, {10}, Names("<o class=\"LRoPriest\"/>")) == std::vector<bool>({false, true, true}));
	// Without facts nothing is named.
	CHECK(Loads(packs, {}) == std::vector<bool>({false, false, false}));
}

void WhatANamedPackRequiresIsKeptAndTheReasonIsSaid()
{
	std::vector<NeedPack> packs = {WithClasses("greek", {30}, {"khoplite"}), WithClasses("base", {10}, {"bsomething"})};
	packs[0].requires = {"Base"};
	const std::vector<NeedVerdict> v = NeedPlan(packs, {}, nullptr);
	CHECK(!v[0].load && !v[1].load);
	const NeedFacts f = Names("<o class=\"KHoplite\"/>");
	const std::vector<NeedVerdict> w = NeedPlan(packs, {}, &f);
	CHECK(w[0].load && w[1].load);
	CHECK_EQ(w[0].why, std::string("the map names its class \"khoplite\""));
	CHECK_EQ(w[1].why, std::string("required by greek"));
	const NeedFacts g = Names("", "Place(\"KHop\" + n);\n");
	const std::vector<NeedVerdict> x = NeedPlan(packs, {}, &g);
	CHECK_EQ(x[0].why, std::string("a script builds class names from \"khop\""));
}

void AFileNamedAsAnotherClassDoesNotKeepItsPack()
{
	// caesar has winter/GShipyard1.sc.xml, whose id is GShipyard1Winter; the game's GShipyard1 is in a file of another name.
	std::vector<NeedPack> packs = {WithClasses("caesar", {20}, {"gshipyard1", "kcahorseman"}), WithClasses("legacy", {60}, {"lropriest"})};
	const NeedFileIds ids = [](size_t pack, const std::string &name) {
		if (pack == 0 && name == "gshipyard1") return std::vector<std::string>({"gshipyard1winter"});
		if (pack == 0 && name == "kcahorseman") return std::vector<std::string>({"kcahorseman"});
		if (pack == 1) return std::vector<std::string>({""});
		return std::vector<std::string>();
	};
	const NeedFacts game = Names("<o class=\"GShipyard1\"/>");
	std::vector<NeedVerdict> v = NeedPlanChecked(packs, {}, game, ids);
	CHECK(!v[0].load && !v[1].load);
	// Its own class still keeps it, and one that cannot be read keeps its pack as named.
	const NeedFacts both = Names("<o class=\"GShipyard1\"/><o class=\"KCaHorseman\"/><o class=\"LRoPriest\"/>");
	v = NeedPlanChecked(packs, {}, both, ids);
	CHECK(v[0].load && v[1].load);
	CHECK_EQ(v[0].namedClass, std::string("kcahorseman"));
	// Another class of the pack that the map names is looked at after the first is let go.
	packs[0].classes = {"gshipyard1", "gshipyard2", "kcahorseman"};
	const NeedFacts two = Names("<o class=\"GShipyard1\"/><o class=\"GShipyard2\"/>");
	v = NeedPlanChecked(packs, {}, two, [](size_t, const std::string &name) { return std::vector<std::string>({name + "winter"}); });
	CHECK(!v[0].load);
}

void AnIdIsReadFromTheTagOfItsClass()
{
	CHECK_EQ(NeedClassId("<class\r\n\tcpp_class = \"CVXBuilding\"\r\n\tentity = \"B/x.ent.xml\"\r\n\tid = \"GArena1Winter\"\r\n\tparent = \"GArena1\"\r\n>\r\n<properties id=\"no\"/>"), std::string("garena1winter"));
	CHECK_EQ(NeedClassId("<class id=\"Arrow\" cpp_class=\"CVXScriptObj\" parent=\"Object\">\n</class>"), std::string("arrow"));
	CHECK_EQ(NeedClassId("<class cpp_class=\"CVXScriptObj\" valid=\"1\">"), std::string());
	CHECK_EQ(NeedClassId("<other id=\"x\"/>"), std::string());
}

void ASavedGameReadsWhatItsGameRead()
{
	std::vector<NeedPack> packs = {Pack("asvr", {10}), Pack("caesar", {20}), Pack("greek", {30}), Pack("plain", {})};
	packs[1].keepWhy = "its ruleset \"x\" is in use";
	const std::vector<NeedVerdict> v = NeedPlanSaved(packs, {"ASVR", "caesar", "plain"});
	CHECK(!v[0].load);
	// The ruleset in use is read though the save lists it; a pack the save does not know (installed since) is read.
	CHECK(v[1].load && v[2].load && v[3].load == false);
	CHECK(NeedPlanSaved(packs, {})[0].load);
	// What a read pack requires is read too.
	packs[2].requires = {"asvr"};
	CHECK(NeedPlanSaved(packs, {"asvr"})[0].load);
}

int main()
{
	OnlyThePacksOfTheSeatsLoad();
	PacksWithoutCivilizationsAndTheRulesetStay();
	WhatAKeptPackRequiresStays();
	OnlyWhatNobodyElseHasIsHidden();
	TheGeneratorIsTheGames();
	TheSameSeedDrawsTheSame();
	TheFirstGameOfTheProcessReadsWithoutReload();
	TheSameSetDoesNotReload();
	ANeededPackThatIsAbsentReloads();
	AClassNoLongerNeededReloads();
	AGameThatReadsEverythingNeverInheritsAPartialSet();
	ASequenceOfGames();
	AReadThatFailedReloadsTheNextGame();
	ANameIsAQuotedString();
	AScriptsStringEndsWithItsLine();
	AScriptThatBuildsANameLeavesAPrefix();
	APackIsKeptByWhatTheMapNames();
	WhatANamedPackRequiresIsKeptAndTheReasonIsSaid();
	AFileNamedAsAnotherClassDoesNotKeepItsPack();
	AnIdIsReadFromTheTagOfItsClass();
	ASavedGameReadsWhatItsGameRead();
	return test::Summary("needplan");
}
