// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <string>
#include <vector>

#include <unordered_map>

#include "mods/fingerprint.h"
#include "mods/modclash.h"

using mods_impl::ClashHashOf;
using mods_impl::LooseFileHashes;

namespace {

ClashMod Mod(const std::string &id, std::vector<std::string> loose, std::vector<std::string> packed = {}, std::vector<std::string> declares = {})
{
	ClashMod m;
	m.folder = id + "-folder";
	m.id = id;
	m.loose = loose;
	m.paths = loose;
	m.paths.insert(m.paths.end(), packed.begin(), packed.end());
	m.declares = declares;
	return m;
}

ClashMod Patcher(const std::string &id, std::vector<PatchedValue> values, std::vector<std::string> declares = {})
{
	ClashMod m = Mod(id, {}, {}, declares);
	m.values = values;
	return m;
}

PatchedValue Set(const std::string &key, const std::string &value, const std::string &file = "data/units.xml")
{
	PatchedValue v;
	v.file = file;
	v.key = key;
	v.label = key;
	v.value = value;
	return v;
}

PatchedValue Unset(const std::string &key)
{
	PatchedValue v = Set(key, "");
	v.removed = true;
	return v;
}

const ValueClash *Lost(const ClashReport &r, const std::string &used, const std::string &lost)
{
	for (const ValueClash &c : r.values) {
		if (c.used == used + "-folder" && c.lost == lost + "-folder") return &c;
	}
	return nullptr;
}

const ClashFile *File(const ClashReport &r, const std::string &path)
{
	for (const ClashFile &f : r.files) {
		if (f.path == path) return &f;
	}
	return nullptr;
}

const ClashPair *Pair(const ClashReport &r, const std::string &a, const std::string &b)
{
	for (const ClashPair &p : r.pairs) {
		if ((p.a == a + "-folder" && p.b == b + "-folder") || (p.a == b + "-folder" && p.b == a + "-folder")) return &p;
	}
	return nullptr;
}

std::string Used(const ClashReport &r, const std::string &path)
{
	const ClashFile *f = File(r, path);
	return f ? f->used : "(none)";
}

void Kinds()
{
	CHECK_EQ(ClashKindOf("data/units.xml"), static_cast<int>(kClashGameplay));
	CHECK_EQ(ClashKindOf("units/legionary/legionary.xml"), static_cast<int>(kClashGameplay));
	CHECK_EQ(ClashKindOf("units/legionary/walk.rle"), static_cast<int>(kClashCosmetic));
	CHECK_EQ(ClashKindOf("scenarios/alesia.bfhp"), static_cast<int>(kClashContent));
	CHECK_EQ(ClashKindOf("gameres/interface/menu.tga"), static_cast<int>(kClashCosmetic));
	CHECK_EQ(ClashKindOf("currentlang/voices/hero/01.ogg"), static_cast<int>(kClashCosmetic));
}

void NothingShared()
{
	const ClashReport r = ClashAnalyze({Mod("a", {"gameres/a.tga"}), Mod("b", {"gameres/b.tga"})}, {});
	CHECK(r.files.empty());
	CHECK(r.pairs.empty());
	CHECK(r.values.empty());
}

void FirstInOrderWins()
{
	const ClashReport r = ClashAnalyze({Mod("skin", {"gameres/menu.tga"}), Mod("other", {"gameres/menu.tga"})}, {});
	CHECK_EQ(r.files.size(), static_cast<size_t>(1));
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("skin-folder"));
	CHECK_EQ(File(r, "gameres/menu.tga")->fallback, std::string("skin-folder"));
	CHECK_EQ(File(r, "gameres/menu.tga")->folders, (std::vector<std::string>{"skin-folder", "other-folder"}));
	const ClashPair *p = Pair(r, "skin", "other");
	CHECK(p != nullptr);
	CHECK_EQ(p->files, 1);
	CHECK(p->choosable);
	CHECK(!p->problem);
}

void LooseBeatsPak()
{
	const ClashReport r = ClashAnalyze({Mod("first", {}, {"gameres/menu.tga"}), Mod("second", {"gameres/menu.tga"})}, {});
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("second-folder"));
	const ClashReport both = ClashAnalyze({Mod("first", {}, {"gameres/menu.tga"}), Mod("second", {}, {"gameres/menu.tga"})}, {});
	CHECK_EQ(Used(both, "gameres/menu.tga"), std::string("first-folder"));
}

void GameplayClashIsAProblem()
{
	const ClashReport r = ClashAnalyze({Mod("a", {"data/units.xml", "gameres/menu.tga"}), Mod("b", {"data/units.xml", "gameres/menu.tga"})}, {});
	const ClashPair *p = Pair(r, "a", "b");
	CHECK(p != nullptr);
	CHECK_EQ(p->files, 2);
	CHECK_EQ(p->gameplay, 1);
	CHECK(p->problem);
	CHECK(!p->declared);
	CHECK(!p->choosable);
}

void DeclaredClashIsWanted()
{
	for (const char *how : {"A", "a"}) {
		const ClashReport r = ClashAnalyze({Mod("b", {"data/units.xml"}, {}, {how}), Mod("A", {"data/units.xml"})}, {});
		const ClashPair *p = Pair(r, "b", "A");
		CHECK(p != nullptr);
		CHECK(p->declared);
		CHECK(!p->problem);
	}
	const ClashReport r = ClashAnalyze({Mod("addon", {"data/units.xml"}), Mod("base", {"data/units.xml"}, {}, {"addon"})}, {});
	CHECK(!Pair(r, "addon", "base")->problem);
}

