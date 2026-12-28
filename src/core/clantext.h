// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

// The front page of a clan: lines of text with a little markup. "# " starts a title, "## " a smaller one, "- " an item, "1. " one with its
// number, "> " a quote and "= " what goes in the middle, before a title too ("= # "); "---" alone is a line across. "**bold**", "*italic*", "__underlined__", "~~struck out~~", "{gold:in a colour}",
// "[text](https://...)" and links as they are. A picture of the game is one character of its own (ClanPictureName). Nothing in it is ever
// run or loaded: a link only opens the browser, and asks first.

constexpr size_t kClanTextBytes = 2000;
constexpr int kClanTextLines = 60, kClanTextLinks = 10;

enum class ClanLine { Text, Title, Subtitle, Item, Number, Quote, Rule };

// The colours a text can have, by the name the markup calls each; the last is the clan's own, of its emblem.
enum class ClanHue { None, Gold, Red, Orange, Green, Blue, Purple, Clan };
constexpr int kClanHues = 8;
const char *ClanHueName(ClanHue hue);

// The pictures of the game a page can have, by their names in ui/gameart. Each is the character U+F000 plus its place here, so they are
// only ever added at the end.
constexpr int kClanPictureCount = 40;
const char *ClanPictureName(int picture);
std::string ClanPictureText(int picture);
// The picture at a place of the text, -1 for none. It takes three bytes.
int ClanPictureAt(const std::string &text, size_t at);

// A stretch of a line in one look. `from` is where it starts in the text as written.
struct ClanTextRun {
	size_t from = 0, size = 0;
	bool bold = false, italic = false, under = false, struck = false;
	// Part of the markup: only the editor shows it.
	bool mark = false;
	ClanHue hue = ClanHue::None;
	// A picture of the game (ClanPictureName), -1 for text.
	int picture = -1;
	// Where it leads, empty for nowhere.
	std::string link;
};
struct ClanTextLine {
	ClanLine kind = ClanLine::Text;
	// In the middle; and with nothing but pictures, which then are large.
	bool centred = false, pictures = false;
	size_t from = 0, to = 0;
	std::vector<ClanTextRun> runs;
};
std::vector<ClanTextLine> ParseClanText(const std::string &text);

// What a reader copies from one place of the text to another: without its markup, one line under the other.
std::string ClanTextCopied(const std::string &text, size_t from, size_t to);

enum class ClanTextFault { None, Long, Lines, Links, NotHttps };
// How much the mark of a numbered item takes at the start of a line ("12. "), 0 for none.
size_t ClanNumberSize(const std::string &text, size_t line);
// Whether the server takes it, by the same rules (clantext.ts).
ClanTextFault ClanTextCheck(const std::string &text);
// What can be typed or pasted into it: no controls, and none of the marks that turn a text around or hide in it. A tab is a space.
std::string ClanTextTyped(const std::string &typed);

// "discord.gg" of "https://discord.gg/lobos": what a link says of where it goes.
std::string ClanLinkHost(const std::string &link);
// The first link of the text to a Discord server; empty without one.
std::string ClanTextDiscord(const std::string &text);

// The buttons of the editor, on what is chosen from `from` to `to`, which stay on the same letters. Pressed again they take it back.
void ClanTextMark(std::string &text, int &from, int &to, const std::string &mark);
void ClanTextStart(std::string &text, int &from, int &to, const std::string &mark);
// The colour of what is chosen, over any it had; the same again takes it off.
void ClanTextColour(std::string &text, int &from, int &to, ClanHue hue);
// The lines of what is chosen go in the middle, or back; a line across goes under them.
void ClanTextCentre(std::string &text, int &from, int &to);
void ClanTextRule(std::string &text, int &from, int &to);
void ClanTextLink(std::string &text, int &from, int &to);
