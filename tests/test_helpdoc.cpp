// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/helpdoc.h"

namespace {

// The shape of the game's help, in a few topics.
const char *const kSample =
	"\xEF\xBB\xBF<help language=\"english\" vspacing=\"10\">\r\n"
	"\t<topic id=\"contents\" vcenter=\"1\">\r\n"
	"\t\t<entry hcenter=\"1\" font=\"large\">Basics</entry>\r\n"
	"\t\t<entry link=\"fog\">Fog of war</entry>\r\n"
	"\t\t<entry link=\"stats\">Unit stats</entry>\r\n"
	"\t\t<entry/>\r\n"
	"\t\t<entry hcenter=\"1\" font=\"large\">Lists</entry>\r\n"
	"\t\t<entry link=\"units\"> Units </entry>\r\n"
	"\t\t<entry link=\"items\">Items &amp; amulets</entry>\r\n"
	"\t\t<entry hcenter=\"1\" font=\"large\">Other</entry>\r\n"
	"\t\t<entry link=\"http://example.com\">Web site</entry>\r\n"
	"\t\t<topic id=\"fog\">\r\n"
	"\t\t\t<entry hcenter=\"1\" font=\"large\">Fog of war</entry>\r\n"
	"\t\t\t<entry>\r\n"
	"Parts of the map stay dark until your units explore them.\r\n"
	"\r\n"
	"\r\n"
	"Explored land keeps a light mist over enemy units.\r\n"
	"\t\t\t</entry>\r\n"
	"\t\t</topic>\r\n"
	"\t\t<topic id=\"stats\">\r\n"
	"\t\t\t<entry font=\"large\">Unit stats</entry>\r\n"
	"\t\t\t<entry link=\"health\">Health</entry>\r\n"
	"\t\t\t<topic id=\"health\"><entry font=\"large\">Health</entry><entry>How much damage the unit takes.</entry></topic>\r\n"
	"\t\t</topic>\r\n"
	"\t\t<!--<topic id=\"bless\"><entry>Gone</entry></topic>-->\r\n"
	"\t\t<topic id=\"units\">\r\n"
	"\t\t\t<entry hcenter=\"1\" font=\"large\">Republican Rome</entry>\r\n"
	"\t\t\t<entry vcenter=\"1\" image=\"UI/icons/RHastatus.bmp\" link=\"RHastatus\"> Hastatus </entry>\r\n"
	"\t\t\t<entry vcenter=\"1\" image=\"UI/icons/RArcher.bmp\" link=\"RArcher\"> Archer </entry>\r\n"
	"\t\t\t<entry hcenter=\"1\" font=\"large\">Gaul</entry>\r\n"
	"\t\t\t<entry vcenter=\"1\" image=\"UI/icons/GSwordsman.bmp\" link=\"GSwordsman\"> Swordsman </entry>\r\n"
	"\t\t\t<entry vcenter=\"1\" image=\"UI/icons/RArcher.bmp\" link=\"GArcher\"> Archer </entry>\r\n"
	"\t\t\t<topic id=\"RHastatus\">\r\n"
	"\t\t\t\t<entry hcenter=\"1\" font=\"large\">Hastatus</entry>\r\n"
	"\t\t\t\t<entry image=\"UI/icons/RHastatus.bmp\">The backbone of the Roman legion.</entry>\r\n"
	"\t\t\t\t<entry link=\"/contents/health\">Élite health</entry>\r\n"
	"\t\t\t\t<entry link=\"/contents/stats/health\">Health</entry>\r\n"
	"\t\t\t</topic>\r\n"
	"\t\t\t<topic id=\"RArcher\"><entry font=\"large\">Archer</entry><entry>Shoots arrows at the enemy.</entry></topic>\r\n"
	"\t\t\t<topic id=\"GSwordsman\"><entry font=\"large\">Swordsman</entry><entry>A Gaulish warrior with a sword.</entry></topic>\r\n"
	"\t\t\t<topic id=\"GArcher\"><entry font=\"large\">Archer</entry><entry>Gaulish archer.</entry></topic>\r\n"
	"\t\t</topic>\r\n"
	"\t\t<topic id=\"items\">\r\n"
	"\t\t\t<entry font=\"large\">Items &amp; amulets</entry>\r\n"
	"\t\t\t<entry link=\"Amulet of Triumph\" image=\"UI/icons/items/a.bmp\">\r\nAmulet of triumph\r\nGives back 100 health.\r\n</entry>\r\n"
	"\t\t</topic>\r\n"
	"\t</topic>\r\n"
	"</help>\r\n";

int Find(const HelpDoc &doc, const char *id)
{
	for (size_t i = 0; i < doc.topics.size(); i++) {
		if (doc.topics[i].id == id) return static_cast<int>(i);
	}
	return -1;
}

void Parsing()
{
	const HelpDoc doc = ParseHelpXml(kSample);
	CHECK_EQ(static_cast<int>(doc.roots.size()), 1);
	CHECK_EQ(Find(doc, "bless"), -1);
	const int contents = Find(doc, "contents"), fog = Find(doc, "fog"), units = Find(doc, "units");
	CHECK_EQ(contents, 0);
	CHECK_EQ(doc.topics[fog].parent, contents);
	CHECK_EQ(static_cast<int>(doc.topics[contents].entries.size()), 9);
	CHECK(doc.topics[contents].entries[0].large);
	CHECK(doc.topics[contents].entries[0].hcenter);
	CHECK_EQ(doc.topics[contents].entries[3].text, std::string());
	CHECK_EQ(doc.topics[contents].entries[6].text, std::string("Items & amulets"));
	CHECK(doc.topics[contents].entries[8].web);
	CHECK_EQ(doc.topics[contents].entries[8].target, -1);
	CHECK_EQ(doc.topics[fog].entries[1].text, std::string("Parts of the map stay dark until your units explore them.\n\nExplored land keeps a light mist over enemy units."));
	CHECK_EQ(doc.topics[units].entries[1].text, std::string("Hastatus"));
	CHECK_EQ(doc.topics[units].entries[1].image, std::string("UI/icons/RHastatus.bmp"));
	CHECK(doc.topics[units].entries[1].vcenter);
	const int items = Find(doc, "items");
	CHECK_EQ(doc.topics[items].entries[1].text, std::string("Amulet of triumph\nGives back 100 health."));
	// A text saved in the Windows code page.
	const HelpDoc old = ParseHelpXml("<help><topic id=\"a\"><entry>Caracter\xEDsticas</entry></topic></help>");
	CHECK_EQ(old.topics[0].entries[0].text, std::string("Caracter\xC3\xADsticas"));
	// Empty and broken files give an empty document, not a crash.
	CHECK_EQ(static_cast<int>(ParseHelpXml("").topics.size()), 0);
	CHECK_EQ(static_cast<int>(ParseHelpXml("<help><topic id=\"x\"><entry font=\"large\">Cut").topics.size()), 1);
}

void Links()
{
	const HelpDoc doc = ParseHelpXml(kSample);
	const int contents = Find(doc, "contents"), units = Find(doc, "units"), hast = Find(doc, "RHastatus"), health = Find(doc, "health");
	CHECK_EQ(doc.topics[contents].entries[1].target, Find(doc, "fog"));
	CHECK_EQ(doc.topics[units].entries[1].target, hast);
	// Relative links look among the children only: "RHastatus" from the contents is not found that way, but by its id.
	CHECK_EQ(HelpResolve(doc, contents, "RHastatus"), hast);
	CHECK_EQ(HelpResolve(doc, contents, "units/RHastatus"), hast);
	CHECK_EQ(HelpResolve(doc, -1, "/contents/units/RHastatus"), hast);
	CHECK_EQ(HelpResolve(doc, -1, "contents/units/RHastatus"), hast);
	// "/contents/health" is not where the game would look, but there is one topic with that id.
	CHECK_EQ(doc.topics[hast].entries[2].target, health);
	CHECK_EQ(doc.topics[hast].entries[3].target, health);
	CHECK_EQ(Find(doc, "items") >= 0 ? doc.topics[Find(doc, "items")].entries[1].target : 0, -1);
	CHECK_EQ(HelpResolve(doc, contents, ""), -1);
	CHECK_EQ(HelpResolve(doc, contents, "/nowhere/at/all"), -1);
	CHECK_EQ(HelpResolve(doc, contents, "rhastatus"), hast);
}

void Index()
{
	const HelpDoc doc = ParseHelpXml(kSample);
	const HelpIndex x = BuildHelpIndex(doc);
	const int contents = Find(doc, "contents"), units = Find(doc, "units"), hast = Find(doc, "RHastatus"), garcher = Find(doc, "GArcher");
	CHECK_EQ(x.home, contents);
	CHECK_EQ(x.titles[contents], std::string());
	// A listing takes the name of the link to it, not of its first heading.
	CHECK_EQ(x.titles[units], std::string("Units"));
	CHECK_EQ(x.titles[hast], std::string("Hastatus"));
	CHECK_EQ(x.titles[Find(doc, "fog")], std::string("Fog of war"));
	CHECK_EQ(static_cast<int>(x.sections[units].size()), 2);
	CHECK_EQ(x.sections[units][1].heading, std::string("Gaul"));
	CHECK_EQ(x.sections[units][1].first, 3);
	CHECK_EQ(x.sections[units][1].end, 6);
	CHECK(x.sections[contents].empty());
	CHECK(x.sections[Find(doc, "items")].empty());
	CHECK_EQ(x.listing[garcher], units);
	CHECK_EQ(x.section[garcher], 1);
	CHECK_EQ(x.listing[Find(doc, "fog")], -1);
	// The side bar: the headings of the contents with their links; the group of the web link is left out.
	CHECK_EQ(static_cast<int>(x.groups.size()), 2);
	CHECK_EQ(x.groups[0].label, std::string("Basics"));
	CHECK_EQ(static_cast<int>(x.groups[0].items.size()), 2);
	CHECK_EQ(x.groups[1].items[0].label, std::string("Units"));
	CHECK_EQ(x.groups[1].items[0].sections, std::vector<std::string>({"Republican Rome", "Gaul"}));
	CHECK(x.groups[1].items[1].sections.empty());
}

void Crumbs()
{
	const HelpDoc doc = ParseHelpXml(kSample);
	const HelpIndex x = BuildHelpIndex(doc);
	const int units = Find(doc, "units"), garcher = Find(doc, "GArcher"), health = Find(doc, "health");
	std::vector<HelpCrumb> c = HelpCrumbs(doc, x, {garcher, -1, ""});
	CHECK_EQ(static_cast<int>(c.size()), 4);
	CHECK_EQ(c[0].label, std::string());
	CHECK_EQ(c[1].label, std::string("Units"));
	CHECK_EQ(c[2].label, std::string("Gaul"));
	CHECK(c[2].place == (HelpPlace{units, 1, ""}));
	CHECK_EQ(c[3].label, std::string("Archer"));
	c = HelpCrumbs(doc, x, {health, -1, ""});
	CHECK_EQ(static_cast<int>(c.size()), 3);
	CHECK_EQ(c[1].label, std::string("Unit stats"));
	c = HelpCrumbs(doc, x, {-1, -1, "fog"});
	CHECK_EQ(static_cast<int>(c.size()), 2);
	CHECK_EQ(c[1].label, std::string("fog"));
	HelpNavSpot s = HelpNavFor(doc, x, {garcher, -1, ""});
	CHECK_EQ(s.group, 1);
	CHECK_EQ(s.item, 0);
	CHECK_EQ(s.section, 1);
	s = HelpNavFor(doc, x, {health, -1, ""});
	CHECK_EQ(s.group, 0);
	CHECK_EQ(s.item, 1);
	CHECK_EQ(s.section, -1);
	CHECK_EQ(HelpNavFor(doc, x, {x.home, -1, ""}).group, -1);
}

void Search()
{
	const HelpDoc doc = ParseHelpXml(kSample);
	const HelpIndex x = BuildHelpIndex(doc);
	CHECK_EQ(HelpFold("\xC3\x89LITE Ni\xC3\xB1o"), std::string("elite nino"));
	std::vector<HelpHit> hits = HelpSearch(doc, x, "archer");
	CHECK_EQ(static_cast<int>(hits.size()), 2);
	// The Gaulish archer also says so in its text.
	CHECK_EQ(hits[0].topic, Find(doc, "GArcher"));
	CHECK_EQ(hits[1].topic, Find(doc, "RArcher"));
	// Every word must be found; text that is only a link does not count for the topic that holds it.
	hits = HelpSearch(doc, x, "gaulish sword");
	CHECK_EQ(static_cast<int>(hits.size()), 1);
	CHECK_EQ(hits[0].topic, Find(doc, "GSwordsman"));
	CHECK_EQ(hits[0].snippet, std::string("A Gaulish warrior with a sword."));
	hits = HelpSearch(doc, x, "MIST");
	CHECK_EQ(static_cast<int>(hits.size()), 1);
	CHECK_EQ(hits[0].topic, Find(doc, "fog"));
	CHECK_EQ(hits[0].snippet, std::string("Explored land keeps a light mist over enemy units."));
	// A heading of a listing is a place of its own.
	hits = HelpSearch(doc, x, "gaul");
	CHECK(!hits.empty());
	CHECK_EQ(hits[0].topic, Find(doc, "units"));
	CHECK_EQ(hits[0].section, 1);
	CHECK(HelpSearch(doc, x, "   ").empty());
	CHECK(HelpSearch(doc, x, "zzz").empty());
	CHECK_EQ(static_cast<int>(HelpSearch(doc, x, "a", 3).size()), 3);
}

void History()
{
	HelpHistory h;
	CHECK(!h.CanBack());
	CHECK(h.Current() == nullptr);
	h.Go({1, -1, ""});
	h.Go({2, -1, ""});
	h.Go({2, -1, ""});
	CHECK_EQ(static_cast<int>(h.places.size()), 2);
	h.Go({3, 0, ""});
	CHECK(h.Back());
	CHECK_EQ(h.Current()->topic, 2);
	CHECK(h.CanForward());
	CHECK(h.Back());
	CHECK(!h.Back());
	CHECK(h.Forward());
	// Going somewhere new drops the places ahead.
	h.Go({7, -1, ""});
	CHECK(!h.CanForward());
	CHECK_EQ(static_cast<int>(h.places.size()), 3);
	h.Replace({-1, -1, "fog"});
	CHECK_EQ(h.Current()->query, std::string("fog"));
	CHECK_EQ(static_cast<int>(h.places.size()), 3);
	for (int i = 0; i < 300; i++) h.Go({i, -1, ""});
	CHECK(h.places.size() <= 100);
	CHECK_EQ(h.Current()->topic, 299);
}

void Counters()
{
	const HelpCounters c = ParseCounterUnits(
		"<counterunits>\n"
		"\t<unit class=\"RHastatus\">\n\t\t<counter class=\"RPrinciple\" coeff=\"64\"/>\n\t\t<counter class=\"GSwordsman\" coeff=\"33\"/>\n"
		"\t\t<counter class=\"CNoble\" coeff=\"97\"/>\n\t\t<counter class=\"Zero\" coeff=\"0\"/>\n\t</unit>\n"
		"\t<unit class=\"RArcher\">\n\t\t<counter class=\"RHastatus\" coeff=\"76\"/>\n\t</unit>\n"
		"\t<unit class=\"GArcher\">\n\t\t<counter class=\"rhastatus\" coeff=\"40\"/>\n\t</unit>\n"
		"</counterunits>\n");
	CHECK_EQ(static_cast<int>(c.of.size()), 3);
	const HelpMatchups m = HelpMatchupsFor(c, "RHastatus");
	CHECK_EQ(static_cast<int>(m.weak.size()), 3);
	CHECK_EQ(m.weak[0].cls, std::string("CNoble"));
	CHECK_EQ(m.weak[2].cls, std::string("GSwordsman"));
	CHECK_EQ(static_cast<int>(m.strong.size()), 2);
	CHECK_EQ(m.strong[0].cls, std::string("rarcher"));
	CHECK_EQ(m.strong[0].coeff, 76);
	CHECK_EQ(m.strong[1].cls, std::string("garcher"));
	CHECK(HelpMatchupsFor(c, "Nobody").weak.empty());
	HelpUnitStats s;
	s.range = 40;
	s.damageType = kHelpDamageSlash;
	CHECK(!HelpUnitIsRanged(s));
	s.damageType = kHelpDamagePierce;
	CHECK(HelpUnitIsRanged(s));
}

}

