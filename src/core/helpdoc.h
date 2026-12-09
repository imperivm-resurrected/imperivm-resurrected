// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <map>
#include <string>
#include <vector>

// The game's help (currentlang/help.xml): <help> holds nested <topic id> elements, and each topic its <entry> elements with the
// attributes font="large", hcenter, vcenter, image, link and vspacing. Texts are UTF-8, with their lines trimmed.
struct HelpEntry {
	std::string text, image, link;
	bool large = false, hcenter = false, vcenter = false;
	int vspacing = -1;
	// The topic the link leads to, or -1: no link, a web address (web) or a topic that does not exist.
	int target = -1;
	bool web = false;
};

struct HelpTopic {
	std::string id;
	int parent = -1;
	std::vector<int> children;
	std::vector<HelpEntry> entries;
};

struct HelpDoc {
	std::vector<HelpTopic> topics;
	// The topics directly under <help>; the first is where the game starts.
	std::vector<int> roots;
	// Set by HelpLoad when a package brought help: the topics before gameTopics are the game's own, and the entries of the home topic from
	// packEntries on are the packages'. Both -1 otherwise.
	int gameTopics = -1, packEntries = -1;
};

// A help.xml over this is not read: the screen then shows its empty state.
constexpr size_t kHelpMaxBytes = 4 * 1024 * 1024;
HelpDoc ParseHelpXml(const std::string &xml);

// A package's help.xml (its Local\<language>\ one): the name that titles its group, the file as read (empty when it has none) and its About page (helpabout.h; empty
// for none): the first entry is the page's heading, whose text also labels the row that leads to it.
struct HelpText {
	std::string name, text;
	std::vector<HelpEntry> about;
};
// At most this much of packages' help.xml is read in all, and a file has at most this many topics: the rest is skipped.
constexpr size_t kHelpMaxPackBytes = 16 * 1024 * 1024, kHelpMaxTopics = 20000;
// The game's help with each package's added after it, in the order given. A package's help is grafted as a subtree under the game's home: its home
// topic becomes a page titled with the package's name, and its links are rows of one more group of the home page. Its topics are never merged into
// the game's, so the same id or path in two files cannot collide: each file's links are resolved inside the file first, then (a link it could
// not resolve) in the sources before it. A link by path from elsewhere (a tip, a class) goes to the first source that has the topic, the game's first. A file that is too big, has no topic or too many is
// skipped. Without game help (gameText empty or unreadable, as in English) the packages hang from an empty home.
// A package's group is its About page (when it has one) and then its help.xml, in the one page of its name. A help.xml whose bytes are the same as an earlier source's (the base,
// or another package's) is not added again: the package keeps its About page and the log line says where the text is.
// Never fails; notes gets one English line for each thing left out or kept apart.
HelpDoc HelpLoad(const std::string &gameText, const std::vector<HelpText> &packs, std::vector<std::string> &notes);
// The help every group hangs from: the game's own help.xml, or (a language the game has none for) the engine's. source names it in the log ("the game"); note, when not empty, is
// one line put at the top of its home page.
struct HelpBase {
	std::string text;
	std::string source = "the game";
	std::string note;
};
HelpDoc HelpLoad(const HelpBase &base, const std::vector<HelpText> &packs, std::vector<std::string> &notes);
// As the game resolves a link: a path of ids among the children of the topic, or from the top with a leading '/'. A link the game
// would not find still leads to the only topic with that id, if there is one.
int HelpResolve(const HelpDoc &doc, int from, const std::string &link);

// A listing is a topic of headings, each followed by links with pictures: the units and the structures, one section per
// civilization. Entries [first, end) belong to the section, its heading at first.
struct HelpSection {
	std::string heading;
	int first = 0, end = 0;
};

struct HelpNavItem {
	std::string label;
	int topic = -1;
	// One row per section when the topic is a listing.
	std::vector<std::string> sections;
};

struct HelpNavGroup {
	std::string label;
	std::vector<HelpNavItem> items;
};

struct HelpIndex {
	int home = -1;
	// The side bar: the headings of the first topic and the links under each one.
	std::vector<HelpNavGroup> groups;
	// One per topic. The home's is empty: the screen names it.
	std::vector<std::string> titles;
	// One per topic, empty for a topic that is not a listing.
	std::vector<std::vector<HelpSection>> sections;
	// The listing and section whose links lead to each topic, or -1.
	std::vector<int> listing, section;
	// Per topic, its paragraphs (not its links) and their folded copies, for the search.
	std::vector<std::vector<std::string>> paragraphs, folded;
	std::vector<std::string> foldedTitles;
	// The page of keys and controls ("Espacio - Muestra el mapa" lines), or -1.
	int keys = -1;
	// How many groups of the side bar are the game's own; the packages' follow. -1 when no package brought help.
	int gameGroups = -1;
};

HelpIndex BuildHelpIndex(const HelpDoc &doc);
// The Tips page is not a topic of the file: its place has this topic and, as section, the index of the tip shown.
constexpr int kHelpTipsTopic = -3;
// A row with that topic at the end of the last group of the game's own (a group of its own at the end when it gave none, as when it is unreadable).
void HelpAddTipsNav(HelpIndex &index, const std::string &label);
// "Espacio - Muestra el mapa": the key and what it does.
bool HelpSplitKey(const std::string &text, std::string &key, std::string &what);
// Most of the plain one-line entries of the topic are keys.
bool HelpIsKeyTopic(const HelpDoc &doc, int topic);

