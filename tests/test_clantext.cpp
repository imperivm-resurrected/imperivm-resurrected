// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <cstdio>
#include <string>

#include "core/clanemblem.h"
#include "core/clantext.h"

static int g_failed = 0;
#define CHECK(x) \
	do { \
		if (!(x)) { \
			printf("FAILED line %d: %s\n", __LINE__, #x); \
			g_failed++; \
		} \
	} while (0)

// The line as "look:text" pieces: b bold, i italic, u underlined, s struck out, m markup, > a link.
static std::string Say(const std::string &text, size_t line = 0)
{
	std::string out;
	const std::vector<ClanTextLine> lines = ParseClanText(text);
	if (line >= lines.size()) return "?";
	for (const ClanTextRun &r : lines[line].runs) {
		if (!out.empty()) out += "|";
		out += std::string(r.bold ? "b" : "") + (r.italic ? "i" : "") + (r.under ? "u" : "") + (r.struck ? "s" : "") + (r.mark ? "m" : "") + (r.link.empty() ? "" : ">") + ":" + text.substr(r.from, r.size);
	}
	return out;
}

static std::string Marked(std::string t, int from, int to, const char *mark)
{
	ClanTextMark(t, from, to, mark);
	return t.insert(static_cast<size_t>(to), "}").insert(static_cast<size_t>(from), "{");
}

static std::string Started(std::string t, int from, int to, const char *mark)
{
	ClanTextStart(t, from, to, mark);
	return t.insert(static_cast<size_t>(to), "}").insert(static_cast<size_t>(from), "{");
}

static void Parsing()
{
	CHECK(ParseClanText("").size() == 1);
	CHECK(ParseClanText("a\n\nb").size() == 3);
	CHECK(ParseClanText("# Title")[0].kind == ClanLine::Title);
	CHECK(ParseClanText("- one")[0].kind == ClanLine::Item);
	CHECK(ParseClanText("> said")[0].kind == ClanLine::Quote);
	CHECK(ParseClanText("#no")[0].kind == ClanLine::Text);
	CHECK(ParseClanText("a\n- one")[1].kind == ClanLine::Item);
	CHECK(Say("plain") == ":plain");
	CHECK(Say("a **b** c") == ":a |bm:**|b:b|bm:**|: c");
	CHECK(Say("a *b* c") == ":a |im:*|i:b|im:*|: c");
	CHECK(Say("**a *b* c**") == "bm:**|b:a |bim:*|bi:b|bim:*|b: c|bm:**");
	CHECK(Say("*a **b** c*") == "im:*|i:a |bim:**|bi:b|bim:**|i: c|im:*");
	CHECK(Say("2 * 3 * 4") == ":2 * 3 * 4");
	CHECK(Say("**open") == ":**open");
	CHECK(Say("****") == ":****");
	CHECK(Say("**a\nb**") == ":**a");
	CHECK(Say("[us](https://discord.gg/x)!") == "m:[|>:us|m:](https://discord.gg/x)|:!");
	CHECK(Say("[us](http://x.y)") == ":[us](http://x.y)");
	CHECK(Say("[](https://x.y)") == ":[](|m>:https://|>:x.y|:)");
	CHECK(Say("see https://x.y/a_(b), ok") == ":see |m>:https://|>:x.y/a_(b)|:, ok");
	CHECK(Say("(https://x.y)") == ":(|m>:https://|>:x.y|:)");
	CHECK(Say("**https://x.y**") == "bm:**|bm>:https://|b>:x.y|bm:**");
	CHECK(Say("https://") == ":https://");
	CHECK(Say("a __b__ c") == ":a |um:__|u:b|um:__|: c");
	CHECK(Say("~~a **b**~~") == "sm:~~|s:a |bsm:**|bs:b|bsm:**|sm:~~");
	CHECK(Say("a __ b __ c") == ":a __ b __ c");
	CHECK(Say("____") == ":____");
	CHECK(Say("__https://x.y/a__b c__") == "um:__|um>:https://|u>:x.y/a__b|u: c|um:__");
	CHECK(Say("__https://x.y__") == "um:__|um>:https://|u>:x.y|um:__");
	CHECK(Say("https://x.y/a__b__c") == "m>:https://|>:x.y/a__b__c");
	CHECK(ParseClanText("1. one")[0].kind == ClanLine::Number && Say("12. one") == "m:12. |:one");
	CHECK(ParseClanText("1.one")[0].kind == ClanLine::Text && ParseClanText("2026. one")[0].kind == ClanLine::Text);
	CHECK(ParseClanText("[a](https://x.y/(1))")[0].runs[1].link == "https://x.y/(1)");
	// Every byte of a line is in one run and only one, in order.
	for (const char *t : {"# a **b *c* d** [e](https://f.g) https://h.i.", "* * ** *** ****a* **b*", "[[a](https://b)](https://c)", "**a**b**c**", "1. __a ~~b__ c~~ __", "~~~~a~~ ___b___ __https://a.b__c__"}) {
		for (const ClanTextLine &l : ParseClanText(t)) {
			size_t at = l.from;
			for (const ClanTextRun &r : l.runs) {
				CHECK(r.from == at && r.size > 0);
				at = r.from + r.size;
			}
			CHECK(at == l.to);
		}
	}
}

static void Rules()
{
	CHECK(ClanTextCheck("") == ClanTextFault::None);
	CHECK(ClanTextCheck(std::string(2000, 'a')) == ClanTextFault::None);
	CHECK(ClanTextCheck(std::string(2000, 'a') + "\n \n") == ClanTextFault::None);
	CHECK(ClanTextCheck(std::string(2001, 'a')) == ClanTextFault::Long);
	std::string lines = "a", links;
	for (int i = 1; i < 60; i++) lines += "\na";
	CHECK(ClanTextCheck(lines) == ClanTextFault::None);
	CHECK(ClanTextCheck(lines + "\na") == ClanTextFault::Lines);
	for (int i = 0; i < 10; i++) links += "https://a.b ";
	CHECK(ClanTextCheck(links) == ClanTextFault::None);
	CHECK(ClanTextCheck(links + "HTTPS://a.b") == ClanTextFault::Links);
	CHECK(ClanTextCheck("[a](http://b.c)") == ClanTextFault::NotHttps);
	CHECK(ClanTextCheck("[a](https://b.c)") == ClanTextFault::None);
	CHECK(ClanTextTyped("a\tb\r\nc\x01\x7f") == "a b\nc");
	CHECK(ClanTextTyped("a\xE2\x80\xAE" "b\xEE\xA6\xA0\xF0\x9F\x90\xBA\xE2\x80\x8D\xC3\xB1\xC3") == "ab\xF0\x9F\x90\xBA\xE2\x80\x8D\xC3\xB1");
	CHECK(ClanLinkHost("https://www.Discord.gg/abc") == "discord.gg");
	CHECK(ClanLinkHost("https://discord.gg@evil.example/x") == "evil.example");
	CHECK(ClanLinkHost("http://a.b").empty());
	CHECK(ClanTextDiscord("a https://x.y\n[b](https://discord.gg/z)") == "https://discord.gg/z");
	CHECK(ClanTextDiscord("https://discord.com/invite/z.") == "https://discord.com/invite/z");
	CHECK(ClanTextDiscord("https://discord.com/blog").empty());
	const std::string t = "# Hi\n- **a** b\nhttps://x.y";
	CHECK(ClanTextCopied(t, 0, t.size()) == "Hi\r\n\xE2\x80\xA2 a b\r\nhttps://x.y");
	CHECK(ClanTextCopied(t, 9, 13) == "a ");
}

static void Editing()
{
	CHECK(Marked("a b c", 2, 3, "**") == "a **{b}** c");
	CHECK(Marked("a **b** c", 4, 5, "**") == "a {b} c");
	CHECK(Marked("a b c", 1, 4, "*") == "a *{b}* c");
	CHECK(Marked("**b**", 2, 3, "*") == "***{b}***");
	CHECK(Marked("***b***", 3, 4, "**") == "*{b}*");
	CHECK(Marked("***b***", 3, 4, "*") == "**{b}**");
	CHECK(Marked("ab", 1, 1, "**") == "a**{}**b");
	CHECK(Marked("a\nb", 0, 3, "**") == "**{a**\n**b}**");
	CHECK(Marked("a b c", 2, 3, "__") == "a __{b}__ c");
	CHECK(Marked("a __b__ c", 4, 5, "__") == "a {b} c");
	CHECK(Marked("**b**", 2, 3, "__") == "**__{b}__**");
	CHECK(Marked("**__b__**", 4, 5, "**") == "__{b}__");
	CHECK(Marked("__***b***__", 5, 6, "__") == "***{b}***");
	CHECK(Marked("~~__b__~~", 4, 5, "~~") == "__{b}__");
	CHECK(Marked("__b__", 2, 3, "*") == "__*{b}*__");
	CHECK(Started("a\nb\nc", 0, 5, "1. ") == "1. {a\n2. b\n3. c}");
	CHECK(Started("1. a\n2. b", 3, 9, "1. ") == "{a\nb}");
	CHECK(Started("- a", 2, 3, "1. ") == "1. {a}");
	CHECK(Started("12. a", 4, 5, "- ") == "- {a}");
	CHECK(ClanTextCopied("1. __a__\n2. b", 0, 13) == "1. a\r\n2. b");
	CHECK(Started("abc", 1, 2, "- ") == "- a{b}c");
	CHECK(Started("- abc", 3, 4, "- ") == "a{b}c");
	CHECK(Started("# abc", 3, 4, "- ") == "- a{b}c");
	CHECK(Started("a\nb\nc", 0, 3, "- ") == "- {a\n- b}\nc");
	CHECK(Started("- a\n- b\nc", 2, 7, "- ") == "{a\nb}\nc");
	CHECK(Started("", 0, 0, "> ") == "> {}");
	std::string t = "a b";
	int from = 2, to = 3;
	ClanTextLink(t, from, to);
	CHECK(t == "a [b](https://)" && from == 14 && to == 14);
	t = "https://x.y";
	from = 0, to = 11;
	ClanTextLink(t, from, to);
	CHECK(t == "[](https://x.y)" && from == 1);
	t.clear();
	from = to = 0;
	ClanTextLink(t, from, to);
	CHECK(t == "[](https://)" && from == 1);
}

static std::string Coloured(std::string t, int from, int to, ClanHue hue)
{
	ClanTextColour(t, from, to, hue);
	return t.substr(0, static_cast<size_t>(from)) + "<" + t.substr(static_cast<size_t>(from), static_cast<size_t>(to - from)) + ">" + t.substr(static_cast<size_t>(to));
}

static void Looks()
{
	CHECK(ParseClanText("## Sub")[0].kind == ClanLine::Subtitle);
	CHECK(ParseClanText("---")[0].kind == ClanLine::Rule);
	CHECK(ParseClanText("----\na")[0].kind == ClanLine::Rule);
	CHECK(ParseClanText("--")[0].kind == ClanLine::Text);
	CHECK(ParseClanText("--- a")[0].kind == ClanLine::Text);
	const ClanTextLine middle = ParseClanText("= # Hi")[0];
	CHECK(middle.centred && middle.kind == ClanLine::Title && middle.runs[0].mark && middle.runs[0].size == 4 && middle.runs[1].from == 4);
	CHECK(ParseClanText("= a")[0].centred && ParseClanText("= - a")[0].kind == ClanLine::Text);
	// Every byte of a line is in one run and only one, whatever it has.
	for (const std::string &t : {std::string("a {gold:b **c** d} e"), std::string("{red:a {blue:b} c}"), std::string("{gold:"), std::string("{gold:}"), std::string("{pink:a}"), std::string("{gold:a"),
			 std::string("= ## {clan:x}"), ClanPictureText(0) + " " + ClanPictureText(39), "a" + ClanPictureText(3) + "b", std::string("**{gold:a**}"), std::string("\xEF\x80\xBF")}) {
		const ClanTextLine l = ParseClanText(t)[0];
		size_t at = 0;
		for (const ClanTextRun &r : l.runs) {
			CHECK(r.from == at && r.size > 0);
			at += r.size;
		}
		CHECK(at == t.size());
	}
	const ClanTextLine two = ParseClanText("{red:a {blue:b} c}")[0];
	CHECK(two.runs.size() == 7 && two.runs[1].hue == ClanHue::Red && two.runs[3].hue == ClanHue::Blue && two.runs[5].hue == ClanHue::Red);
	CHECK(ParseClanText("{gold:a")[0].runs.size() == 1);

	const std::string cup = ClanPictureText(3);
	CHECK(ClanPictureAt(cup, 0) == 3 && ClanPictureAt(cup, 1) == -1 && ClanPictureAt("abc", 0) == -1);
	CHECK(ParseClanText(cup + cup)[0].pictures && ParseClanText("= " + cup)[0].pictures && !ParseClanText(cup + "a")[0].pictures && !ParseClanText("a")[0].pictures);
	CHECK(ClanTextTyped("a" + cup + "\xEF\xA3\xBF") == "a" + cup);
	CHECK(ClanTextCopied("a" + cup + "b", 0, 5) == "ab");

	CHECK(Coloured("a b c", 2, 3, ClanHue::Gold) == "a {gold:<b>} c");
	CHECK(Coloured("a {gold:b} c", 8, 9, ClanHue::Gold) == "a <b> c");
	CHECK(Coloured("a {gold:b} c", 8, 9, ClanHue::Red) == "a {red:<b>} c");
	CHECK(Coloured("a {gold:b} c", 0, 12, ClanHue::Red) == "{red:<a b c>}");
	CHECK(Coloured("# a\n- b", 0, 7, ClanHue::Blue) == "# {blue:<a}\n- {blue:b>}");
	CHECK(Coloured("ab", 1, 1, ClanHue::Clan) == "a{clan:<>}b");

	CHECK(Started("## a", 3, 4, "# ") == "# {a}");
	CHECK(Started("= a", 2, 3, "# ") == "= # {a}");
	CHECK(Started("= # a", 4, 5, "# ") == "= {a}");
	CHECK(Started("= # a", 4, 5, "- ") == "- {a}");
	std::string t = "- a\n# b";
	int from = 2, to = 7;
	ClanTextCentre(t, from, to);
	CHECK(t == "= a\n= # b" && from == 2 && to == 9);
	ClanTextCentre(t, from, to);
	CHECK(t == "a\n# b");
	t = "a\nb", from = to = 1;
	ClanTextRule(t, from, to);
	CHECK(t == "a\n---\nb" && from == 6);
	t.clear(), from = to = 0;
	ClanTextRule(t, from, to);
	CHECK(t == "---\n" && from == 4);
}

static void Hex()
{
	uint32_t rgb = 0;
	CHECK(ClanHexTyped("#d9a03a") == "D9A03A" && ClanHexTyped("12345678") == "123456" && ClanHexTyped("xyz").empty());
	CHECK(ClanHexColour("D9A03A", rgb) && rgb == 0xd9a03a);
	CHECK(ClanHexColour("F0A", rgb) && rgb == 0xff00aa);
	CHECK(!ClanHexColour("D9A0", rgb) && !ClanHexColour("", rgb));
	CHECK(ClanHexText(0x0a0b0c) == "0A0B0C");
}

int main()
{
	Parsing();
	Rules();
	Editing();
	Looks();
	Hex();
	printf(g_failed ? "%d FAILED\n" : "OK\n", g_failed);
	return g_failed ? 1 : 0;
}