void Keys()
{
	std::string key, what;
	CHECK(HelpSplitKey("Ctrl + \xC3\x91 - Cambia la barra de salud", key, what));
	CHECK_EQ(key, std::string("Ctrl + \xC3\x91"));
	CHECK_EQ(what, std::string("Cambia la barra de salud"));
	// The key itself is a dash.
	CHECK(HelpSplitKey("- (menos)- Disminuye la velocidad", key, what));
	CHECK_EQ(key, std::string("- (menos)"));
	CHECK(!HelpSplitKey("A sentence that goes on for longer than any key would - then a dash", key, what));
	CHECK(!HelpSplitKey("Two\nlines - no", key, what));
	const HelpDoc doc = ParseHelpXml(
		"<help><topic id=\"contents\"><entry link=\"keys\">Keys</entry>"
		"<topic id=\"keys\"><entry font=\"large\">Keys</entry><entry>Space - Map</entry><entry>Tab - Last message</entry>"
		"<entry>F1 - Help</entry><entry>F2 - Save</entry><entry>Some words without a key</entry></topic></topic></help>");
	const HelpIndex x = BuildHelpIndex(doc);
	CHECK_EQ(x.keys, Find(doc, "keys"));
	CHECK(!HelpIsKeyTopic(doc, Find(doc, "contents")));
	CHECK_EQ(BuildHelpIndex(ParseHelpXml(kSample)).keys, -1);
	const std::vector<HelpRow> rows = {{"Center on selection", "Camera", "Home"}, {"Pause", "Game", "Pause \xC2\xB7 stops the game"}};
	std::vector<HelpHit> hits = HelpSearchRows(rows, x.keys, "center");
	CHECK_EQ(static_cast<int>(hits.size()), 1);
	CHECK_EQ(hits[0].title, std::string("Center on selection"));
	CHECK_EQ(hits[0].context, std::string("Camera"));
	CHECK_EQ(hits[0].snippet, std::string("Home"));
	CHECK_EQ(hits[0].topic, x.keys);
	CHECK_EQ(static_cast<int>(HelpSearchRows(rows, x.keys, "stops game").size()), 1);
	CHECK(HelpSearchRows(rows, -1, "pause").empty());
	// A row named after the words weighs more than a page that only mentions them.
	const std::vector<HelpHit> pages = HelpSearch(doc, x, "pause");
	hits = HelpMergeHits({{Find(doc, "keys"), -1, 1, "", "", ""}}, HelpSearchRows(rows, x.keys, "pause"));
	CHECK_EQ(static_cast<int>(hits.size()), 2);
	CHECK_EQ(hits[0].title, std::string("Pause"));
	CHECK(pages.empty());
}

