// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/league.h"
#include "core/matchhistory.h"
#include "game/playerini.h"
#include "net/leagueclient_profile.h"
#include "net/patrons.h"
#include "net/steamnet.h"
#include "ui/gameline.h"
#include "ui/gamesheet.h"
#include "ui/leaguerewards.h"
#include "ui/linechart.h"
#include "ui/scrollpane.h"
#include "ui/uikit.h"

namespace profileui {

// A recorded game, with its texts already in the player's language.
struct GameRow {
	int day = 0, month = 0, year = 0, hour = 0, minute = 0;
	bool won = false, multi = false;
	// MatchLeague: a league or a cup game.
	int league = 0;
	// The civilization's number (10 or higher from a mod; MatchCivKey: kCivUnknown for every one without a name) and its name.
	int race = -1;
	// The id is the league's (LeagueCivName).
	std::string civ, civId, bestUnit;
	uint32_t durationMs = 0, kills = 0, losses = 0, produced = 0, armyMax = 0, gold = 0, food = 0, bestLevel = 0;
	uint32_t damageDealt = 0, damageTaken = 0;
	// From this computer's note of the game (MatchNote): -1 when it has none.
	int64_t goldSpent = -1, scriptKills = -1, scriptDeaths = -1;
	// A game of the public profile, from the league: of the figures it has only the kills, the deaths and the duration. The queue of a
	// ranked game ("1v1", "2v2"), the cup's name and the opponents' names are already in the player's language.
	bool remote = false;
	std::string queue, cupName, map, opponents;
	// When it was recorded, in seconds since 1970, or 0; and its numbers, when it is one of the last this computer keeps.
	int64_t at = 0;
	std::shared_ptr<const KeptGame> kept;
};

// One of the last games, for its line on the summary and its page: the league's number of it, when it has one.
struct RecentGame {
	int row = -1;
	int64_t gameId = 0, matchId = 0;
	GameLine line;
};

MatchFacts FactsOf(const GameRow &g);

// One profile, with every text already in the player's language.
struct Card {
	std::string name;
	bool active = false;
	bool readable = true;
	ProfileSummary summary;
	std::string rankName, nextRankName, favoriteCiv, favoriteUnit, bestUnit;
	// Every recorded game, newest first.
	std::vector<GameRow> games;
	// The id of the favourite civilization.
	std::string favoriteCivId;
};

enum ChartRange { kRange20, kRange50, kRangeAll };
// The lists with pages.
enum PagedList { kListHistory, kListCivs, kListRivals, kListCups, kListSeasons, kLists };

// The public profile: any player's statistics, from the league server, of their league and cup games only. The screen shows them with
// its own cards: the one card of `cards` holds the name, the totals and the last games, and `me` the standing and the trophies.
struct PublicCiv {
	int race = kCivUnknown;
	std::string name, id;
	MatchCivRecord record;
};
struct PublicProfile {
	bool on = false;
	uint64_t id = 0;
	LeagueProfileState state = LeagueProfileState::None;
	LeagueFrame frame, title;
	// Every civilization, and each one, the most games first.
	MatchCivRecord all;
	std::vector<PublicCiv> civs;
};

struct View {
	std::vector<Card> cards;
	int selected = -1;
	int scroll = 0;
	ui::ScrollDrag bar;
	int mouseX = -10000, mouseY = -10000;
	// Steam is the identity of the computer, so its avatar and laurel go only on the profile in use.
	std::shared_ptr<const OnlineAvatar> avatar;
	PatronInfo patron;
	LeagueBadge badge;
	ClanMark clan;
	// The league account of the player in use: its standing, its rewards and the frame and title it wears.
	bool linked = false, meLoaded = false;
	LeagueMe me;
	LeagueNameMarks marks;
	// The last games, the newest first.
	std::vector<RecentGame> recent;
	// Who the player has met the most in the league, whoever is looking first when they are among them.
	bool rivalsKnown = false, rivalMe = false;
	std::vector<LeagueProfileRival> rivals;
	// The league account's dialog is open over the screen.
	bool leagueOpen = false;
	// The tab shown: the player's games (kTabGeneral) or their league (kTabLeague), which only the player in use has.
	int tab = 0;
	// The ranks of the game's constants, which spread the colours of the ranks.
	int rankCount = 0;
	int metric = kMetricKills, chartMode = kModeAll, chartRange = kRange50;
	int outcome = kOutcomeAll;
	int pages[kLists] = {};
	// What the two charts show closer.
	ui::ChartView evolution, glory;
	// The civilization of the civilizations tab (kCivAll for every one).
	int civ = kCivAll;
	// The league tab's chart of Glory: the queues hidden (bit 0 the duel, bit 1 the pairs) and its window (7 days, 30 days, the season).
	int gloryHidden = 0, gloryRange = 2;
	int todayYear = 0, todayMonth = 0, todayDay = 0;
	// The size of the screen last painted, in its design units (ScreenViewFor): the layout, and so the scrolls, follow it.
	int screenW = 1920, screenH = 1080;
	// The league dialog's body and the league tab's lists, when they hold more than their room.
	ui::PaneScrolls panes;
	PublicProfile pub;
};

enum Action {
	kActNone = 0, kActPick, kActUse, kActBack, kActPatron, kActMetric, kActChartMode, kActChartRange, kActOutcome, kActGame,
	kActLeague, kActLeagueClose, kActLeagueLink, kActLeagueOpen, kActLeagueCancel, kActLeagueUnlink, kActLeagueBadge,
	kActLeagueFrame, kActLeagueTitle, kActLeagueMark, kActTab, kActCiv, kActGloryQueue, kActGloryRange, kActRival,
	// A page of a list: the list times kPagesOf and the page. And a press on the plot of a chart, the evolution's (0) or the Glory's (1).
	kActPage, kActPlot,
};

constexpr int kPagesOf = 100000;
constexpr int kTabGeneral = 0, kTabLeague = 1, kTabCivs = 2, kTabHistory = 3;

constexpr int kBarList = 0;
constexpr int kPaneLeagueDialog = ui::kPaneIdBase;

// The player goes with the Steam account, so the list is left only for installs that still keep several from before.
inline bool ShowsList(const View &v) { return v.cards.size() > 1; }
inline bool SelectedIsActive(const View &v) { return v.selected >= 0 && v.selected < static_cast<int>(v.cards.size()) && v.cards[v.selected].active; }
inline int ShownTab(const View &v)
{
	if (v.tab == kTabCivs || (v.tab == kTabHistory && !v.pub.on)) return v.tab;
	return v.tab == kTabLeague && (SelectedIsActive(v) || v.pub.on) ? kTabLeague : kTabGeneral;
}
// The chart's modes (MatchMode) and metrics (MatchMetric) in the order of their buttons: the public profile has only league and cup
// games, and of each one only the kills, the deaths and the duration.
std::vector<int> ChartModes(const View &v);
std::vector<int> ChartMetrics(const View &v);
// The civilization shown in the civilizations tab is one the selected card has.
bool CivKnown(const View &v, int race);
const Card *SelectedCard(const View &v);
// How many rows of the list fit; the controller scrolls by rows.
int ListRows(const View &v);

// The part of each chart that there is, for a drag over it (ui::ChartRelease): the evolution's in games, the Glory's in ms.
ui::ChartSpan EvolutionLimits(const View &v);
ui::ChartSpan GloryLimits(const View &v);
constexpr int64_t kGloryMinSpan = 86400000;
// "Ranked", "Single player", in the player's language.
std::string GameModeText(const GameRow &g);
// What is known of a game without its numbers: a label and its value.
std::vector<GameSheet::Fact> GameFacts(const GameRow &g);

void PaintProfileScreen(ui::Painter &p, const View &v);

}
