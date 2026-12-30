// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
// The card of the room selected in the list: who plays against whom over a landscape of the game, then its map, its options and its
// content.
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/leaguemaps.h"
#include "core/names.h"
#include "mods/modoptions.h"
#include "net/patrons.h"
#include "net/rejoin.h"
#include "ui/coverart.h"
#include "ui/emptystate.h"
#include "ui/gameart.h"
#include "ui/hovertip.h"
#include "ui/leaguemapthumb.h"
#include "ui/leaguerewards.h"
#include "ui/leagueui.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/mpui_tourney.h"
#include "ui/patronui.h"

using namespace mpui_impl;

namespace {
const int kFace = 40, kStep = 50, kDuelFace = 92, kDuelH = 164, kTeamH = 28, kVersusW = 48, kColumnGap = 20;
// After the room's teams, those of no team.
const int kNoTeam = kRoomTeams + 1;

// A place of the room as its card shows it.
struct Seat {
	enum Kind { Player, Ai, Free } kind = Player;
	uint64_t id = 0;
	std::string name;
	bool host = false;
	// Defeated in the match under way.
	bool out = false;
	int profile = 0;
	// The free places a Free one stands for.
	int places = 1;
};

enum class Side { Left, Right, Middle };

// Those of a room by the side they are on, and how they are drawn: two people face to face, two teams face to face, more teams one
// beside another, or a plain list.
struct Lineup {
	enum Shape { Empty, Duel, Teams, Blocks, List } shape = Empty;
	std::map<int, std::vector<Seat>> sides;
	bool hostShown = false;
	int h = 0;
};

int RowsOf(size_t seats) { return static_cast<int>(seats + 1) / 2; }

Lineup LineupOf(const OnlineLobby &g)
{
	Lineup l;
	const auto teamOf = [](const OnlineSlot &s) { return s.team > 0 && s.team <= kRoomTeams ? s.team : kNoTeam; };
	// The host publishes 0 open, 1 AI, 2 closed, 3 a player, 4 no position on the map, 5 a player in a slot the map no longer has.
	const auto taken = [](const OnlineSlot &s) { return s.type == 1 || s.type == 3 || s.type == 5; };
	bool teams = false;
	for (const OnlineSlot &s : g.slots) teams = teams || (taken(s) && teamOf(s) != kNoTeam);
	std::map<int, int> open;
	for (size_t i = 0; i < g.slots.size(); i++) {
		const OnlineSlot &s = g.slots[i];
		const int team = teams ? teamOf(s) : kNoTeam;
		if (s.type == 0 && !g.playing) open[team]++;
		if (!taken(s)) continue;
		Seat seat;
		seat.kind = s.type == 1 ? Seat::Ai : Seat::Player;
		seat.name = s.type == 1 && s.name.empty() ? Tr("AI") : s.name;
		seat.id = s.type == 1 ? 0 : LobbyPlayerId(g, s.name);
		seat.out = g.playing && s.out;
		seat.host = s.type != 1 && !l.hostShown && PlayerNameMatches(s.name, g.host);
		seat.profile = kProfileLobbySlot + static_cast<int>(i);
		l.hostShown = l.hostShown || seat.host;
		l.sides[team].push_back(seat);
	}
	if (g.slots.empty()) {
		for (size_t i = 0; i < g.playerNames.size(); i++) {
			Seat seat;
			seat.name = g.playerNames[i];
			seat.id = LobbyPlayerId(g, seat.name);
			seat.host = i == 0;
			seat.profile = kProfileLobbyName + static_cast<int>(i);
			l.hostShown = true;
			l.sides[kNoTeam].push_back(seat);
		}
		if (!g.playerNames.empty() && !g.playing) open[kNoTeam] = std::max(0, g.maxPlayers - static_cast<int>(g.playerNames.size()));
	}
	if (l.sides.empty()) return l;
	Seat free;
	free.kind = Seat::Free;
	for (const auto &o : open) {
		free.places = o.second;
		// One row says all of a team's; those of no team are only told as the rival of a room for two.
		if (o.first != kNoTeam) l.sides[o.first].push_back(free);
		else if (o.second == 1 && l.sides.size() == 1 && l.sides.begin()->second.size() == 1 && !teams) l.sides[kNoTeam].push_back(free);
	}
	const std::vector<Seat> &first = l.sides.begin()->second;
	if (l.sides.size() == 1 && !teams && first.size() == 2) l.shape = Lineup::Duel;
	else if (l.sides.size() == 1) l.shape = Lineup::List;
	else if (l.sides.size() == 2) l.shape = first.size() == 1 && l.sides.rbegin()->second.size() == 1 ? Lineup::Duel : Lineup::Teams;
	else l.shape = Lineup::Blocks;
	switch (l.shape) {
	case Lineup::Duel:
		l.h = kDuelH;
		break;
	case Lineup::List:
		l.h = (teams ? kTeamH : 0) + RowsOf(first.size()) * kStep - (kStep - kFace);
		break;
	case Lineup::Teams:
		l.h = kTeamH + static_cast<int>(std::max(first.size(), l.sides.rbegin()->second.size())) * kStep - (kStep - kFace);
		break;
	default: {
		size_t tall = 0, i = 0;
		for (const auto &side : l.sides) {
			tall = std::max(tall, side.second.size());
			if (++i % 2 && i < l.sides.size()) continue;
			l.h += kTeamH + static_cast<int>(tall) * kStep + 6;
			tall = 0;
		}
		l.h -= 16;
		break;
	}
	}
	return l;
}

std::string FreeText(int places) { return places == 1 ? Tr("1 free place") : TrFmt("%s free places", {std::to_string(places)}); }

// Over the picture of whoever is out of the match, so it is seen at a glance who is left.
void PaintOut(Painter &p, const Seat &s, int x, int y, int size)
{
	if (s.out) PaintTint(p, x, y, size, size, RGB(0x12, 0x11, 0x10), 158);
}

void PaintFace(Painter &p, const Seat &s, int x, int y, int size)
{
	if (s.kind == Seat::Player) {
		PaintFramedAvatar(p, x, y, size, s.id, s.name, s.id && !TourneyIsTestBot(s.id) ? PlayerFrameOf(s.id) : LeagueFrame());
		PaintOut(p, s, x, y, size);
		return;
	}
	if (s.kind == Seat::Ai) {
		p.Fill(x, y, size, size, pal::raised);
		SelectObject(p.dc, BrandFont(BrandFace::Display, size * 45 / 100, p.s));
		p.TextCaps(x, y, size, size, "AI", pal::caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1);
	}
	PaintOut(p, s, x, y, size);
	p.Frame(x, y, size, size, pal::edge);
}

int StartOf(Side side, int x, int w, int used) { return side == Side::Left ? x : side == Side::Right ? x + w - used : x + (w - used) / 2; }

// The name, in the font already chosen, with the laurel of the honour roll before it.
void PaintSeatName(Painter &p, const State &st, const Seat &s, int x, int y, int w, int h, Side side)
{
	const UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
	const PatronInfo patron = s.id ? PatronOf(s.id) : PatronInfo();
	const bool laurel = patron.tier != PatronTier::None;
	const int size = NameLaurelSize(h), before = laurel ? size + kNameLaurelGap : 0;
	p.raw = true;
	const std::string text = s.kind == Seat::Free ? FreeText(s.places) : s.name;
	const int textW = std::min(w - before, p.TextWidth(text) + 2), at = StartOf(side, x, w, before + textW);
	if (laurel) {
		DrawPatron(p, at, y + (h - size) / 2, size, at + before, y, textW, h, text, patron.tier, fmt);
		PatronHotspot(p, at, y + (h - size) / 2, size, patron, st.mouseX, st.mouseY, kPatronLink);
	}
	else p.Text(at, y, textW, h, text, s.out ? pal::caption : s.kind == Seat::Player ? pal::text : pal::textDim, fmt);
	if (s.out) {
		p.Fill(at + before - 2, y + h / 2 + 1, textW + 3, 1, pal::caption);
		HoverTip(p, at + before, y, textW, h, st.mouseX, st.mouseY, s.name, Tr("Defeated"));
	}
	if (s.id) ProfileHotspot(p, st, at + before, y, textW, h, text, s.profile);
	if (!s.out) HoverPlayerRank(p, at + before, y, textW, h, s.id, s.name, st.mouseX, st.mouseY);
	p.raw = false;
}

// Under the name: the clan, the league badge and who is the host. False without any.
bool PaintSeatMarks(Painter &p, const State &st, const Seat &s, int x, int y, int w, int h, Side side)
{
	const ClanMark clan = s.id ? PlayerClanOf(s.id) : ClanMark();
	const LeagueBadge badge = s.id ? PlayerBadgeOf(s.id) : LeagueBadge();
	if (!clan.Shown() && !badge.Shown() && !s.host) return false;
	p.Font(3);
	const int badgeW = badge.Shown() ? kLeagueBadgeSize + kLeagueBadgeGap : 0, hostW = s.host ? p.TextWidth("Host") + 2 : 0;
	const int clanW = ClanTagRoom(p, w, h, clan, badgeW + hostW);
	int at = StartOf(side, x, w, clanW + badgeW + hostW - (hostW ? 0 : kLeagueBadgeGap));
	if (clanW) DrawClanTag(p, at, y, w, h, clan, badgeW + hostW, st.mouseX, st.mouseY);
	at += clanW;
	if (badgeW) DrawBadgeAfterName(p, at - kLeagueBadgeGap, y, 0, h, "", badge, st.mouseX, st.mouseY, s.id);
	at += badgeW;
	p.Font(3);
	if (hostW) p.Text(at, y, hostW, h, "Host", pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
	return true;
}

// A place on one row, from the left or mirrored.
void PaintSeatRow(Painter &p, const State &st, const Seat &s, int x, int y, int w, Side side)
{
	const bool right = side == Side::Right;
	PaintFace(p, s, right ? x + w - kFace : x, y, kFace);
	const int tx = right ? x : x + kFace + 10, tw = w - kFace - 10;
	const bool marks = PaintSeatMarks(p, st, s, tx, y + 20, tw, 22, side);
	p.Font(s.kind == Seat::Player ? 0 : 3);
	PaintSeatName(p, st, s, tx, marks ? y - 2 : y, tw, marks ? 22 : kFace, side);
}

void PaintTeamName(Painter &p, int team, int x, int y, int w, Side side)
{
	p.Font(4);
	p.raw = true;
	p.TextCaps(x, y, w, 20, team == kNoTeam ? Tr("No team") : TrFmt("Team %d", {std::to_string(team)}), team == kNoTeam ? pal::caption : TeamColor(team),
		(side == Side::Right ? DT_RIGHT : DT_LEFT) | DT_VCENTER | DT_SINGLELINE, 2);
	p.raw = false;
}

void PaintVersusWord(Painter &p, int x, int y, int h, int size)
{
	SelectObject(p.dc, BrandFont(BrandFace::Display, size, p.s));
	p.TextCaps(x, y, kVersusW, h, "VS", pal::redText, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP, 1);
}

void PaintLineup(Painter &p, const State &st, const Lineup &l, int x, int y, int w)
{
	const int half = (w - kVersusW) / 2, column = (w - kColumnGap) / 2;
	if (l.shape == Lineup::Duel) {
		int i = 0;
		for (const auto &side : l.sides) {
			for (const Seat &s : side.second) {
				const int left = x + i++ * (half + kVersusW), fx = left + (half - kDuelFace) / 2;
				PaintFace(p, s, fx, y, kDuelFace);
				SelectObject(p.dc, BrandFont(BrandFace::UiStrong, s.kind == Seat::Free ? 15 : 18, p.s));
				PaintSeatName(p, st, s, left, y + kDuelFace + 10, half, 26, Side::Middle);
				PaintSeatMarks(p, st, s, left, y + kDuelFace + 38, half, 28, Side::Middle);
			}
		}
		PaintVersusWord(p, x + half, y, kDuelFace, 46);
		return;
	}
	if (l.shape == Lineup::Teams) {
		Side side = Side::Left;
		size_t tall = 0;
		for (const auto &team : l.sides) {
			const int left = side == Side::Left ? x : x + half + kVersusW;
			PaintTeamName(p, team.first, left, y, half, side);
			for (size_t i = 0; i < team.second.size(); i++) PaintSeatRow(p, st, team.second[i], left, y + kTeamH + static_cast<int>(i) * kStep, half, side);
			tall = std::max(tall, team.second.size());
			side = Side::Right;
		}
		PaintVersusWord(p, x + half, y + kTeamH, static_cast<int>(tall) * kStep - (kStep - kFace), 40);
		return;
	}
	if (l.shape == Lineup::List) {
		const auto &team = *l.sides.begin();
		if (team.first != kNoTeam) {
			PaintTeamName(p, team.first, x, y, w, Side::Left);
			y += kTeamH;
		}
		for (size_t i = 0; i < team.second.size(); i++) {
			PaintSeatRow(p, st, team.second[i], x + static_cast<int>(i % 2) * (column + kColumnGap), y + static_cast<int>(i / 2) * kStep, column, Side::Left);
		}
		return;
	}
	size_t i = 0, tall = 0;
	for (const auto &team : l.sides) {
		const int left = x + static_cast<int>(i % 2) * (column + kColumnGap);
		PaintTeamName(p, team.first, left, y, column, Side::Left);
		for (size_t k = 0; k < team.second.size(); k++) PaintSeatRow(p, st, team.second[k], left, y + kTeamH + static_cast<int>(k) * kStep, column, Side::Left);
		tall = std::max(tall, team.second.size());
		if (++i % 2) continue;
		y += kTeamH + static_cast<int>(tall) * kStep + 6;
		tall = 0;
	}
}

// The same one for a room every time.
Landscape LandscapeOf(const OnlineLobby &g)
{
	static const Landscape kLands[] = {Landscape::Legion, Landscape::Alesia, Landscape::Hispania, Landscape::Germania, Landscape::Britannia, Landscape::Egypt};
	return kLands[(g.id ^ g.id >> 9) % (sizeof(kLands) / sizeof(kLands[0]))];
}

// The badge of a room the league, a cup or the clans made; returns the width it takes.
int PaintRoomKind(Painter &p, const OnlineLobby &g, int x, int y)
{
	const char *text = TourneyLobby(g) ? "TOURNAMENT" : ClanWarLobby(g) ? "CLANS" : RankedLobby(g) ? "LEAGUE" : nullptr;
	if (!text) return 0;
	const int w = TourneyLobby(g) ? 112 : ClanWarLobby(g) ? 76 : 64;
	PaintBadge(p, x, y, w, 24, text, pal::red, pal::onRed);
	return w + 12;
}

// The top of the card, over the landscape. Returns its height.
int PaintBanner(Painter &p, const State &st, const OnlineLobby &g, int x, int y, int w, int cardX, int cardW)
{
	const Lineup lineup = LineupOf(g);
	// A ranked room is named after its players, who are right under.
	const bool named = !RankedLobby(g) || lineup.shape == Lineup::Empty;
	p.Font(2);
	p.raw = true;
	const int nameH = named ? std::max(36, p.Measure(w, g.name)) : 0;
	p.raw = false;
	const int hostH = lineup.hostShown ? 0 : 24;
	const int top = 20 + 24 + (named ? 10 + nameH + hostH : hostH), h = top + 18 + lineup.h + (lineup.h ? 22 : 0);
	DrawLandscape(p, cardX, y, cardW, h, LandscapeOf(g), LandscapeLook::Faces);

	int at = y + 20;
	const int kind = PaintRoomKind(p, g, x, at);
	p.Font(3);
	p.raw = true;
	const std::string watching = g.playing && g.spectators > 0 ? SpectatorCount(g.spectators) : std::string();
	const int watchingW = watching.empty() ? 0 : p.TextWidth(watching) + 14;
	const std::string state = g.playing ? PlayingTimeLabel(g) : TrFmt("%s of %s players", {std::to_string(g.players), std::to_string(g.maxPlayers)});
	p.Text(x + kind, at, w - kind - watchingW, 24, state, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	p.Text(x, at, w, 24, watching, pal::textDim, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	at += 24;
	if (named) {
		p.Font(2);
		p.TextWrapped(x, at + 10, w, nameH, g.name, pal::text);
		at += 10 + nameH;
	}
	if (hostH) {
		p.Font(3);
		p.Text(x, at, w, 22, TrFmt("Hosted by %s", {g.host}), pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	}
	p.raw = false;
	at = y + top + 18;
	if (lineup.shape != Lineup::Empty) PaintLineup(p, st, lineup, x, at, w);
	return h;
}

// An option with its value, and a rule that is on or worth saying that it is not.
struct Fact {
	std::string label, value, help;
};
struct Rule {
	std::string label, help;
};

struct RoomFacts {
	std::string map, mapType;
	std::vector<Fact> facts;
	std::vector<Rule> rules;
};

// From the text the host publishes, in the order of the room's "Game options" panel (mpui_paint_room.cpp).
RoomFacts FactsOf(const OnlineLobby &g)
{
	RoomFacts out;
	std::vector<std::string> published;
	std::map<std::string, std::string> pub = ParsePublishedOptions(g.optionsText, &published);
	const bool load = !g.saveName.empty();
	const bool watchOnly = g.playing || g.specOnly;
	// What does not help to choose a room stays out of its panel.
	std::set<std::string> used = {"Shared support", "Scenario", "Shared control", "Fixed speed", "Hidden civilizations"};
	const auto take = [&](const std::string &key, std::string &value) {
		used.insert(key);
		const auto it = pub.find(key);
		if (it == pub.end()) return false;
		value = it->second;
		return true;
	};
	const auto yes = [&](const char *key) {
		const auto it = pub.find(key);
		return it != pub.end() && it->second == "yes";
	};
	const auto fact = [&](const char *label, const char *key) {
		std::string v;
		if (take(key, v)) out.facts.push_back({Tr(label), v.empty() ? "—" : v, RoomOptionHelp(label)});
	};
	const auto rule = [&](const char *label, const char *key, bool inverted = false, const char *otherwise = nullptr, const char *shown = nullptr) {
		std::string v;
		if (!take(key, v)) return;
		if ((v == "yes") != inverted) out.rules.push_back({Tr(shown ? shown : label), RoomOptionHelp(label)});
		else if (otherwise) out.rules.push_back({Tr(otherwise), ""});
	};
	static const struct {
		unsigned bit;
		const char *key, *name;
	} kSites[] = {{kSiteRuins, "No ruins", "Ruins"}, {kSiteCaves, "No caves", "Caves"}, {kSiteItems, "No item sites", "Items"},
		{kSiteStrongholds, "No neutral strongholds", "Strongholds"}};
	unsigned sites = 0;
	std::string removed;
	for (const auto &site : kSites) {
		used.insert(site.key);
		if (!yes(site.key)) continue;
		sites |= site.bit;
		removed += (removed.empty() ? "" : ", ") + Tr(site.name);
	}
	const unsigned rules = (yes("Hidden civilizations") ? kRuleBlindPick : 0) | (yes("Free unit attachment") ? kRuleFreeAttach : 0) |
		(yes("Diplomacy locked") ? kRuleLockDiplomacy : 0) | (yes("Cheats") ? kRuleCheats : 0) |
		(pub.count("Respawn timers") && !yes("Respawn timers") ? kRuleNoTimers : 0) | (yes("Fixed speed") ? kRuleFixedSpeed : 0);

	std::string type, scenario;
	take("Map type", type);
	if (take("Scenario", scenario) && !scenario.empty()) out.map = Tr("Scenario: ") + scenario;
	else {
		out.map = type.empty() ? LobbyMapLabel(g) : MapTypeLabel(type);
		out.mapType = LeagueMapTypeOfText(type.empty() ? g.map : type);
	}
	fact("Size", "Map size");
	fact("Mode", "Game type");
	fact("Limit", "Limit");
	fact("Population", "Population");
	fact("Starting gold", "Starting gold");
	if (!load && pub.count("Starting gold")) {
		const int preset = MatchPreset(sites, rules, [&](int, const char *key) {
			const auto it = pub.find(key);
			return it == pub.end() ? std::string("—") : it->second;
		});
		if (preset >= 0) out.facts.push_back({Tr("Preset"), Tr(kPresets[preset].name), RoomOptionHelp("Preset")});
	}
	out.facts.push_back({Tr("Spectators"), SpectatorText(g.specLobby != 0, g.specDelay), RoomOptionHelp("Spectators")});
	if (!load && !removed.empty()) out.facts.push_back({Tr("Remove from map"), removed, RoomOptionHelp("Remove from map")});

	rule("No fog of war", "No fog", false, "Fog of war");
	rule("Explored map", "Map pre-explored", false, "Unexplored map");
	rule("Bonuses", "Disable bonuses", true);
	if (!load && !watchOnly) rule("Hide civilizations", "Hidden civilizations", false, nullptr, "Civilizations hidden");
	rule("Free unit attachment", "Free unit attachment");
	rule("Lock diplomacy", "Diplomacy locked", false, nullptr, "Diplomacy locked");
	rule("Allow cheats", "Cheats", false, nullptr, "Cheats allowed");
	std::string timers;
	if (take("Respawn timers", timers) && timers == "no") out.rules.push_back({Tr("No respawn timers"), ""});
	for (const ModOption &mo : ModOptions()) {
		std::string v;
		if (!take(mo.name, v) || mo.id == kSeasonOptionId) continue;
		const int chosen = ModOptionGet(mo, g.rules);
		if (!mo.values.empty()) out.facts.push_back({Tr(mo.name), chosen >= 0 && chosen < static_cast<int>(mo.values.size()) ? Tr(mo.values[chosen]) : v, mo.description});
		else if (v == "yes") out.rules.push_back({Tr(mo.name), mo.description});
	}
	// Options of mods this PC doesn't have, as the host wrote them.
	for (const std::string &key : published) {
		if (used.count(key)) continue;
		const std::string &v = pub[key];
		if (v == "yes") out.rules.push_back({Tr(key), ""});
		else if (v != "no") out.facts.push_back({Tr(key), v, ""});
	}
	return out;
}

// The facts from `next` on in rows of `columns`, as many as `rows` hold (all of them with 0): a long one takes the columns it needs.
// Returns where they end.
int PaintFacts(Painter &p, const State &st, const std::vector<Fact> &facts, size_t &next, int x, int y, int w, int columns, int rows)
{
	const int column = w / columns;
	int row = 0, at = 0;
	for (; next < facts.size(); next++) {
		const Fact &f = facts[next];
		p.Font(0);
		const int valueW = p.TextWidth(f.value);
		p.Font(4);
		const int need = std::max(valueW, p.CapsWidth(f.label, 1)) + 10;
		const int span = std::min(columns, std::max(1, (need + column - 1) / column));
		if (at + span > columns) {
			row++;
			at = 0;
		}
		if (rows && row >= rows) return y + rows * kStep;
		const int cx = x + at * column, cy = y + row * kStep, cw = span * column - 8;
		if (!f.help.empty()) HoverTip(p, cx, cy, cw, 42, st.mouseX, st.mouseY, f.label, f.help);
		p.TextCaps(cx, cy, cw, 18, f.label, pal::caption, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS, 1);
		p.Font(0);
		p.Text(cx, cy + 18, cw, 24, f.value, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		at += span;
	}
	return y + (row + (at ? 1 : 0)) * kStep;
}

int PaintRules(Painter &p, const State &st, const std::vector<Rule> &rules, int x, int y, int w)
{
	if (rules.empty()) return y;
	p.Font(3);
	int at = x;
	for (const Rule &r : rules) {
		const int rw = std::min(w, p.TextWidth(r.label) + 22);
		if (at + rw > x + w) {
			at = x;
			y += 34;
		}
		if (!r.help.empty()) HoverTip(p, at, y, rw, 28, st.mouseX, st.mouseY, r.label, r.help);
		p.Fill(at, y, rw, 28, pal::raised);
		p.Text(at + 11, y, rw - 22, 28, r.label, pal::body, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		at += rw + 8;
	}
	return y + 28;
}

int PaintContent(Painter &p, const State &st, const OnlineLobby &g, int x, int y, int w)
{
	const std::vector<ModRow> rows = OnlineLobbyRows(st, g, true);
	p.Font(3);
	if (rows.empty()) {
		p.Text(x, y, w, 26, "Original game", pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		return y + 26;
	}
	p.raw = true;
	// What everybody needs first.
	for (const bool required : {true, false}) {
		for (const ModRow &r : rows) {
			if ((r.kind == 2) != required) continue;
			const std::string name = required ? r.name : r.name + "  \xC2\xB7  " + (r.kind == 1 ? Tr("Maps and campaigns") : Tr("Cosmetic"));
			const int statusW = std::min(w / 2, p.TextWidth(r.status) + 2);
			p.Text(x, y, w - statusW - 12, 26, name, required ? pal::text : pal::textDim, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
			p.Text(x + w - statusW, y, statusW, 26, r.status, r.color, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
			y += 26;
		}
	}
	p.raw = false;
	return y;
}
}

namespace mpui_impl {
void PaintLobbyDetail(Painter &p, const State &st, const std::vector<int> &vis, int dx, int dy, int dw, int dh)
{
	const int mx = st.mouseX, my = st.mouseY;
	PaintGlassCard(p, dx, dy, dw, dh);
	{
		std::lock_guard<std::mutex> lock(g_chat.mx);
		g_detail.rect = p.R(dx, dy, dw, dh);
		OffsetRect(&g_detail.rect, p.ox, p.oy);
		g_detail.rectValid = true;
	}
	if (st.selected < 0 || st.selected >= static_cast<int>(vis.size())) {
		g_detail.geomOut = ListGeom();
		if (!vis.empty()) PaintEmptyThing(p, dx, dy, dw, dh, Tr("Select a room to see its details."), "battle");
		else DrawGameArtAt(p, dx + dw / 2, dy + dh / 2, 140, "battle", GameArtLook::Faded);
		return;
	}
	const OnlineLobby &g = st.lobbies[vis[st.selected]];
	const bool full = g.players >= g.maxPlayers;
	const bool same = SteamRoomContent(g, st.ownKey) != RoomContent::kOtherGameplay;
	const std::vector<OnlineMod> missing = MissingMods(st, g);
	uint64_t bytes = 0;
	for (const OnlineMod &m : missing) bytes += m.bytes;

	const bool away = RoomAway(st);
	const bool canReturn = !away && CanReturnToGame(st, g);
	const int returnRoom = canReturn && g.specLobby ? 60 : 0;
	const int viewTop = dy + 1, viewH = dh - 80 - returnRoom;
	const int x = dx + 24, w = dw - 48;
	// The last frame's end of the content: a room whose content shrank does not stay scrolled past it.
	const int scrolled = st.detailGeom.visible > 0 ? std::min(st.detail.scroll, st.detailGeom.maxScroll) : st.detail.scroll;
	int y = viewTop - scrolled;
	ClipArea view(p, dx + 1, viewTop, dw - 2, viewH);

	auto note = [&](COLORREF bar, COLORREF back, const std::string &text) {
		p.Font(3);
		const int th = p.Measure(w - 28, text);
		p.Fill(x, y, w, th + 18, back);
		p.Fill(x, y, 3, th + 18, bar);
		p.TextWrapped(x + 14, y + 9, w - 28, th + 2, text, pal::text);
		y += th + 28;
	};

	y += PaintBanner(p, st, g, x, y, w, dx + 1, dw - 2) + 4;

	if (!away && !same) {
		note(pal::bad, pal::selected,
			missing.empty() ? "Your content doesn't match the room's. The game will restart with the room's."
							: std::string(missing.size() == 1 ? Tr("You don't have the content this room needs. The game will download ")
															  : Tr("You don't have the content this room needs. The game will download these: ")) +
								std::to_string(missing.size()) + (missing.size() == 1 ? Tr(" content pack") : Tr(" content packs")) + " (" + HumanBytes(bytes) + Tr(") and restart."));
	}
	if (!g.saveName.empty()) note(pal::redText, pal::raised, Tr("Continues the saved game \"") + g.saveName + "\"");

	{
		const RoomFacts room = FactsOf(g);
		y += 10;
		// Already in this player's language, all of it.
		p.raw = true;
		size_t next = 0;
		const int thumb = room.mapType.empty() ? 0 : 124, beside = thumb ? thumb + 18 : 0;
		if (thumb) PaintLeagueMapThumb(p, x, y, thumb, room.mapType);
		p.Font(1);
		p.Text(x + beside, y - 3, w - beside, 28, room.map, pal::text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		if (thumb) PaintFacts(p, st, room.facts, next, x + beside, y + 32, w - beside, 2, 2);
		y += thumb ? thumb + 16 : 34;
		y = PaintFacts(p, st, room.facts, next, x, y, w, 3, 0) + 4;
		y = PaintRules(p, st, room.rules, x, y, w) + (room.rules.empty() ? 0 : 16);
		p.raw = false;
	}
	p.Fill(x, y, w, 1, pal::hairline);
	y = PaintContent(p, st, g, x, y + 10, w);
	view.End();

	const int total = (y + scrolled) - viewTop + 12;
	{
		ListState view = st.detail;
		view.scroll = std::min(st.detail.scroll, std::max(0, total - viewH + 12));
		ListGeom geom;
		ScrollbarPaint(p, dx + dw - 14, viewTop, viewH, total + 12, viewH, view, geom, mx, my);
		g_detail.geomOut = geom;
	}

	p.Fill(dx + 1, dy + dh - 76 - returnRoom, dw - 2, 1, pal::hairline);
	const int bx = dx + 24, bw = dw - 48, bh = 52, by = dy + dh - 64;
	if (away) {
		if (g.id == st.room.id) p.Button(bx, by, bw, bh, "Your room", kBackToRoom, 0, mx, my, true, true);
		else p.Button(bx, by, bw, bh, "Leave your room to join", kJoin, 0, mx, my, false, false);
		return;
	}
	if (canReturn) p.Button(bx, by - returnRoom, bw, bh, "Return to the game", kReturnGame, 0, mx, my, st.ready && !RejoinBusy(), true);
	// A room of the local network has no content to download: its host's content profile is checked when joining.
	const std::string label = g.kickedMe ? "You were kicked from the room" : g.playing ? "Game in progress" : full ? "Room full" : same || g.lan ? "Join" : missing.empty() ? "Restart and join" : "Download and join";
	if (TourneyLobbyWatchOnly(g)) {
		// Only its two players enter the room of a tournament match; anyone else watches it once it starts.
		if (g.playing && g.specLobby) p.Button(bx, by, bw, bh, "Watch the game", kSpectate, 0, mx, my, st.ready, true);
		else p.Button(bx, by, bw, bh, "Tournament match: watch it once it starts", kJoin, 0, mx, my, false, false);
	}
	else if (g.specOnly) {
		if (g.playing) p.Button(bx, by, bw, bh, "Watch the game", kSpectate, 0, mx, my, st.ready, true);
		else p.Button(bx, by, bw, bh, "Room full", kJoin, 0, mx, my, false, false);
	}
	else if (g.playing && g.specLobby) {
		p.Button(bx, by, bw, bh, "Watch the game", kSpectate, 0, mx, my, st.ready, !canReturn);
	}
	else if (!canReturn) {
		const bool enabled = !g.playing && !full && !g.kickedMe && (st.ready || g.lan);
		p.Button(bx, by, bw, bh, label, kJoin, 0, mx, my, enabled, true);
		if (g.password) {
			const int lx = bx + (bw - p.CapsWidth(label, 1)) / 2 - 22, ly = by + (bh - 16) / 2;
			const COLORREF c = enabled ? pal::onRed : pal::disabled;
			p.Frame(lx + 2, ly, 8, 9, c);
			p.Fill(lx, ly + 7, 12, 9, c);
			p.Fill(lx + 5, ly + 10, 2, 4, enabled ? pal::red : pal::field);
		}
	}
}
}