// The Tips row is one more page of the side bar, with no topic in the file.
void TipsPage()
{
	const HelpDoc doc = ParseHelpXml(kSample);
	HelpIndex x = BuildHelpIndex(doc);
	const size_t groups = x.groups.size();
	HelpAddTipsNav(x, "Tips");
	CHECK_EQ(static_cast<int>(x.groups.size()), static_cast<int>(groups));
	CHECK_EQ(x.groups.back().items.back().label, std::string("Tips"));
	CHECK_EQ(x.groups.back().items.back().topic, kHelpTipsTopic);
	const int last = static_cast<int>(x.groups.size()) - 1, item = static_cast<int>(x.groups.back().items.size()) - 1;
	// Whatever tip is shown, the row is the same one.
	const HelpNavSpot s = HelpNavFor(doc, x, {kHelpTipsTopic, 7, ""});
	CHECK_EQ(s.group, last);
	CHECK_EQ(s.item, item);
	CHECK_EQ(s.section, -1);
	const std::vector<HelpCrumb> c = HelpCrumbs(doc, x, {kHelpTipsTopic, 7, ""});
	CHECK_EQ(static_cast<int>(c.size()), 2);
	CHECK_EQ(c[1].label, std::string("Tips"));
	CHECK(c[1].place == (HelpPlace{kHelpTipsTopic, 7, ""}));
	// A file that could not be read: the row stands in a group of its own, and nothing else breaks.
	const HelpDoc none = ParseHelpXml("");
	HelpIndex y = BuildHelpIndex(none);
	HelpAddTipsNav(y, "Tips");
	CHECK_EQ(static_cast<int>(y.groups.size()), 1);
	CHECK_EQ(HelpNavFor(none, y, {kHelpTipsTopic, 0, ""}).item, 0);
	CHECK_EQ(static_cast<int>(HelpCrumbs(none, y, {kHelpTipsTopic, 0, ""}).size()), 2);
	// The search finds a tip by its words and opens it.
	const std::vector<HelpRow> rows = {{"Tip 1 of 2", "", "Hold CTRL to group units."}, {"Tip 2 of 2", "Caesar", "Capture the village."}};
	const std::vector<HelpHit> hits = HelpSearchRows(rows, kHelpTipsTopic, "village");
	CHECK_EQ(static_cast<int>(hits.size()), 1);
	CHECK_EQ(hits[0].topic, kHelpTipsTopic);
	CHECK_EQ(hits[0].section, 1);
	// A broken or empty help.xml gives an empty document, not a crash.
	CHECK(ParseHelpXml("<help><topic id=").topics.size() <= 1);
	CHECK_EQ(static_cast<int>(ParseHelpXml("\x01\x02 not xml").topics.size()), 0);
}