void CompatibilityPatchSolvesIt()
{
	const ClashMod patch = Mod("patch", {"data/units.xml"}, {}, {"a", "b"});
	const ClashReport r = ClashAnalyze({patch, Mod("a", {"data/units.xml"}), Mod("b", {"data/units.xml"})}, {});
	CHECK_EQ(Used(r, "data/units.xml"), std::string("patch-folder"));
	for (const ClashPair &p : r.pairs) CHECK(!p.problem);
}

void PatchInsideAPakLosesToLooseFiles()
{
	const ClashMod patch = Mod("patch", {}, {"data/units.xml"}, {"a", "b"});
	const ClashReport r = ClashAnalyze({patch, Mod("a", {"data/units.xml"}), Mod("b", {"data/units.xml"})}, {});
	CHECK_EQ(Used(r, "data/units.xml"), std::string("a-folder"));
	CHECK(Pair(r, "a", "b")->problem);
	CHECK(!Pair(r, "patch", "a")->problem);
	CHECK(!Pair(r, "patch", "b")->problem);
}

void EveryPairThatSharesIsBlamed()
{
	// a names b, so that pair is wanted; c shares the file with both: a, the winner, and b, who lost to a, are each blamed for it.
	const ClashReport r = ClashAnalyze({Mod("a", {"data/units.xml"}, {}, {"b"}), Mod("b", {"data/units.xml"}), Mod("c", {"data/units.xml"})}, {});
	CHECK(!Pair(r, "a", "b")->problem);
	CHECK(Pair(r, "a", "c")->problem);
	CHECK(Pair(r, "b", "c")->problem);
	// Three that share it and name nobody: three pairs, not two.
	const ClashReport three = ClashAnalyze({Mod("a", {"data/units.xml"}), Mod("b", {"data/units.xml"}), Mod("c", {"data/units.xml"})}, {});
	CHECK_EQ(three.pairs.size(), static_cast<size_t>(3));
	for (const ClashPair &pr : three.pairs) CHECK(pr.problem);
	// A compatibility patch that names both packs serves the file: they are not blamed for it.
	const ClashReport patched = ClashAnalyze({Mod("patch", {"data/units.xml"}, {}, {"a", "b"}), Mod("a", {"data/units.xml"}), Mod("b", {"data/units.xml"})}, {});
	CHECK(!Pair(patched, "a", "b")->problem);
}

void MapsAreNotChoosable()
{
	const ClashReport r = ClashAnalyze({Mod("a", {"scenarios/x.bfhp", "gameres/menu.tga"}), Mod("b", {"scenarios/x.bfhp", "gameres/menu.tga"})},
		{{"b", "a"}});
	const ClashPair *p = Pair(r, "a", "b");
	CHECK_EQ(p->content, 1);
	CHECK(!p->problem);
	CHECK(!p->choosable);
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("a-folder"));
}

void ChoiceForCosmeticFiles()
{
	const std::vector<ClashMod> mods = {Mod("a", {"gameres/menu.tga", "sounds/click.wav"}), Mod("b", {"gameres/menu.tga"}, {"sounds/click.wav"})};
	const ClashReport plain = ClashAnalyze(mods, {});
	CHECK_EQ(Used(plain, "gameres/menu.tga"), std::string("a-folder"));
	CHECK_EQ(Used(plain, "sounds/click.wav"), std::string("a-folder"));
	const ClashReport chosen = ClashAnalyze(mods, {{"B", "a"}});
	CHECK_EQ(Used(chosen, "gameres/menu.tga"), std::string("b-folder"));
	CHECK_EQ(File(chosen, "gameres/menu.tga")->fallback, std::string("a-folder"));
	CHECK_EQ(Used(chosen, "sounds/click.wav"), std::string("a-folder"));
	const ClashReport same = ClashAnalyze(mods, {{"a", "b"}});
	CHECK_EQ(Used(same, "gameres/menu.tga"), std::string("a-folder"));
}

void ChoiceNeverTouchesGameplay()
{
	const std::vector<ClashMod> mods = {Mod("a", {"data/units.xml", "gameres/menu.tga"}, {}, {"b"}), Mod("b", {"data/units.xml", "gameres/menu.tga"})};
	const ClashReport r = ClashAnalyze(mods, {{"b", "a"}});
	CHECK_EQ(Used(r, "data/units.xml"), std::string("a-folder"));
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("a-folder"));
	CHECK(!Pair(r, "a", "b")->choosable);
}

void ChoiceWithUnknownModsIsIgnored()
{
	const ClashReport r = ClashAnalyze({Mod("a", {"gameres/menu.tga"}), Mod("b", {"gameres/menu.tga"})}, {{"gone", "a"}, {"b", "gone"}, {"a", "a"}});
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("a-folder"));
}

bool FileChosen(const ClashReport &r, const std::string &path)
{
	const ClashFile *f = File(r, path);
	return f && f->fileChosen;
}

void FileChoiceForOneCosmeticFile()
{
	const std::vector<ClashMod> mods = {Mod("a", {"gameres/menu.tga", "gameres/icon.tga"}), Mod("b", {"gameres/menu.tga", "gameres/icon.tga"})};
	const ClashReport r = ClashAnalyze(mods, {}, {{"gameres/menu.tga", "b"}});
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("b-folder"));
	CHECK(FileChosen(r, "gameres/menu.tga"));
	CHECK_EQ(File(r, "gameres/menu.tga")->fallback, std::string("a-folder"));
	CHECK_EQ(Used(r, "gameres/icon.tga"), std::string("a-folder"));
	CHECK(!FileChosen(r, "gameres/icon.tga"));
	CHECK(!FileChosen(ClashAnalyze(mods, {}), "gameres/menu.tga"));
	const ClashReport loose = ClashAnalyze(mods, {}, {{"GameRes\\Menu.TGA", "B"}});
	CHECK_EQ(Used(loose, "gameres/menu.tga"), std::string("b-folder"));
	const ClashReport winner = ClashAnalyze(mods, {}, {{"gameres/menu.tga", "a"}});
	CHECK_EQ(Used(winner, "gameres/menu.tga"), std::string("a-folder"));
	CHECK(FileChosen(winner, "gameres/menu.tga"));
}

