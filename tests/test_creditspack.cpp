// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <string>
#include <vector>

#include "core/creditstext.h"
#include "game/creditspack.h"
#include "mods/fingerprint.h"
#include "mods/modrules.h"

using namespace mods_impl;

namespace {

CreditsPackSource Source(const char *name, const char *version, const char *text, bool civs = false, std::vector<std::string> authors = {})
{
	CreditsPackSource s;
	s.name = name;
	s.version = version;
	s.text = text;
	s.civs = civs;
	s.authors = std::move(authors);
	return s;
}

std::string Kinds(const CreditsDoc &d)
{
	std::string out;
	for (const CreditsItem &it : d.items) {
		switch (it.kind) {
		case kCreditsHeading: out += 'H'; break;
		case kCreditsSubtitle: out += 'S'; break;
		case kCreditsRole: out += 'R'; break;
		case kCreditsNote: out += 'N'; break;
		case kCreditsNames: out += 'L'; break;
		case kCreditsText: out += 'T'; break;
		case kCreditsRule: out += '='; break;
		}
	}
	return out;
}

// ---- Which file ----

void PickFollowsTheLanguageThenEnglishThenTheFirst()
{
	const std::vector<std::string> all = {"Spanish.txt", "english.txt", "Italian.TXT"};
	CHECK_EQ(CreditsPackPick(all, "spanish"), 0);
	CHECK_EQ(CreditsPackPick(all, "italian"), 2);
	CHECK_EQ(CreditsPackPick(all, "english"), 1);
	// A language the package does not have: English.
	CHECK_EQ(CreditsPackPick(all, "french"), 1);
	// No English either: the first by name, whatever the order the disk lists them in.
	CHECK_EQ(CreditsPackPick({"spanish.txt", "italian.txt"}, "french"), 1);
	CHECK_EQ(CreditsPackPick({"italian.txt", "spanish.txt"}, "french"), 0);
	// Not a .txt, or nothing at all.
	CHECK_EQ(CreditsPackPick({"english.md", ".txt", "notes"}, "english"), -1);
	CHECK_EQ(CreditsPackPick({}, "english"), -1);
	CHECK_EQ(CreditsPackPick({"english.md", "spanish.txt"}, "english"), 1);
	// The game's language not known yet: English.
	CHECK_EQ(CreditsPackPick(all, ""), 1);
}

// ---- The text ----

void CleanKeepsLinesAndDropsWhatIsNotText()
{
	CHECK_EQ(CreditsPackClean("Team\r\nAna\r\nLuis\r\n"), "Team\nAna\nLuis");
	CHECK_EQ(CreditsPackClean("A\n\n\n\n\nB"), "A\n\nB");
	CHECK_EQ(CreditsPackClean("Ana\x01 Luis\x7F"), "Ana Luis");
	// The marks that turn the text around.
	CHECK_EQ(CreditsPackClean("a\xE2\x80\xAE" "b"), "ab");
	CHECK_EQ(CreditsPackClean(""), "");
	CHECK_EQ(CreditsPackClean("  \r\n \n"), "");
	// UTF-8 stays; a BOM does not make the text look empty.
	CHECK_EQ(CreditsPackClean("Jos\xC3\xA9"), "Jos\xC3\xA9");
	CHECK(!CreditsPackClean("\xEF\xBB\xBF" "Team").empty());
	// UTF-16, with or without its mark, is refused, not drawn with holes.
	CHECK_EQ(CreditsPackClean(std::string("\xFF\xFE" "T\0e\0", 6)), "");
	CHECK_EQ(CreditsPackClean(std::string("T\0e\0a\0m\0", 8)), "");
	CHECK_EQ(CreditsPackClean(std::string("\xFE\xFF\0T", 4)), "");
	// Too long: cut at the limit, in a whole character.
	const std::string big(kCreditsPackMax + 100, 'a');
	CHECK(CreditsPackClean(big).size() <= kCreditsPackMax);
	std::string accents;
	for (size_t i = 0; i < kCreditsPackMax; i++) accents += "\xC3\xA9";
	const std::string cut = CreditsPackClean(accents);
	CHECK(cut.size() <= kCreditsPackMax);
	CHECK_EQ(cut.substr(cut.size() - 3), "...");
	// What is left before the dots is whole letters: even number of bytes.
	CHECK_EQ((cut.size() - 3) % 2, size_t(0));
}

// ---- The sections ----

void FileTextGetsAHeadingAndItsVersion()
{
	CreditsDoc doc;
	CreditsPackAppend(doc, Source("Caesar Mod", "1.2", "Caesar Mod\nA mod by Ana\n\nMusic\nLuis\nPedro"), "Version 1.2", "Created by");
	// Heading, version, then the text: its title, subtitle-less lines, a role and its names.
	CHECK_EQ(doc.items[0].kind, kCreditsHeading);
	CHECK_EQ(doc.items[0].lines[0], "Caesar Mod");
	CHECK_EQ(doc.items[1].kind, kCreditsSubtitle);
	CHECK_EQ(doc.items[1].lines[0], "Version 1.2");
	CHECK(doc.items.size() > 3);
	// One line of the index for the package, pointing to its heading; the text's own sections are not in it.
	CHECK_EQ(doc.index.size(), size_t(1));
	CHECK_EQ(doc.index[0].label, "Caesar Mod");
	CHECK_EQ(doc.index[0].item, size_t(0));
}

void SectionsComeInOrderWithARuleBetween()
{
	CreditsDoc doc;
	CreditsPackAppend(doc, Source("One", "1", "Name A"), "Version 1", "Created by");
	CreditsPackAppend(doc, Source("Two", "2", "Name B"), "Version 2", "Created by");
	CreditsPackAppend(doc, Source("Three", "", "Name C"), "Version ", "Created by");
	CHECK_EQ(doc.index.size(), size_t(3));
	CHECK_EQ(doc.index[0].label, "One");
	CHECK_EQ(doc.index[1].label, "Two");
	CHECK_EQ(doc.index[2].label, "Three");
	// Every index line points at its package's heading, after the rule that closes the one before.
	for (size_t i = 0; i < doc.index.size(); i++) {
		CHECK_EQ(doc.items[doc.index[i].item].kind, kCreditsHeading);
		if (i > 0) CHECK_EQ(doc.items[doc.index[i].item - 1].kind, kCreditsRule);
	}
	CHECK(doc.index[0].item < doc.index[1].item && doc.index[1].item < doc.index[2].item);
	// No version, no line for it.
	CHECK_EQ(doc.items[doc.index[2].item + 1].kind != kCreditsSubtitle, true);
	CHECK_EQ(Kinds(doc).find("=="), std::string::npos);
}

void CivilizationsWithoutAFileGetTheirAuthors()
{
	CreditsDoc doc;
	CreditsPackAppend(doc, Source("Greek Mod", "4.2", "", true, {"Ana", "Luis", "\x01Pedro"}), "Version 4.2", "Created by");
	CHECK_EQ(Kinds(doc), "HSRL");
	CHECK_EQ(doc.items[2].lines[0], "Created by");
	CHECK_EQ(doc.items[3].lines.size(), size_t(3));
	CHECK_EQ(doc.items[3].lines[2], "Pedro");
	// No authors: the heading and the version.
	CreditsDoc bare;
	CreditsPackAppend(bare, Source("Greek Mod", "4.2", "", true), "Version 4.2", "Created by");
	CHECK_EQ(Kinds(bare), "HS");
	// With a file the authors of mod.json are not added: the file says who made it.
	CreditsDoc withFile;
	CreditsPackAppend(withFile, Source("Greek Mod", "4.2", "Greek Mod\nBy the team", true, {"Ana"}), "Version 4.2", "Created by");
	CHECK_EQ(Kinds(withFile).find('R'), std::string::npos);
}

void OtherPackagesGetNothing()
{
	CreditsDoc doc;
	CHECK(!CreditsPackWanted(Source("Map pack", "1", "")));
	CHECK(!CreditsPackWanted(Source("Map pack", "1", "", false, {"Ana"})));
	CreditsPackAppend(doc, Source("Map pack", "1", "", false, {"Ana"}), "Version 1", "Created by");
	CHECK(doc.items.empty() && doc.index.empty());
	CHECK(CreditsPackWanted(Source("Greek", "1", "", true)));
	CHECK(CreditsPackWanted(Source("Maps", "1", "Thanks")));
	// The name comes cleaned; one that is only controls leaves nothing.
	CreditsPackAppend(doc, Source("\x01\x02", "1", "Thanks"), "Version 1", "Created by");
	CHECK(doc.items.empty());
}

void LongSectionsStayOneSection()
{
	std::string text = "Team\n\n";
	for (int i = 0; i < 1700; i++) text += "Name " + std::to_string(i) + "\n";
	CreditsDoc doc;
	for (int i = 0; i < 13; i++) CreditsPackAppend(doc, Source(("Pack " + std::to_string(i)).c_str(), "1", CreditsPackClean(text).c_str()), "Version 1", "Created by");
	// Thirteen long sections: still one index line each.
	CHECK_EQ(doc.index.size(), size_t(13));
}

// ---- Not part of what two players must share ----

void CreditsFilesAreNotGameFiles()
{
	for (const char *p : {"credits/english.txt", "credits/spanish.txt", "credits/pt-br.txt", "credits/a.txt"}) {
		CHECK(IsCreditsPath(p));
		CHECK(!IsGameplayPath(p));
		CHECK(!IsContentPath(p));
	}
	for (const char *p : {"credits.txt", "credits/", "credits/.txt", "credits/english", "credits/english.md", "credits/sub/english.txt", "data/credits/english.txt",
			 "rulesets/x/credits/english.txt", "currentlang/credits.txt", "local/spanish/credits.txt"}) {
		CHECK(!IsCreditsPath(p));
	}
}

void CreditsFilesDoNotMoveTheGameplayHash()
{
	// What ScanMod does with them: gameplay stays false, so the hash that rooms compare is the same with or without, or with a different text.
	std::vector<FingerprintFile> files = {{"data/const.ini", "11", true}, {"units/a.xml", "22", true}, {"sound/m.ogg", "33", false}};
	const Fingerprint without = ComputeFingerprint(files);
	files.push_back({"credits/english.txt", "44", IsGameplayPath("credits/english.txt")});
	files.push_back({"credits/spanish.txt", "55", IsGameplayPath("credits/spanish.txt")});
	const Fingerprint with = ComputeFingerprint(files);
	CHECK_EQ(with.gameplay, without.gameplay);
	CHECK(with.all != without.all);
	files.back().sha = "56";
	CHECK_EQ(ComputeFingerprint(files).gameplay, without.gameplay);
}

}

int main()
{
	PickFollowsTheLanguageThenEnglishThenTheFirst();
	CleanKeepsLinesAndDropsWhatIsNotText();
	FileTextGetsAHeadingAndItsVersion();
	SectionsComeInOrderWithARuleBetween();
	CivilizationsWithoutAFileGetTheirAuthors();
	OtherPackagesGetNothing();
	LongSectionsStayOneSection();
	CreditsFilesAreNotGameFiles();
	CreditsFilesDoNotMoveTheGameplayHash();
	return test::Summary("creditspack");
}