// A package's help.xml of a few topics: a contents page with two links, one of them with a path.
std::string Pack(const std::string &prefix, int extra = 0)
{
	std::string x = "<help><topic id=\"contents\"><entry font=\"large\">" + prefix + " guide</entry>"
		"<entry link=\"fog\">" + prefix + " fog</entry><entry link=\"/contents/rules/duel\">" + prefix + " duel</entry>"
		"<topic id=\"fog\"><entry font=\"large\">" + prefix + " fog</entry><entry>Mist of " + prefix + ".</entry><entry link=\"/contents/rules/duel\">Duel</entry></topic>"
		"<topic id=\"rules\"><entry font=\"large\">Rules</entry><topic id=\"duel\"><entry font=\"large\">" + prefix + " duel</entry><entry>One on one.</entry></topic></topic>";
	for (int i = 0; i < extra; i++) {
		x += "<topic id=\"t" + std::to_string(i) + "\"><entry font=\"large\">Page " + std::to_string(i) + "</entry><entry>Text of " + prefix + " page " + std::to_string(i) + " with some more words.</entry><entry link=\"t0\">Back</entry></topic>";
	}
	return x + "</topic></help>";
}

int TitleIs(const HelpDoc &doc, const HelpIndex &x, const std::string &title, int from = 0)
{
	for (int t = from; t < static_cast<int>(doc.topics.size()); t++) {
		if (x.titles[t] == title) return t;
	}
	return -1;
}