void FileChoiceNeedsALooseFile()
{
	const std::vector<ClashMod> mods = {Mod("a", {"gameres/menu.tga"}), Mod("b", {}, {"gameres/menu.tga"})};
	const ClashReport r = ClashAnalyze(mods, {}, {{"gameres/menu.tga", "b"}});
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("a-folder"));
	CHECK(!FileChosen(r, "gameres/menu.tga"));
}

void FileChoiceBeatsPairChoice()
{
	const std::vector<ClashMod> mods = {Mod("a", {"gameres/menu.tga", "gameres/icon.tga"}), Mod("b", {"gameres/menu.tga", "gameres/icon.tga"})};
	const ClashReport r = ClashAnalyze(mods, {{"b", "a"}}, {{"gameres/menu.tga", "a"}});
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("a-folder"));
	CHECK(FileChosen(r, "gameres/menu.tga"));
	CHECK_EQ(Used(r, "gameres/icon.tga"), std::string("b-folder"));
	CHECK(!FileChosen(r, "gameres/icon.tga"));
	const ClashReport last = ClashAnalyze(mods, {}, {{"gameres/menu.tga", "a"}, {"gameres/menu.tga", "b"}});
	CHECK_EQ(Used(last, "gameres/menu.tga"), std::string("b-folder"));
}

void FileChoiceNeverTouchesGameplayOrMaps()
{
	const std::vector<ClashMod> mods = {Mod("a", {"data/units.xml", "scenarios/x.bfhp", "gameres/menu.tga"}),
		Mod("b", {"data/units.xml", "scenarios/x.bfhp", "gameres/menu.tga"})};
	const ClashReport r = ClashAnalyze(mods, {}, {{"data/units.xml", "b"}, {"scenarios/x.bfhp", "b"}, {"gameres/menu.tga", "b"}});
	CHECK_EQ(Used(r, "data/units.xml"), std::string("a-folder"));
	CHECK(!FileChosen(r, "data/units.xml"));
	CHECK_EQ(Used(r, "scenarios/x.bfhp"), std::string("a-folder"));
	CHECK(!FileChosen(r, "scenarios/x.bfhp"));
	CHECK(!Pair(r, "a", "b")->choosable);
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("b-folder"));
	CHECK(FileChosen(r, "gameres/menu.tga"));
}

void FileChoiceWithUnknownModsIsIgnored()
{
	const std::vector<ClashMod> mods = {Mod("a", {"gameres/menu.tga"}), Mod("b", {"gameres/menu.tga"}), Mod("c", {"gameres/other.tga"})};
	for (const char *use : {"gone", "c", ""}) {
		const ClashReport r = ClashAnalyze(mods, {}, {{"gameres/menu.tga", use}});
		CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("a-folder"));
		CHECK(!FileChosen(r, "gameres/menu.tga"));
	}
	CHECK(File(ClashAnalyze(mods, {}, {{"gameres/other.tga", "a"}}), "gameres/other.tga") == nullptr);
}

void FileChoiceAmongThree()
{
	const std::vector<ClashMod> mods = {Mod("a", {"gameres/menu.tga"}), Mod("b", {}, {"gameres/menu.tga"}), Mod("c", {"gameres/menu.tga"})};
	const ClashReport r = ClashAnalyze(mods, {}, {{"gameres/menu.tga", "c"}});
	CHECK_EQ(Used(r, "gameres/menu.tga"), std::string("c-folder"));
	CHECK(File(r, "gameres/menu.tga")->loose == (std::vector<bool>{true, false, true}));
}

void SameValueFirstInOrderWins()
{
	const ClashReport r = ClashAnalyze({Patcher("a", {Set("/unit/@hp", "10"), Set("/unit/@speed", "2")}), Patcher("b", {Set("/unit/@hp", "20")})}, {});
	CHECK(r.files.empty());
	CHECK(r.pairs.empty());
	CHECK_EQ(r.values.size(), size_t(1));
	const ValueClash *c = Lost(r, "a", "b");
	CHECK(c != nullptr);
	if (c) {
		CHECK_EQ(c->values.size(), size_t(1));
		CHECK_EQ(c->values[0].key, std::string("/unit/@hp"));
		CHECK_EQ(c->values[0].value, std::string("10"));
	}
}

void EqualValuesDoNotClash()
{
	CHECK(ClashAnalyze({Patcher("a", {Set("/unit/@hp", "10")}), Patcher("b", {Set("/unit/@hp", "10")})}, {}).values.empty());
	CHECK(ClashAnalyze({Patcher("a", {Unset("/unit/@hp")}), Patcher("b", {Unset("/unit/@hp")})}, {}).values.empty());
	CHECK(Lost(ClashAnalyze({Patcher("a", {Unset("/unit/@hp")}), Patcher("b", {Set("/unit/@hp", "")})}, {}), "a", "b") != nullptr);
	CHECK(Lost(ClashAnalyze({Patcher("a", {Set("/unit/@hp", "10")}), Patcher("b", {Unset("/unit/@hp")})}, {}), "a", "b") != nullptr);
}

