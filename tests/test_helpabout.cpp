// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/helpdoc.h"
#include "core/json.h"
#include "game/helpabout.h"
#include "i18n/tr.h"
#include "mods/localtext.h"

namespace {

std::string g_language = "english";
const std::string &TestLanguage() { return g_language; }

// The text of the page, one entry per line.
std::string Lines(const std::vector<HelpEntry> &page)
{
	std::string out;
	for (const HelpEntry &e : page) out += e.text + "\n";
	return out;
}

bool Has(const std::vector<HelpEntry> &page, const std::string &text)
{
	for (const HelpEntry &e : page) {
		if (e.text == text) return true;
	}
	return false;
}

ModInfo Full()
{
	ModInfo m;
	m.folder = "greek";
	m.name = "Greek Mod";
	m.version = "4.2";
	m.description = "A big mod.\n\nWith two paragraphs.";
	m.license = "CC BY-NC";
	m.authors = {"Ana", "Luis"};
	m.sourceUrl = "https://example.com/greek";
	m.category = "Gameplay";
	ModTheme t;
	t.id = "gold";
	t.name = "Gold";
	m.themes.push_back(t);
	m.requires.push_back({"base-pack", "1.0"});
	m.incompatible = {"other-pack"};
	return m;
}

void Languages()
{
	const ModInfo m = Full();
	const std::vector<std::string> civs = {"Athens", "Sparta"};
	g_language = "english";
	const std::vector<HelpEntry> en = HelpAboutEntries(m, civs);
	CHECK_EQ(en[0].text, std::string("About"));
	CHECK(en[0].large);
	CHECK_EQ(en[1].text, std::string("A big mod.\n\nWith two paragraphs."));
	CHECK(Has(en, "Version: 4.2"));
	CHECK(Has(en, "Authors: Ana, Luis"));
	CHECK(Has(en, "License: CC BY-NC"));
	CHECK(Has(en, "Website: https://example.com/greek"));
	CHECK(Has(en, "Category: Gameplay"));
	CHECK(Has(en, "Civilizations (2): Athens, Sparta"));
	CHECK(Has(en, "Themes: Gold"));
	CHECK(Has(en, "Needs: base-pack 1.0"));
	CHECK(Has(en, "Does not go with: other-pack"));
	// The website is a link only for an address.
	bool web = false;
	for (const HelpEntry &e : en) web = web || (e.web && e.link == "https://example.com/greek");
	CHECK(web);

	// The same facts in Spanish and Italian: the labels are the engine's, the values the package's.
	g_language = "spanish";
	const std::vector<HelpEntry> es = HelpAboutEntries(m, civs);
	CHECK_EQ(es[0].text, std::string("Acerca de"));
	CHECK(Has(es, "Versión: 4.2"));
	CHECK(Has(es, "Autores: Ana, Luis"));
	CHECK(Has(es, "Licencia: CC BY-NC"));
	CHECK(Has(es, "Sitio web: https://example.com/greek"));
	CHECK(Has(es, "Civilizaciones (2): Athens, Sparta"));
	CHECK(Has(es, "Necesita: base-pack 1.0"));
	g_language = "italian";
	const std::vector<HelpEntry> it = HelpAboutEntries(m, civs);
	CHECK_EQ(it[0].text, std::string("Informazioni"));
	CHECK(Has(it, "Versione: 4.2"));
	CHECK(Has(it, "Autori: Ana, Luis"));
	CHECK(Has(it, "Licenza: CC BY-NC"));
	CHECK(Has(it, "Civiltà (2): Athens, Sparta"));
	CHECK(Has(it, "Richiede: base-pack 1.0"));
	// Another language the engine has no translation for (French) reads English labels.
	g_language = "french";
	CHECK(Has(HelpAboutEntries(m, civs), "Version: 4.2"));

	// One author: the singular.
	g_language = "english";
	ModInfo one = m;
	one.authors = {"Ana"};
	CHECK(Has(HelpAboutEntries(one, {}), "Author: Ana"));
}

void Sparse()
{
	g_language = "english";
	// Only a name: the page says so, instead of being empty.
	ModInfo bare;
	bare.folder = "bare";
	bare.name = "Bare";
	const std::vector<HelpEntry> page = HelpAboutEntries(bare, {});
	CHECK_EQ(static_cast<int>(page.size()), 2);
	CHECK_EQ(page[1].text, std::string("This package gives no more details about itself."));
	// What it has is shown, and nothing else.
	bare.version = "1";
	CHECK_EQ(Lines(HelpAboutEntries(bare, {})), std::string("About\nVersion: 1\n"));
	// An address that is not one is text, never a link.
	bare.sourceUrl = "javascript:alert(1)";
	for (const HelpEntry &e : HelpAboutEntries(bare, {})) CHECK(!e.web && e.link.empty());
	bare.sourceUrl = "https://exa mple.com";
	for (const HelpEntry &e : HelpAboutEntries(bare, {})) CHECK(!e.web);
	bare.sourceUrl = "file:///C:/Windows";
	for (const HelpEntry &e : HelpAboutEntries(bare, {})) CHECK(!e.web);
}

// The rule of the Content screen for a name or a description: the active language, then English, then any text.
void Localized()
{
	Json j;
	CHECK(Json::Parse("{\"description\": {\"spanish\": \"Hola\", \"English\": \"Hello\", \"italian\": \"Ciao\"}, \"name\": \"Plain\", "
		"\"only\": {\"spanish\": \"Solo\"}, \"junk\": {\"english\": \"\", \"french\": 3, \"spanish\": \"Algo\"}, \"number\": 7}", j));
	CHECK_EQ(ModsLocalizedTextIn(j, "description", "-", "spanish"), std::string("Hola"));
	CHECK_EQ(ModsLocalizedTextIn(j, "description", "-", "italian"), std::string("Ciao"));
	// Without its own text a language reads English (the key's case does not matter), and a text that is not an object is the same in all.
	CHECK_EQ(ModsLocalizedTextIn(j, "description", "-", "french"), std::string("Hello"));
	CHECK_EQ(ModsLocalizedTextIn(j, "name", "-", "italian"), std::string("Plain"));
	// No English either: the first text there is. Empty or odd values are passed over.
	CHECK_EQ(ModsLocalizedTextIn(j, "only", "-", "english"), std::string("Solo"));
	CHECK_EQ(ModsLocalizedTextIn(j, "junk", "-", "english"), std::string("Algo"));
	CHECK_EQ(ModsLocalizedTextIn(j, "number", "-", "english"), std::string("-"));
	CHECK_EQ(ModsLocalizedTextIn(j, "missing", "-", "english"), std::string("-"));

	// From the manifest to the page of the help, in each language, and then into the help as one group.
	for (const char *language : {"spanish", "italian", "english", "french"}) {
		g_language = language;
		ModInfo m;
		m.folder = "pack";
		m.name = ModsLocalizedTextIn(j, "name", "pack", language);
		m.description = ModsLocalizedTextIn(j, "description", "", language);
		const std::vector<HelpEntry> page = HelpAboutEntries(m, {});
		CHECK_EQ(page[1].text, m.description);
		std::vector<std::string> notes;
		const HelpDoc doc = HelpLoad("", {{m.name, "", page}}, notes);
		const HelpIndex x = BuildHelpIndex(doc);
		CHECK_EQ(static_cast<int>(x.groups.size()), 1);
		CHECK_EQ(x.groups[0].label, std::string("Plain"));
		CHECK_EQ(static_cast<int>(HelpSearch(doc, x, m.description).size()), 1);
	}
	g_language = "english";
}

void Hostile()
{
	g_language = "english";
	// Odd characters: controls, a bad UTF-8 byte, a text turned around, a line separator.
	CHECK_EQ(HelpAboutClean(std::string("a\x01" "b\x7F" "c\r\nd\t e"), 100, false), std::string("a b c d e"));
	CHECK_EQ(HelpAboutClean(std::string("ok\xFF" "end\xC3"), 100, false), std::string("okend"));
	CHECK_EQ(HelpAboutClean("a\xE2\x80\xAE" "b", 100, false), std::string("ab"));
	CHECK_EQ(HelpAboutClean("a\xE2\x80\xA8" "b", 100, false), std::string("a b"));
	CHECK_EQ(HelpAboutClean(std::string("\xED\xA0\x80x"), 100, false), std::string("x"));
	CHECK_EQ(HelpAboutClean("  \n\n  ", 100, true), std::string());
	// Paragraphs stay, but never more than one blank line.
	CHECK_EQ(HelpAboutClean("one\n\n\n\n\ntwo\nthree", 100, true), std::string("one\n\ntwo\nthree"));
	// Markup is only text: the page is built as entries, not parsed.
	CHECK_EQ(HelpAboutClean("<entry link=\"x\">&amp;</entry>", 100, false), std::string("<entry link=\"x\">&amp;</entry>"));
	// A cut never splits a character, and says it cut.
	const std::string accents(100, 'x');
	CHECK_EQ(HelpAboutClean(accents, 10, false), std::string("xxxxxxx..."));
	const std::string multi = "\xC3\xA1\xC3\xA1\xC3\xA1\xC3\xA1\xC3\xA1\xC3\xA1";
	CHECK_EQ(HelpAboutClean(multi, 9, false), std::string("\xC3\xA1\xC3\xA1\xC3\xA1..."));
	CHECK_EQ(HelpAboutClean(multi, 8, false), std::string("\xC3\xA1\xC3\xA1..."));
	CHECK(HelpAboutClean(multi, 0, false).size() <= 3);

	// Every field of the page is capped, and a huge list is counted instead of listed.
	ModInfo m;
	m.folder = "evil";
	m.description = std::string(100000, 'd');
	m.version = std::string(5000, 'v');
	m.license = std::string(5000, 'l');
	m.sourceUrl = "https://example.com/" + std::string(5000, 'u');
	for (int i = 0; i < 500; i++) m.authors.push_back("Author " + std::to_string(i) + std::string(500, 'a'));
	for (int i = 0; i < 500; i++) m.incompatible.push_back("pack-" + std::to_string(i));
	std::vector<std::string> civs;
	for (int i = 0; i < 500; i++) civs.push_back("Civ " + std::to_string(i));
	const std::vector<HelpEntry> page = HelpAboutEntries(m, civs);
	size_t total = 0;
	for (const HelpEntry &e : page) {
		total += e.text.size();
		CHECK(!e.web);
		CHECK(e.text.size() <= kAboutMaxDescription + 3);
	}
	CHECK(total < 8000);
	bool counted = false;
	for (const HelpEntry &e : page) counted = counted || (e.text.find("Civilizations (500): Civ 0") == 0 && e.text.find(", +") != std::string::npos);
	CHECK(counted);

	// Fields that are only blanks or junk count as missing.
	ModInfo blank;
	blank.folder = "blank";
	blank.name = " \t ";
	blank.version = "\x01\x02";
	blank.authors = {"", "  ", "\x01"};
	blank.description = "\n\n";
	CHECK_EQ(static_cast<int>(HelpAboutEntries(blank, {"", " "}).size()), 2);
}

}

int main()
{
	TrSetLanguageSource(&TestLanguage);
	Languages();
	Sparse();
	Localized();
	Hostile();
	return test::Summary("helpabout");
}