void Packs()
{
	std::vector<std::string> notes;
	// No package: the document is the game's, untouched.
	const HelpDoc plain = HelpLoad(kSample, {}, notes);
	const HelpDoc game = ParseHelpXml(kSample);
	CHECK_EQ(static_cast<int>(plain.topics.size()), static_cast<int>(game.topics.size()));
	CHECK_EQ(plain.packEntries, -1);
	CHECK_EQ(static_cast<int>(plain.topics[0].entries.size()), static_cast<int>(game.topics[0].entries.size()));
	CHECK(notes.empty());
	const HelpIndex px = BuildHelpIndex(plain);
	CHECK_EQ(px.gameGroups, -1);

	// Two packages: one group each after the game's, in the order given, titled with the name.
	notes.clear();
	const HelpDoc doc = HelpLoad(kSample, {{"Caesar", Pack("Caesar")}, {"Greek", Pack("Greek")}}, notes);
	const HelpIndex x = BuildHelpIndex(doc);
	CHECK_EQ(static_cast<int>(x.groups.size()), 4);
	CHECK_EQ(x.gameGroups, 2);
	CHECK_EQ(x.groups[0].label, std::string("Basics"));
	CHECK_EQ(x.groups[2].label, std::string("Caesar"));
	CHECK_EQ(x.groups[3].label, std::string("Greek"));
	CHECK_EQ(static_cast<int>(x.groups[2].items.size()), 2);
	CHECK_EQ(x.groups[2].items[0].label, std::string("Caesar fog"));
	CHECK_EQ(x.groups[3].items[1].label, std::string("Greek duel"));
	// The game's rows and pages are as before.
	CHECK_EQ(x.groups[0].items[0].label, std::string("Fog of war"));
	CHECK_EQ(x.groups[0].items[0].topic, Find(doc, "fog"));
	CHECK_EQ(x.home, 0);
	// Each group opens its own pages: "/contents/rules/duel" resolves in the file that wrote it, not in the other's nor the game's.
	const int cFog = x.groups[2].items[0].topic, gFog = x.groups[3].items[0].topic;
	CHECK(cFog > 0 && gFog > 0 && cFog != gFog);
	CHECK_EQ(x.titles[x.groups[2].items[1].topic], std::string("Caesar duel"));
	CHECK_EQ(x.titles[x.groups[3].items[1].topic], std::string("Greek duel"));
	CHECK_EQ(x.titles[doc.topics[cFog].entries[2].target], std::string("Caesar duel"));
	CHECK_EQ(x.titles[doc.topics[gFog].entries[2].target], std::string("Greek duel"));
	// The game's links still resolve to the game's pages, and the game's page of fog is not hidden by the packages' "fog".
	CHECK_EQ(doc.topics[Find(doc, "contents")].entries[1].target, Find(doc, "fog"));
	CHECK_EQ(HelpResolve(doc, -1, "/contents/fog"), Find(doc, "fog"));
	CHECK_EQ(HelpResolve(doc, -1, "fog"), Find(doc, "fog"));
	// The package's home is a page titled with its name, and the trail goes through it.
	const int cHome = doc.topics[cFog].parent;
	CHECK_EQ(x.titles[cHome], std::string("Caesar"));
	const std::vector<HelpCrumb> crumbs = HelpCrumbs(doc, x, {cFog, -1, ""});
	CHECK_EQ(static_cast<int>(crumbs.size()), 3);
	CHECK_EQ(crumbs[1].label, std::string("Caesar"));
	const HelpNavSpot spot = HelpNavFor(doc, x, {cFog, -1, ""});
	CHECK_EQ(spot.group, 2);
	CHECK_EQ(spot.item, 0);
	// The search covers the packages' text, and finds the right one.
	const std::vector<HelpHit> hits = HelpSearch(doc, x, "mist of greek");
	CHECK(!hits.empty());
	CHECK_EQ(hits[0].topic, gFog);
	// The game's fog page says "mist" too.
	CHECK_EQ(static_cast<int>(HelpSearch(doc, x, "mist").size()), 3);
	// Same paths in the three files: nothing is merged or lost, and the log says what is kept apart.
	CHECK_EQ(static_cast<int>(notes.size()), 2);
	CHECK(notes[0].find("topic /contents/fog of Caesar hidden by the game for links by path") == 6);
	CHECK(notes[1].find("of Greek hidden by the game") != std::string::npos);

	// The game's help as the base page: the keys page can only be the game's.
	CHECK_EQ(x.keys, px.keys);

	// Without help in the game (English), the packages hang from an empty home and each has its group.
	notes.clear();
	const HelpDoc en = HelpLoad("", {{"Caesar", Pack("Caesar")}, {"Greek", Pack("Greek")}}, notes);
	const HelpIndex ex = BuildHelpIndex(en);
	CHECK_EQ(static_cast<int>(ex.groups.size()), 2);
	CHECK_EQ(ex.groups[0].label, std::string("Caesar"));
	CHECK_EQ(ex.groups[1].label, std::string("Greek"));
	CHECK_EQ(ex.gameGroups, 0);
	HelpIndex tips = ex;
	HelpAddTipsNav(tips, "Tips");
	CHECK_EQ(static_cast<int>(tips.groups.size()), 3);
	CHECK_EQ(tips.groups[0].items[0].topic, kHelpTipsTopic);
	CHECK_EQ(tips.gameGroups, 1);
	// The Tips row ends the game's groups, before the packages'.
	HelpIndex withTips = x;
	HelpAddTipsNav(withTips, "Tips");
	CHECK_EQ(static_cast<int>(withTips.groups.size()), 4);
	CHECK_EQ(withTips.groups[1].items.back().topic, kHelpTipsTopic);
	CHECK_EQ(withTips.groups[2].label, std::string("Caesar"));

	// A link a package's file cannot resolve goes to the game's page (here "RArcher"), and one nobody has leads nowhere.
	notes.clear();
	const HelpDoc cross = HelpLoad(kSample, {{"Links", "<help><topic id=\"hub\"><entry link=\"RArcher\">Archer</entry><entry link=\"nowhere\">Gone</entry></topic></help>"}}, notes);
	const int hub = Find(cross, "Links");
	CHECK_EQ(cross.topics[hub].entries[1].target, Find(cross, "RArcher"));
	CHECK_EQ(cross.topics[hub].entries[2].target, -1);
	CHECK(notes.empty());

	// A package that has an intro text, or no links, gets a row for its own page.
	notes.clear();
	const HelpDoc intro = HelpLoad(kSample, {{"Solo", "<help><topic id=\"x\"><entry>Only text.</entry></topic></help>"}}, notes);
	const HelpIndex ix = BuildHelpIndex(intro);
	CHECK_EQ(static_cast<int>(ix.groups.back().items.size()), 1);
	CHECK_EQ(ix.groups.back().label, std::string("Solo"));
	CHECK_EQ(ix.groups.back().items[0].label, std::string("Solo"));
	CHECK_EQ(static_cast<int>(HelpSearch(intro, ix, "only text").size()), 1);

	// A file that cannot be used is skipped with one note, and the rest still shows.
	notes.clear();
	std::string big(kHelpMaxBytes + 1, ' ');
	const HelpDoc bad = HelpLoad(kSample, {{"Empty", ""}, {"Broken", "not xml <<<"}, {"Big", big}, {"Good", Pack("Good")}}, notes);
	CHECK_EQ(static_cast<int>(notes.size()), 4);
	CHECK(notes[3].find("of Good hidden by the game") != std::string::npos);
	CHECK(notes[0].find("Empty") != std::string::npos && notes[1].find("Broken") != std::string::npos && notes[2].find("over the limit") != std::string::npos);
	const HelpIndex bx = BuildHelpIndex(bad);
	CHECK_EQ(static_cast<int>(bx.groups.size()), 3);
	CHECK_EQ(bx.groups.back().label, std::string("Good"));
	// A game's help over the limit is not read either, the packages still are.
	notes.clear();
	const HelpDoc hugeGame = HelpLoad(big, {{"Good", Pack("Good")}}, notes);
	CHECK_EQ(static_cast<int>(BuildHelpIndex(hugeGame).groups.size()), 1);
	CHECK(!notes.empty() && notes[0].find("of the game") != std::string::npos);
	// All the packages together are capped.
	notes.clear();
	std::vector<HelpText> many;
	for (int i = 0; i < 6; i++) many.push_back({"P" + std::to_string(i), Pack("P" + std::to_string(i)) + std::string(3 * 1024 * 1024, ' ')});
	const HelpDoc capped = HelpLoad(kSample, many, notes);
	CHECK_EQ(static_cast<int>(BuildHelpIndex(capped).groups.size()), 2 + 5);
	CHECK(notes.back().find("P5") != std::string::npos && notes.back().find("bytes read from all packages") != std::string::npos);
	// Too many topics in a file.
	notes.clear();
	const HelpDoc topics = HelpLoad(kSample, {{"Heavy", Pack("Heavy", static_cast<int>(kHelpMaxTopics))}}, notes);
	CHECK_EQ(static_cast<int>(notes.size()), 1);
	CHECK_EQ(static_cast<int>(BuildHelpIndex(topics).groups.size()), 2);
}