void OtherFilesAndKeysDoNotClash()
{
	CHECK(ClashAnalyze({Patcher("a", {Set("/unit/@hp", "1")}), Patcher("b", {Set("/unit/@hp", "2", "data/other.xml")})}, {}).values.empty());
	CHECK(ClashAnalyze({Patcher("a", {Set("/unit/@hp", "1")}), Patcher("b", {Set("/unit/@armor", "2")})}, {}).values.empty());
}

void DeclaredValuesAreWanted()
{
	CHECK(ClashAnalyze({Patcher("a", {Set("/unit/@hp", "1")}, {"B"}), Patcher("b", {Set("/unit/@hp", "2")})}, {}).values.empty());
	CHECK(ClashAnalyze({Patcher("a", {Set("/unit/@hp", "1")}), Patcher("b", {Set("/unit/@hp", "2")}, {"a"})}, {}).values.empty());
	const ClashReport r = ClashAnalyze(
		{Patcher("patch", {Set("/unit/@hp", "3")}, {"a", "b"}), Patcher("a", {Set("/unit/@hp", "1")}), Patcher("b", {Set("/unit/@hp", "2")})}, {});
	CHECK(r.values.empty());
}

void OnlyTheWinnerTakesValues()
{
	const ClashReport r =
		ClashAnalyze({Patcher("a", {Set("/unit/@hp", "1")}), Patcher("b", {Set("/unit/@hp", "2")}), Patcher("c", {Set("/unit/@hp", "3")})}, {});
	CHECK_EQ(r.values.size(), size_t(2));
	CHECK(Lost(r, "a", "b") != nullptr);
	CHECK(Lost(r, "a", "c") != nullptr);
	CHECK(Lost(r, "b", "c") == nullptr);
	const ClashReport same =
		ClashAnalyze({Patcher("a", {Set("/unit/@hp", "1")}), Patcher("b", {Set("/unit/@hp", "2")}), Patcher("c", {Set("/unit/@hp", "1")})}, {});
	CHECK_EQ(same.values.size(), size_t(1));
	CHECK(Lost(same, "a", "b") != nullptr);
}

void LastValueOfAPackCounts()
{
	CHECK(ClashAnalyze({Patcher("a", {Set("/unit/@hp", "1"), Set("/unit/@hp", "2")}), Patcher("b", {Set("/unit/@hp", "2")})}, {}).values.empty());
	const ClashReport r = ClashAnalyze({Patcher("a", {Set("/unit/@hp", "1")}), Patcher("b", {Set("/unit/@hp", "1"), Unset("/unit/@hp")})}, {});
	CHECK(Lost(r, "a", "b") != nullptr);
}

void ValuesOfAPairAreGrouped()
{
	const ClashMod a = Patcher("a", {Set("/unit/@speed", "1"), Set("/unit/@hp", "1"), Set("[game]speed", "1", "options/game.ini")});
	const ClashMod b = Patcher("b", {Set("/unit/@hp", "2"), Set("/unit/@speed", "2"), Set("[game]speed", "2", "options/game.ini")});
	const ClashReport r = ClashAnalyze({a, b}, {});
	CHECK_EQ(r.values.size(), size_t(1));
	const ValueClash *c = Lost(r, "a", "b");
	CHECK(c != nullptr);
	if (c) {
		CHECK_EQ(c->values.size(), size_t(3));
		if (c->values.size() == 3) {
			CHECK_EQ(c->values[0].key, std::string("/unit/@hp"));
			CHECK_EQ(c->values[1].key, std::string("/unit/@speed"));
			CHECK_EQ(c->values[2].file, std::string("options/game.ini"));
		}
	}
}

void DifferentSelectorsSameValue()
{
	const std::string base = "<units>\n\t<unit name=\"legionary\" hp=\"100\"/>\n\t<unit name=\"archer\" hp=\"50\"/>\n</units>\n";
	const std::string first = "<patch><set select=\"//unit[@name='legionary']\" hp=\"150\"/></patch>";
	const std::string second = "<patch><set select=\"/units/unit[1]\" hp=\"120\"/></patch>";
	const std::vector<std::vector<PatchedValue>> resolved = PatchXmlResolve("data/units.xml", base, {}, {second, first});
	CHECK_EQ(resolved.size(), size_t(2));
	if (resolved.size() != 2) return;
	const ClashReport r = ClashAnalyze({Patcher("a", resolved[1]), Patcher("b", resolved[0])}, {});
	CHECK_EQ(r.values.size(), size_t(1));
	const ValueClash *c = Lost(r, "a", "b");
	CHECK(c != nullptr);
	if (c && c->values.size() == 1) {
		CHECK_EQ(c->values[0].label, std::string("//unit[@name='legionary']/@hp"));
		CHECK_EQ(c->values[0].value, std::string("150"));
	}
	const ClashReport byText = ClashAnalyze({Patcher("a", PatchValues("data/units.xml", first)), Patcher("b", PatchValues("data/units.xml", second))}, {});
	CHECK(byText.values.empty());
	const std::string other = "<patch><set select=\"/units/unit[2]\" hp=\"120\"/></patch>";
	const std::vector<std::vector<PatchedValue>> apart = PatchXmlResolve("data/units.xml", base, {}, {other, first});
	if (apart.size() == 2) CHECK(ClashAnalyze({Patcher("a", apart[1]), Patcher("b", apart[0])}, {}).values.empty());
}