// A page of the screen: a topic, a section of a listing, or the results of a search when query is not empty.
struct HelpPlace {
	int topic = -1, section = -1;
	std::string query;
	bool operator==(const HelpPlace &o) const { return topic == o.topic && section == o.section && query == o.query; }
	bool operator!=(const HelpPlace &o) const { return !(*this == o); }
};

struct HelpHistory {
	std::vector<HelpPlace> places;
	int at = -1;
	// Drops the places ahead, as a browser does. Going to the current place does nothing.
	void Go(const HelpPlace &place);
	void Replace(const HelpPlace &place);
	bool CanBack() const { return at > 0; }
	bool CanForward() const { return at >= 0 && at + 1 < static_cast<int>(places.size()); }
	bool Back();
	bool Forward();
	const HelpPlace *Current() const { return at >= 0 && at < static_cast<int>(places.size()) ? &places[at] : nullptr; }
};

struct HelpCrumb {
	std::string label;
	HelpPlace place;
};
// From the home to the place; the home's label is empty.
std::vector<HelpCrumb> HelpCrumbs(const HelpDoc &doc, const HelpIndex &index, const HelpPlace &place);

// The row of the side bar that stands for the place, or group -1.
struct HelpNavSpot {
	int group = -1, item = -1, section = -1;
};
HelpNavSpot HelpNavFor(const HelpDoc &doc, const HelpIndex &index, const HelpPlace &place);

// Lower case without accents, for comparing what the player types: "Élite" and "elite" fold alike.
std::string HelpFold(const std::string &utf8);

struct HelpHit {
	int topic = -1, section = -1;
	int score = 0;
	std::string snippet;
	// For a hit that is not a whole page (a row of the keys): what to show instead of the page's title and path.
	std::string title, context;
};
// Every word must appear in the title or the text of the topic; titles weigh more. Ordered by score, then as in the file.
std::vector<HelpHit> HelpSearch(const HelpDoc &doc, const HelpIndex &index, const std::string &query, size_t limit = 60);

// Lines a page shows that are not in the file (the player's keys): every word of the query must be in its text.
struct HelpRow {
	std::string title, context, text;
};
std::vector<HelpHit> HelpSearchRows(const std::vector<HelpRow> &rows, int topic, const std::string &query);
// The hits of both, by score, then pages before rows.
std::vector<HelpHit> HelpMergeHits(std::vector<HelpHit> pages, const std::vector<HelpHit> &rows, size_t limit = 60);

// data/CounterUnits.xml, the table the computer players recruit from: for each enemy class, the classes that answer it and how much.
struct HelpCounter {
	std::string cls;
	int coeff = 0;
};
struct HelpCounters {
	// Lower-case class -> the classes that counter it, as written.
	std::map<std::string, std::vector<HelpCounter>> of;
};
HelpCounters ParseCounterUnits(const std::string &xml);

struct HelpMatchups {
	// The classes it counters and the ones that counter it, the strongest first.
	std::vector<HelpCounter> strong, weak;
};
HelpMatchups HelpMatchupsFor(const HelpCounters &counters, const std::string &cls);

// What the game loaded for the class of a unit page; -1 when it does not have it.
struct HelpUnitStats {
	std::string classId;
	int health = -1, stamina = -1, damage = -1, damageType = -1, armorSlash = -1, armorPierce = -1, speed = -1, sight = -1, range = -1;
	int costGold = -1, costFood = -1, costPop = -1, trainMs = -1;
	// The topics of the buildings that recruit it.
	std::vector<int> recruitedAt;
};

enum HelpDamageType { kHelpDamageSlash = 0, kHelpDamagePierce = 1, kHelpDamageSiege = 2 };
// Missiles and siege: the range is worth showing.
bool HelpUnitIsRanged(const HelpUnitStats &s);

// The game's tips (currentlang/tips.xml): <tips> holds <tip link="/contents/shortcuts"><text>...</text></tip> elements. The text is UTF-8 (or the
// Windows code page of an old file), wrapped by hand in the file, and the real files do not always close <tips>. `link` names a help topic.
struct Tip {
	std::string text, link;
	// The mod that brought it; empty for the game's own.
	std::string source;
};

constexpr size_t kTipsMaxBytes = 512 * 1024, kTipsMax = 1000, kTipsMaxTextBytes = 2000;
// Never fails: what cannot be read is skipped. A file over kTipsMaxBytes gives none; at most kTipsMax tips of at most kTipsMaxTextBytes each, with
// their whitespace folded into single spaces.
std::vector<Tip> ParseTipsXml(const std::string &xml, const std::string &source);
// The lists in the order given, as one: a tip whose words an earlier one already has (the mods copy each other's file) is left out.
std::vector<Tip> MergeTips(const std::vector<std::vector<Tip>> &lists);
// The tip `step` places from `index`, going round the list; 0 when there are none.
int TipsStep(int count, int index, int step);