std::vector<HelpEntry> About(const std::string &version)
{
	HelpEntry heading, v;
	heading.text = "About";
	heading.large = heading.hcenter = true;
	v.text = "Version: " + version;
	return {heading, v};
}

// The engine's help as the base, an About page for each package, and a file shown once.
void PackAbout()
{
	std::vector<std::string> notes;
	// The engine's help is the base where the game has none: its groups come first, and its note is the first line of the home page.
	HelpBase engine;
	engine.text = kSample;
	engine.source = "the engine";
	engine.note = "Unreviewed translation.";
	const HelpDoc base = HelpLoad(engine, {}, notes);
	CHECK(notes.empty());
	CHECK_EQ(base.topics[0].entries[0].text, std::string("Unreviewed translation."));
	CHECK_EQ(static_cast<int>(base.topics[0].entries.size()), static_cast<int>(ParseHelpXml(kSample).topics[0].entries.size()) + 1);
	const HelpIndex bx = BuildHelpIndex(base);
	// The note is a line, not a row: the groups are the sample's two.
	CHECK_EQ(static_cast<int>(bx.groups.size()), 2);
	CHECK_EQ(bx.groups[0].label, std::string("Basics"));
	CHECK_EQ(bx.gameGroups, -1);
	CHECK_EQ(static_cast<int>(HelpSearch(base, bx, "unreviewed").size()), 1);
	// No note, no line (the game's own help).
	const HelpDoc game = HelpLoad(kSample, {}, notes);
	CHECK_EQ(static_cast<int>(game.topics[0].entries.size()), static_cast<int>(base.topics[0].entries.size()) - 1);

	// A package whose file is the engine's own: shown once, and the log names it. Its About page stays.
	notes.clear();
	const HelpDoc same = HelpLoad(engine, {{"Asvr", kSample, About("7")}, {"Plain", kSample}}, notes);
	CHECK_EQ(static_cast<int>(notes.size()), 2);
	CHECK_EQ(notes[0], std::string("help: Asvr's help.xml is the same as the engine's; shown once"));
	CHECK_EQ(notes[1], std::string("help: Plain's help.xml is the same as the engine's; shown once"));
	const HelpIndex sx = BuildHelpIndex(same);
	CHECK_EQ(static_cast<int>(sx.groups.size()), 3);
	CHECK_EQ(sx.groups[2].label, std::string("Asvr"));
	CHECK_EQ(static_cast<int>(sx.groups[2].items.size()), 1);
	CHECK_EQ(sx.groups[2].items[0].label, std::string("About"));

	// The same file as the game's, and as an earlier package's; the one that differs by a byte stays.
	notes.clear();
	const std::string caesar = Pack("Caesar");
	const HelpDoc once = HelpLoad(kSample, {{"Greek", caesar}, {"Copy", caesar}, {"Same as game", kSample}, {"Near", caesar + " "}}, notes);
	// Greek and Near share the paths of the sample's fog page (a note each); Copy and Same as game are not read again.
	CHECK_EQ(static_cast<int>(notes.size()), 4);
	CHECK_EQ(notes[1], std::string("help: Copy's help.xml is the same as Greek's; shown once"));
	CHECK_EQ(notes[2], std::string("help: Same as game's help.xml is the same as the game's; shown once"));
	const HelpIndex ox = BuildHelpIndex(once);
	CHECK_EQ(static_cast<int>(ox.groups.size()), 2 + 2);
	CHECK_EQ(ox.groups[2].label, std::string("Greek"));
	CHECK_EQ(ox.groups[3].label, std::string("Near"));

	// About and help.xml are one group: About first, then the file's rows, and the page of the package is the group's title.
	notes.clear();
	const HelpDoc both = HelpLoad(kSample, {{"Caesar", caesar, About("1.2")}}, notes);
	const HelpIndex bothx = BuildHelpIndex(both);
	CHECK_EQ(static_cast<int>(bothx.groups.size()), 3);
	CHECK_EQ(bothx.groups[2].label, std::string("Caesar"));
	CHECK_EQ(static_cast<int>(bothx.groups[2].items.size()), 3);
	CHECK_EQ(bothx.groups[2].items[0].label, std::string("About"));
	CHECK_EQ(bothx.groups[2].items[1].label, std::string("Caesar fog"));
	const int about = bothx.groups[2].items[0].topic, fog = bothx.groups[2].items[1].topic;
	CHECK_EQ(both.topics[about].parent, both.topics[fog].parent);
	CHECK_EQ(bothx.titles[both.topics[about].parent], std::string("Caesar"));
	CHECK_EQ(bothx.titles[about], std::string("About"));
	const std::vector<HelpCrumb> trail = HelpCrumbs(both, bothx, {about, -1, ""});
	CHECK_EQ(static_cast<int>(trail.size()), 3);
	CHECK_EQ(trail[1].label, std::string("Caesar"));
	// The search finds the About text, in the page of the package.
	const std::vector<HelpHit> found = HelpSearch(both, bothx, "version 1.2");
	CHECK_EQ(static_cast<int>(found.size()), 1);
	CHECK_EQ(found[0].topic, about);
	// The game's links and the game's group are as before.
	CHECK_EQ(bothx.gameGroups, 2);
	CHECK_EQ(HelpResolve(both, -1, "/contents/fog"), Find(both, "fog"));

	// No help.xml: the group is the About page alone, and the package's page leads to it.
	notes.clear();
	const HelpDoc only = HelpLoad(kSample, {{"Legacy", "", About("3")}, {"Nothing", ""}}, notes);
	// A package with neither About nor a readable file has no group, and says so once.
	CHECK_EQ(static_cast<int>(notes.size()), 1);
	CHECK(notes[0].find("Nothing") != std::string::npos);
	const HelpIndex lx = BuildHelpIndex(only);
	CHECK_EQ(static_cast<int>(lx.groups.size()), 3);
	CHECK_EQ(lx.groups[2].label, std::string("Legacy"));
	CHECK_EQ(static_cast<int>(lx.groups[2].items.size()), 1);
	CHECK_EQ(lx.groups[2].items[0].label, std::string("About"));
	CHECK_EQ(lx.titles[only.topics[lx.groups[2].items[0].topic].parent], std::string("Legacy"));
	// Without help in the game or the engine (French), the packages are all there is.
	const HelpDoc fr = HelpLoad("", {{"One", "", About("1")}, {"Two", Pack("Two"), About("2")}}, notes);
	const HelpIndex fx = BuildHelpIndex(fr);
	CHECK_EQ(static_cast<int>(fx.groups.size()), 2);
	CHECK_EQ(static_cast<int>(fx.groups[1].items.size()), 3);

	// A package with an intro and no links keeps its row for the page, after About.
	notes.clear();
	const HelpDoc intro = HelpLoad(kSample, {{"Solo", "<help><topic id=\"x\"><entry>Only text.</entry></topic></help>", About("4")}}, notes);
	const HelpIndex ix = BuildHelpIndex(intro);
	CHECK_EQ(static_cast<int>(ix.groups.back().items.size()), 2);
	CHECK_EQ(ix.groups.back().items[0].label, std::string("About"));
	CHECK_EQ(ix.groups.back().items[1].label, std::string("Solo"));
	// A file that cannot be read does not take the About page with it.
	notes.clear();
	const HelpDoc broken = HelpLoad(kSample, {{"Broken", "not xml <<<", About("5")}}, notes);
	CHECK_EQ(static_cast<int>(notes.size()), 1);
	CHECK_EQ(static_cast<int>(BuildHelpIndex(broken).groups.back().items.size()), 1);
	// Packages with the same name do not mix their About pages.
	notes.clear();
	const HelpDoc twins = HelpLoad(kSample, {{"Twin", "", About("1")}, {"Twin", "", About("2")}}, notes);
	CHECK_EQ(static_cast<int>(BuildHelpIndex(twins).groups.size()), 4);
	CHECK_EQ(static_cast<int>(HelpSearch(twins, BuildHelpIndex(twins), "version 2").size()), 1);
}