void ChoiceAmongThree()
{
	const std::vector<ClashMod> mods = {Mod("a", {"gameres/menu.tga"}), Mod("b", {"gameres/menu.tga"}), Mod("c", {"gameres/menu.tga"})};
	CHECK_EQ(Used(ClashAnalyze(mods, {{"c", "a"}}), "gameres/menu.tga"), std::string("c-folder"));
	CHECK_EQ(Used(ClashAnalyze(mods, {{"c", "b"}}), "gameres/menu.tga"), std::string("a-folder"));
	CHECK_EQ(Used(ClashAnalyze(mods, {{"b", "a"}, {"c", "b"}}), "gameres/menu.tga"), std::string("c-folder"));
	const std::string cycle = Used(ClashAnalyze(mods, {{"b", "a"}, {"c", "b"}, {"a", "c"}}), "gameres/menu.tga");
	CHECK_EQ(cycle, Used(ClashAnalyze(mods, {{"b", "a"}, {"c", "b"}, {"a", "c"}}), "gameres/menu.tga"));
}

}

RulesetClashMod Ruleset(const std::string &pack, const std::string &layer, std::vector<std::string> paths, std::vector<PatchedValue> values = {})
{
	RulesetClashMod r;
	r.pack = pack;
	r.layer = layer;
	r.paths = paths;
	r.loose = paths;
	r.values = values;
	return r;
}

// A room mounts one ruleset, so rulesets that change the same gameplay files are alternatives; the comparison only reports them.
void RulesetsOfOtherPacksAreAlternatives()
{
	const std::vector<RulesetShared> r = RulesetCompare({Ruleset("cm", "rules", {"data/classes/a.sc.xml", "data/classes/b.sc.xml", "gameres/x.tga"}),
		Ruleset("mci", "rules", {"data/classes/a.sc.xml", "data/classes/c.sc.xml", "gameres/x.tga"}),
		Ruleset("other", "rules", {"data/classes/z.sc.xml"})});
	CHECK_EQ(r.size(), static_cast<size_t>(1));
	if (r.size() != 1) return;
	CHECK_EQ(r[0].packA, "cm");
	CHECK_EQ(r[0].packB, "mci");
	CHECK_EQ(r[0].files, 1);
	CHECK_EQ(r[0].values, 0);
}

void RulesetsOfOnePackAreNotCompared()
{
	CHECK(RulesetCompare({Ruleset("cm", "cheap", {"data/const.ini"}), Ruleset("cm", "costly", {"data/const.ini"})}).empty());
}

void RulesetsShareValuesToo()
{
	const std::vector<RulesetShared> r = RulesetCompare({Ruleset("cm", "a", {}, {Set("hp", "10", "data/const.ini"), Set("gold", "5", "data/const.ini")}),
		Ruleset("mci", "b", {}, {Set("hp", "20", "data/const.ini"), Set("gold", "5", "data/const.ini")})});
	CHECK_EQ(r.size(), static_cast<size_t>(1));
	if (r.size() != 1) return;
	CHECK_EQ(r[0].files, 0);
	CHECK_EQ(r[0].values, 1);
	CHECK_EQ(r[0].layerA, "a");
	CHECK_EQ(r[0].layerB, "b");
}

void CosmeticFilesAreNotAlternatives()
{
	CHECK(RulesetCompare({Ruleset("cm", "a", {"gameres/x.tga"}), Ruleset("mci", "b", {"gameres/x.tga"})}).empty());
	CHECK(RulesetCompare({}).empty());
}

void VolumeNamesAreTheSamePath()
{
	// gameres/ is the volume of ui/: the engine looks both up as ui/x.bmp, so two packs that spell it differently share the file.
	const ClashReport r = ClashAnalyze({Mod("a", {"gameres/icons/x.bmp"}), Mod("b", {"UI\\Icons\\X.bmp"})}, {});
	CHECK_EQ(r.files.size(), static_cast<size_t>(1));
	CHECK_EQ(r.files[0].path, std::string("gameres/icons/x.bmp"));
	CHECK(Pair(r, "a", "b") != nullptr);
	CHECK_EQ(Used(r, "gameres/icons/x.bmp"), std::string("a-folder"));
	// Both spellings in one pack are one file of that pack, not a clash with itself.
	const ClashReport own = ClashAnalyze({Mod("a", {"gameres/icons/x.bmp", "ui/icons/x.bmp"}), Mod("b", {"gameres/icons/y.bmp"})}, {});
	CHECK(own.files.empty());
	CHECK(own.pairs.empty());
	// A gameplay file stays gameplay under its alias.
	const ClashReport rules = ClashAnalyze({Mod("a", {"gameini/x.ini"}), Mod("b", {"data/interface/x.ini"})}, {});
	CHECK_EQ(rules.files.size(), static_cast<size_t>(1));
}

void FileChoiceFollowsTheVolumeName()
{
	ClashFileChoice choice;
	choice.path = "ui/icons/x.bmp";
	choice.use = "b";
	const ClashReport r = ClashAnalyze({Mod("a", {"gameres/icons/x.bmp"}), Mod("b", {"ui/icons/x.bmp"})}, {}, {choice});
	CHECK_EQ(Used(r, "gameres/icons/x.bmp"), std::string("b-folder"));
}

void MenuSkinPathsNeverClash()
{
	// The themes replaced the menu skin: none of these is shared, whatever the bytes, the spelling or the kind (data/ is gameplay).
	const std::vector<std::string> skin = {"ui/menu/button.bmp", "gameres/menu/frame.bmp", "menures/logo.bmp", "currentlang/menubackground.bmp",
		"currentlang/help.xml", "currentlang/tips.xml", "data/interface/menu/template.ini", "menuini/mainmenu.ini", "local/spanish/menubackground.bmp"};
	const ClashReport r = ClashAnalyze({Mod("a", skin), Mod("b", skin), Mod("c", skin)}, {});
	CHECK(r.files.empty());
	CHECK(r.pairs.empty());
	// Next to them, a real shared file still shows.
	std::vector<std::string> more = skin;
	more.push_back("ui/icons/x.bmp");
	const ClashReport mixed = ClashAnalyze({Mod("a", more), Mod("b", more)}, {});
	CHECK_EQ(mixed.files.size(), static_cast<size_t>(1));
	CHECK_EQ(mixed.files[0].path, std::string("ui/icons/x.bmp"));
	CHECK_EQ(Pair(mixed, "a", "b")->files, 1);
	CHECK(!Pair(mixed, "a", "b")->problem);
}

