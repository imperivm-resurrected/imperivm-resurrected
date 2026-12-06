// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/helpdoc.h"

namespace {

// The shape of the game's files: a mod's English one (tabs, lines wrapped by hand, comments), and the game's Spanish one (a byte order mark, no
// closing </tips>, as the originals are).
const char *const kEnglish =
	"<tips>\r\n"
	"\t<!-- SHORTCUTS -->\r\n"
	"\t<tip link=\"/contents/shortcuts\">\r\n"
	"\t\t<text>\r\n"
	"\t\t\tYou can use 'CTRL'+'1'\r\n"
	"\t\t\tto associate a number.\r\n"
	"\t\t</text>\r\n"
	"\t</tip>\r\n"
	"\t<tip link=\"/contents/items\"><text>Rock &amp; roll &lt;3</text></tip>\r\n"
	"</tips>\r\n";
const char *const kSpanish =
	"\xEF\xBB\xBF<tips>\r\n"
	"    <tip link=\"/contents/shortcuts\"> <text>Pulsa Mayús.</text></tip>\r\n"
	"\r\n"
	"    <tip link=\"/contents/items\"> <text>Los objetos se recogen.</text></tip>";

std::vector<std::string> Texts(const std::vector<Tip> &tips)
{
	std::vector<std::string> out;
	for (const Tip &t : tips) out.push_back(t.text);
	return out;
}

void TestParse()
{
	const std::vector<Tip> tips = ParseTipsXml(kEnglish, "Caesar");
	CHECK_EQ(Texts(tips), (std::vector<std::string>{"You can use 'CTRL'+'1' to associate a number.", "Rock & roll <3"}));
	CHECK_EQ(tips[0].link, std::string("/contents/shortcuts"));
	CHECK_EQ(tips[0].source, std::string("Caesar"));
}

void TestUnclosedAndBom()
{
	const std::vector<Tip> tips = ParseTipsXml(kSpanish, std::string());
	CHECK_EQ(Texts(tips), (std::vector<std::string>{"Pulsa Mayús.", "Los objetos se recogen."}));
	CHECK_EQ(tips[1].source, std::string());
	// A tip never closed ends where the next begins, and the last ends with the file.
	CHECK_EQ(Texts(ParseTipsXml("<tips><tip><text>one<tip><text>two", "")), (std::vector<std::string>{"one", "two"}));
}

void TestCodePage()
{
	// Windows-1252 "Pulsa Mayús": not UTF-8, read as the Windows code page.
	CHECK_EQ(Texts(ParseTipsXml("<tips><tip><text>Pulsa May\xFAs</text></tip></tips>", "")), (std::vector<std::string>{"Pulsa Mayús"}));
}

void TestBadFiles()
{
	CHECK(ParseTipsXml("", "").empty());
	CHECK(ParseTipsXml("not xml at all <<< &", "").empty());
	CHECK(ParseTipsXml("<tips></tips>", "").empty());
	CHECK(ParseTipsXml("<tips><tip link=\"x\"><text>   \r\n </text></tip></tips>", "").empty());
	// The good ones around a broken one stay.
	CHECK_EQ(Texts(ParseTipsXml("<tips><tip><text>a</text></tip><tip><text></text></tip><tip><text>b</text></tip>", "")), (std::vector<std::string>{"a", "b"}));
	// Text outside a tip is not one.
	CHECK(ParseTipsXml("<tips><text>stray</text></tips>", "").empty());
}

void TestCaps()
{
	CHECK(ParseTipsXml(std::string(kTipsMaxBytes + 1, ' ') + kEnglish, "").empty());
	const std::string longText(kTipsMaxTextBytes + 1, 'x');
	CHECK_EQ(Texts(ParseTipsXml("<tips><tip><text>" + longText + "</text></tip><tip><text>ok</text></tip></tips>", "")), (std::vector<std::string>{"ok"}));
	std::string many = "<tips>";
	for (size_t i = 0; i < kTipsMax + 50; i++) many += "<tip><text>t" + std::to_string(i) + "</text></tip>";
	CHECK_EQ(ParseTipsXml(many, "").size(), kTipsMax);
}

void TestMerge()
{
	// The game's first, then each mod in the order given; a tip two files share stays once, with the first source.
	const std::vector<Tip> game = ParseTipsXml("<tips><tip><text>A</text></tip><tip><text>B</text></tip></tips>", "");
	const std::vector<Tip> modOne = ParseTipsXml("<tips><tip><text>b</text></tip><tip><text>C</text></tip></tips>", "One");
	const std::vector<Tip> modTwo = ParseTipsXml("<tips><tip><text>C</text></tip><tip><text>D</text></tip></tips>", "Two");
	const std::vector<Tip> all = MergeTips({game, modOne, modTwo});
	CHECK_EQ(Texts(all), (std::vector<std::string>{"A", "B", "C", "D"}));
	CHECK_EQ(all[1].source, std::string());
	CHECK_EQ(all[2].source, std::string("One"));
	CHECK_EQ(all[3].source, std::string("Two"));
	CHECK(MergeTips({}).empty());
	CHECK(MergeTips({std::vector<Tip>()}).empty());
}

void TestStep()
{
	CHECK_EQ(TipsStep(0, 0, 1), 0);
	CHECK_EQ(TipsStep(3, 0, 1), 1);
	CHECK_EQ(TipsStep(3, 2, 1), 0);
	CHECK_EQ(TipsStep(3, 0, -1), 2);
	CHECK_EQ(TipsStep(1, 0, 1), 0);
	// An index left over from a longer list.
	CHECK_EQ(TipsStep(3, 9, 1), 0);
	CHECK_EQ(TipsStep(3, -4, 1), 1);
}

}

int main()
{
	TestParse();
	TestUnclosedAndBom();
	TestCodePage();
	TestBadFiles();
	TestCaps();
	TestMerge();
	TestStep();
	return test::Summary("tipsdoc");
}