// 20 packages of a few hundred topics each: building the document and the index stays well under what the player would notice.
void PacksBuildTime()
{
	std::vector<HelpText> packs;
	for (int i = 0; i < 20; i++) packs.push_back({"Mod " + std::to_string(i), Pack("Mod" + std::to_string(i), 400), About(std::to_string(i))});
	std::vector<std::string> notes;
	const ULONGLONG t0 = GetTickCount64();
	const HelpDoc doc = HelpLoad(kSample, packs, notes);
	const HelpIndex x = BuildHelpIndex(doc);
	const std::vector<HelpHit> hits = HelpSearch(doc, x, "Mod7 page 399");
	const ULONGLONG ms = GetTickCount64() - t0;
	printf("help: 20 packages, %d topics, built and searched in %llu ms\n", static_cast<int>(doc.topics.size()), static_cast<unsigned long long>(ms));
	CHECK_EQ(static_cast<int>(x.groups.size()), 2 + 20);
	CHECK(!hits.empty());
	CHECK(ms < 3000);
}

int main()
{
	Parsing();
	Links();
	Index();
	Crumbs();
	Search();
	History();
	Counters();
	Keys();
	TipsPage();
	Packs();
	PackAbout();
	PacksBuildTime();
	return test::Summary("helpdoc");
}