void MenuSkinValuesAreNotNotices()
{
	const std::string kept = "editorini/uniticons.ini";
	const ClashReport r = ClashAnalyze({Patcher("a", {Set("RectWH", "1", "menuini/template.ini"), Set("RectWH", "1", "data/interface/menu/mainmenu.ini"), Set("Icon", "1", kept)}),
		Patcher("b", {Set("RectWH", "2", "menuini/template.ini"), Set("RectWH", "2", "data/interface/menu/mainmenu.ini"), Set("Icon", "2", kept)})}, {});
	const ValueClash *c = Lost(r, "a", "b");
	CHECK(c != nullptr);
	CHECK_EQ(c ? c->values.size() : 0, static_cast<size_t>(1));
	CHECK_EQ(c ? c->values[0].file : std::string(), kept);
}

ClashMod Hashed(const std::string &id, std::vector<std::pair<std::string, uint64_t>> files)
{
	ClashMod m = Mod(id, {});
	for (const auto &f : files) {
		m.loose.push_back(f.first);
		m.paths.push_back(f.first);
		m.hash[f.first] = f.second;
	}
	return m;
}

void IdenticalBytesAreNotAClash()
{
	// Three packs with the same copy of a gameplay file and of a picture: no pair, no winner, no problem.
	const std::vector<std::pair<std::string, uint64_t>> same = {{"data/randommap/a.rm.xml", 7}, {"ui/icons/x.bmp", 9}};
	const ClashReport r = ClashAnalyze({Hashed("a", same), Hashed("b", same), Hashed("c", same)}, {});
	CHECK(r.files.empty());
	CHECK(r.pairs.empty());
}

void DifferentBytesAreAClashAsBefore()
{
	const ClashReport r = ClashAnalyze({Hashed("a", {{"data/units.xml", 1}}), Hashed("b", {{"data/units.xml", 2}})}, {});
	CHECK_EQ(r.files.size(), static_cast<size_t>(1));
	CHECK(Pair(r, "a", "b")->problem);
	CHECK_EQ(Used(r, "data/units.xml"), std::string("a-folder"));
	// Unknown is different: no hash at all, hash 0, and a file inside a pak.
	const ClashReport none = ClashAnalyze({Mod("a", {"data/units.xml"}), Mod("b", {"data/units.xml"})}, {});
	CHECK(Pair(none, "a", "b")->problem);
	const ClashReport zero = ClashAnalyze({Hashed("a", {{"data/units.xml", 0}}), Hashed("b", {{"data/units.xml", 0}})}, {});
	CHECK(Pair(zero, "a", "b")->problem);
	ClashMod packed = Hashed("b", {});
	packed.paths.push_back("data/units.xml");
	packed.hash["data/units.xml"] = 5;
	const ClashReport pak = ClashAnalyze({Hashed("a", {{"data/units.xml", 5}}), packed}, {});
	CHECK(Pair(pak, "a", "b") == nullptr);
}

void IdenticalThenOneDiffers()
{
	// a and b share one copy, c has another: only c's pairs count, and c is blamed whoever serves the file.
	const ClashReport r = ClashAnalyze({Hashed("a", {{"data/units.xml", 1}}), Hashed("b", {{"data/units.xml", 1}}), Hashed("c", {{"data/units.xml", 2}})}, {});
	CHECK(Pair(r, "a", "b") == nullptr);
	CHECK(Pair(r, "a", "c")->problem);
	CHECK(Pair(r, "b", "c")->problem);
	CHECK_EQ(Pair(r, "a", "c")->files, 1);
	const ClashReport last = ClashAnalyze({Hashed("c", {{"data/units.xml", 2}}), Hashed("a", {{"data/units.xml", 1}}), Hashed("b", {{"data/units.xml", 1}})}, {});
	CHECK(Pair(last, "c", "a")->problem);
	CHECK(Pair(last, "c", "b")->problem);
	CHECK(Pair(last, "a", "b") == nullptr);
}

void IdenticalAcrossSpellingAndCase()
{
	const ClashReport r = ClashAnalyze({Hashed("a", {{"gameres/icons/x.bmp", 4}}), Hashed("b", {{"ui/icons/x.bmp", 4}})}, {});
	CHECK(r.files.empty());
	const ClashMod upper = Hashed("b", {{"UI\\Icons\\X.bmp", 4}});
	CHECK(ClashAnalyze({Hashed("a", {{"ui/icons/x.bmp", 4}}), upper}, {}).files.empty());
	CHECK_EQ(ClashAnalyze({Hashed("a", {{"ui/icons/x.bmp", 4}}), Hashed("b", {{"UI\\Icons\\X.bmp", 5}})}, {}).files.size(), static_cast<size_t>(1));
}

void EmptyAndTwiceListedFiles()
{
	// An empty file has a hash like any other (ClashHashOf of the SHA-256 of nothing); two packs with one are the same.
	const uint64_t empty = ClashHashOf("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	CHECK(empty != 0);
	CHECK(ClashAnalyze({Hashed("a", {{"sounds/a.wav", empty}}), Hashed("b", {{"sounds/a.wav", empty}})}, {}).files.empty());
	// One file listed twice in a pack, or under two spellings with different hashes (unknown), is no clash with itself and no match with a copy.
	ClashMod twice = Hashed("a", {{"data/units.xml", 3}});
	twice.paths.push_back("data/units.xml");
	CHECK(ClashAnalyze({twice, Hashed("b", {{"data/units.xml", 3}})}, {}).files.empty());
	CHECK(ClashAnalyze({Hashed("a", {{"gameini/x.ini", 3}, {"data/interface/x.ini", 4}}), Hashed("b", {{"data/interface/x.ini", 3}})}, {}).files.size() == 1);
}

void MenuSkinStaysOutEvenWhenDifferent()
{
	const ClashReport r = ClashAnalyze({Hashed("a", {{"ui/menu/x.bmp", 1}}), Hashed("b", {{"ui/menu/x.bmp", 2}})}, {});
	CHECK(r.files.empty());
}

void ThousandPacksOfThousandPaths()
{
	// 1000 packs x 1000 paths, 100 shared by all with one hash and 100 with a hash of their own: the scan and the report stay fast.
	std::vector<ClashMod> mods;
	for (int i = 0; i < 1000; i++) {
		std::vector<std::pair<std::string, uint64_t>> files;
		for (int k = 0; k < 800; k++) files.push_back({"mod" + std::to_string(i) + "/f" + std::to_string(k) + ".bmp", static_cast<uint64_t>(k + 1)});
		for (int k = 0; k < 100; k++) files.push_back({"shared/same" + std::to_string(k) + ".bmp", 77});
		for (int k = 0; k < 100; k++) files.push_back({"shared/own" + std::to_string(k) + ".bmp", static_cast<uint64_t>(i + 1)});
		mods.push_back(Hashed("p" + std::to_string(i), files));
	}
	const DWORD start = GetTickCount();
	const ClashReport r = ClashAnalyze(mods, {});
	const DWORD took = GetTickCount() - start;
	CHECK_EQ(r.files.size(), static_cast<size_t>(100));
	CHECK(took < 60000);
}

// The 13 big mods of PR #81 (docs/plans/cross-compat-analysis.md of community-mods, 3.3-3.4), reduced to the shape of their gameplay clashes: 8 pairs of
// packages, 118 shared gameplay files, 90 of them byte-identical copies and 28 different. Paths are made up; the counts are the measured ones.
struct Group {
	const char *a, *b;
	int identical, different;
};
const Group kHardPairs[] = {{"asvr", "mci", 51, 1}, {"caes", "g1.8", 11, 0}, {"asvr", "g4.2", 10, 10}, {"g1.8", "malp", 7, 2}, {"lega", "m3.6", 7, 0}, {"g4.2", "malp", 3, 12}, {"asvr", "cgwr", 1, 2}, {"caes", "lega", 0, 1}};
const char *const kThirteen[] = {"asvr", "caes", "cgwr", "comm", "g1.8", "g2.3", "g253", "g261", "g4.2", "lega", "mci", "m3.6", "malp"};

std::vector<ClashMod> Thirteen()
{
	std::vector<std::vector<std::pair<std::string, uint64_t>>> files(13);
	auto index = [&](const std::string &id) {
		for (size_t i = 0; i < 13; i++) {
			if (id == kThirteen[i]) return i;
		}
		return size_t(0);
	};
	uint64_t next = 100;
	for (const Group &g : kHardPairs) {
		for (int k = 0; k < g.identical + g.different; k++) {
			const std::string path = std::string("data/") + g.a + "_" + g.b + "/f" + std::to_string(k) + (k % 2 ? ".vs" : ".sc.xml");
			const uint64_t one = ++next, other = k < g.identical ? one : ++next;
			files[index(g.a)].push_back({path, one});
			files[index(g.b)].push_back({path, other});
		}
	}
	// The Caesar / Greek line block of identical art (3.3: 500-670 shared paths, 95-100 % identical), and the menu skin the themes replaced (22 differing paths).
	const char *const greek[] = {"caes", "g1.8", "g2.3", "g253", "g261", "g4.2"};
	for (int k = 0; k < 60; k++) {
		for (const char *id : greek) files[index(id)].push_back({"ui/cmdbar/actions/icon" + std::to_string(k) + ".bmp", 5000 + static_cast<uint64_t>(k)});
	}
	for (int k = 0; k < 22; k++) {
		for (const char *id : {"asvr", "mci", "g4.2", "malp"}) files[index(id)].push_back({"ui/menu/skin" + std::to_string(k) + ".bmp", ++next});
	}
	std::vector<ClashMod> out;
	for (size_t i = 0; i < 13; i++) out.push_back(Hashed(kThirteen[i], files[i]));
	return out;
}

int HardFiles(const ClashReport &r)
{
	int n = 0;
	for (const ClashFile &f : r.files) n += f.kind == kClashGameplay;
	return n;
}

int HardPairs(const ClashReport &r)
{
	int n = 0;
	for (const ClashPair &p : r.pairs) n += p.problem;
	return n;
}

void ReplicaOfTheThirteen()
{
	// Without the hashes, as the engine was: 118 gameplay files in 8 pairs, and every pair of the Greek block with its 60 icons.
	std::vector<ClashMod> blind = Thirteen();
	for (ClashMod &m : blind) m.hash.clear();
	const ClashReport before = ClashAnalyze(blind, {});
	CHECK_EQ(HardFiles(before), 118);
	CHECK_EQ(HardPairs(before), 8);
	CHECK_EQ(Pair(before, "g2.3", "g253")->files, 60);
	// With them: the 90 identical copies and the 60 identical icons are gone, the skin was never counted, and 28 files in 6 pairs are left.
	const ClashReport after = ClashAnalyze(Thirteen(), {});
	CHECK_EQ(HardFiles(after), 28);
	CHECK_EQ(HardPairs(after), 6);
	CHECK(Pair(after, "g2.3", "g253") == nullptr);
	CHECK(Pair(after, "caes", "g1.8") == nullptr);
	CHECK(Pair(after, "lega", "m3.6") == nullptr);
	CHECK(Pair(after, "asvr", "mci")->problem);
	CHECK_EQ(Pair(after, "asvr", "mci")->gameplay, 1);
	CHECK_EQ(Pair(after, "g4.2", "malp")->gameplay, 12);
	CHECK_EQ(Pair(after, "asvr", "g4.2")->gameplay, 10);
	CHECK_EQ(Pair(after, "g1.8", "malp")->gameplay, 2);
	CHECK_EQ(Pair(after, "asvr", "cgwr")->gameplay, 2);
	CHECK_EQ(Pair(after, "caes", "lega")->gameplay, 1);
	// The packages that served 90 copies serve the same file as before: the load order is not touched, and neither is what the 28 differing ones do.
	CHECK_EQ(Used(after, "data/asvr_g4.2/f11.vs"), std::string("asvr-folder"));
	CHECK_EQ(after.files.size(), static_cast<size_t>(28));
}

void HashesOfLooseFiles()
{
	const std::unordered_map<std::string, std::string> sha = {{"units/a.xml", "00000000000000ff11"}, {"local/english/voices/v.ogg", "abcdef0123456789aa"}, {"units/zero.xml", ""}, {"units/short.xml", "ab"}};
	const auto h = LooseFileHashes({"units/a.xml", "currentlang/voices/v.ogg", "units/zero.xml", "units/short.xml", "units/missing.xml"}, sha, "english");
	CHECK_EQ(h.size(), static_cast<size_t>(2));
	CHECK_EQ(h.at("units/a.xml"), static_cast<uint64_t>(0xff));
	CHECK_EQ(h.at("currentlang/voices/v.ogg"), ClashHashOf("abcdef0123456789"));
	CHECK(LooseFileHashes({"currentlang/voices/v.ogg"}, sha, "spanish").empty());
	CHECK_EQ(ClashHashOf("zz00000000000000"), static_cast<uint64_t>(0));
	CHECK_EQ(ClashHashOf("0000000000000000aa"), static_cast<uint64_t>(0));
	CHECK(ClashHashOf("0000000000000001") != ClashHashOf("0000000000000002"));
}

void IdenticalCopyIsNobodysWin()
{
	// b and a ship the same x.bmp, c another: b's copy is served, and a has those same bytes, so a loses nothing to b there. They still clash on y.bmp,
	// which b serves: that is the only file counted between the two (first in the order, b, wins it).
	const ClashReport r = ClashAnalyze({Hashed("b", {{"ui/x.bmp", 1}, {"ui/y.bmp", 3}}), Hashed("a", {{"ui/x.bmp", 1}, {"ui/y.bmp", 4}}), Hashed("c", {{"ui/x.bmp", 2}})}, {});
	const ClashPair *ab = Pair(r, "b", "a");
	CHECK(ab != nullptr);
	CHECK_EQ(ab ? ab->files : 0, 1);
	CHECK_EQ(ab ? ab->aWins : -1, 1);
	CHECK_EQ(ab ? ab->bWins : -1, 0);
	const ClashPair *ac = Pair(r, "b", "c");
	CHECK_EQ(ac ? ac->aWins : -1, 1);
	CHECK_EQ(ac ? ac->bWins : -1, 0);
	const ClashPair *bc = Pair(r, "a", "c");
	CHECK_EQ(bc ? bc->aWins : -1, 0);
	CHECK_EQ(bc ? bc->bWins : -1, 0);
}

int main()
{
	IdenticalCopyIsNobodysWin();
	IdenticalBytesAreNotAClash();
	DifferentBytesAreAClashAsBefore();
	IdenticalThenOneDiffers();
	IdenticalAcrossSpellingAndCase();
	EmptyAndTwiceListedFiles();
	MenuSkinStaysOutEvenWhenDifferent();
	ThousandPacksOfThousandPaths();
	HashesOfLooseFiles();
	ReplicaOfTheThirteen();
	MenuSkinPathsNeverClash();
	MenuSkinValuesAreNotNotices();
	VolumeNamesAreTheSamePath();
	FileChoiceFollowsTheVolumeName();
	RulesetsOfOtherPacksAreAlternatives();
	RulesetsOfOnePackAreNotCompared();
	RulesetsShareValuesToo();
	CosmeticFilesAreNotAlternatives();
	Kinds();
	NothingShared();
	FirstInOrderWins();
	LooseBeatsPak();
	GameplayClashIsAProblem();
	DeclaredClashIsWanted();
	CompatibilityPatchSolvesIt();
	PatchInsideAPakLosesToLooseFiles();
	EveryPairThatSharesIsBlamed();
	MapsAreNotChoosable();
	ChoiceForCosmeticFiles();
	ChoiceNeverTouchesGameplay();
	ChoiceWithUnknownModsIsIgnored();
	ChoiceAmongThree();
	FileChoiceForOneCosmeticFile();
	FileChoiceNeedsALooseFile();
	FileChoiceBeatsPairChoice();
	FileChoiceNeverTouchesGameplayOrMaps();
	FileChoiceWithUnknownModsIsIgnored();
	FileChoiceAmongThree();
	SameValueFirstInOrderWins();
	EqualValuesDoNotClash();
	OtherFilesAndKeysDoNotClash();
	DeclaredValuesAreWanted();
	OnlyTheWinnerTakesValues();
	LastValueOfAPackCounts();
	ValuesOfAPairAreGrouped();
	DifferentSelectorsSameValue();
	return test::Summary("modclash");
}
