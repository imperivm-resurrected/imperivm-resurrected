// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "ui/gameart.h"
#include "ui/mpui_quick.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_set>
#include <vector>

#include "core/clanwar.h"
#include "i18n/tr.h"
#include "net/leagueclient_tourney.h"
#include "net/patrons.h"
#include "net/rejoin.h"
#include "ui/fullscreen.h"
#include "ui/hovertip.h"
#include "ui/leagueui.h"
#include "ui/mpui_clans_kit.h"
#include "ui/mpui_internal.h"
#include "ui/mpui_menus.h"
#include "ui/mpui_ranked_kit.h"
#include "ui/mpui_tourney.h"
#include "ui/mpui_tourney_kit.h"
#include "ui/profileui.h"

namespace mpui_impl {
namespace {

using namespace clans_kit;

const int kFindW = 680, kRowH = 48, kFindRows = 10, kNewsW = 440, kNewsRowH = 62, kNewsRows = 8;

// A row of either: how it is drawn, and what it does.
struct QuickRow {
	std::string title, sub, kind;
	// Its picture: an emblem, a player's face, or a picture of the game.
	std::string emblem;
	uint64_t face = 0;
	const char *art = nullptr;
	std::function<void()> go;
};

std::wstring Wide(const std::string &s)
{
	std::wstring out(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0)), L'\0');
	if (!out.empty()) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], static_cast<int>(out.size()));
	return out;
}

// What is looked for within a text, whatever its capitals and accents: 0 at its start, 1 at the start of a word, 2 inside one; -1 when it is not.
struct Finder {
	std::wstring part;
	int In(const std::string &text) const
	{
		if (part.empty()) return 0;
		const std::wstring w = Wide(text);
		if (w.empty()) return -1;
		const int at = FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC, w.data(), static_cast<int>(w.size()),
			part.data(), static_cast<int>(part.size()), nullptr, nullptr, nullptr, 0);
		return at < 0 ? -1 : at == 0 ? 0 : w[static_cast<size_t>(at) - 1] == L' ' || w[static_cast<size_t>(at) - 1] == L'[' ? 1 : 2;
	}
};

void GoClanTab(int tab)
{
	DoAction(kClanAct, kClMine);
	g_s.clans.tab = tab;
}

std::vector<QuickRow> Places(const State &st)
{
	const auto act = [](int action, int arg = 0) { return [action, arg] { DoAction(action, arg); }; };
	const bool in = st.clans.view && st.clans.view->mine.clan.Present();
	std::vector<QuickRow> rows;
	const auto add = [&](const char *title, const char *of, const char *art, std::function<void()> go) {
		QuickRow r;
		r.title = Tr(title);
		if (of) r.sub = Tr(of);
		r.art = art;
		r.go = std::move(go);
		rows.push_back(std::move(r));
	};
	add("Rooms", nullptr, "tavern", act(kListView));
	if (!RoomAway(st)) add("Create a room", "Rooms", "barracks", act(kCreate));
	add("Ranked", nullptr, "arena", act(kRanked));
	add("Full leaderboard", "Ranked", "throne", [] { DoAction(kRanked, 0); RankedAction(kRkBoard); });
	add("Your games", "Ranked", "battle", [] { DoAction(kRanked, 0); RankedAction(kRkHistory); });
	add("Tournaments", nullptr, "gladiator", act(kTourney, kTourneyShowArg));
	add("Ladder of the clans", "Clans", "defence", act(kClanAct, kClLadder));
	if (in) {
		add("My clan", "Clans", "wolf", [] { GoClanTab(kTabFront); });
		add("Errands of the week", "My clan", "scroll", [] { GoClanTab(kTabErrands); });
		add("Levels of the clan", "My clan", "eagle", [] { GoClanTab(kTabLevels); });
	}
	add("The war for the provinces", "Clans", "campaign", act(kClanAct, kClWar));
	return rows;
}

std::vector<QuickRow> Find(const State &st)
{
	const Finder f = {Wide(st.quick.text)};
	std::vector<std::pair<int, QuickRow>> found;
	// The better the match the higher, and with the same one the places go first, then rooms, clans, tournaments and players.
	const auto add = [&](int rank, int group, QuickRow r) {
		if (rank >= 0) found.push_back({rank * 10 + group, std::move(r)});
	};
	for (QuickRow &r : Places(st)) {
		const int rank = f.In(r.title);
		add(rank, 0, std::move(r));
	}
	if (!f.part.empty()) {
		for (const OnlineLobby &g : st.lobbies) {
			QuickRow r;
			r.title = g.name;
			r.sub = g.host;
			r.kind = Tr("Room");
			r.art = "tavern";
			r.go = [id = g.id] { MenuShowRoom(id); };
			const int rank = f.In(g.name);
			add(rank, 1, std::move(r));
		}
		const auto clans = st.clans.view ? st.clans.view : ClansState();
		std::unordered_set<int> clansIn;
		const auto clan = [&](const ClanMark &c) {
			if (!c.Shown() || !clansIn.insert(c.id).second) return;
			QuickRow r;
			r.title = c.name;
			r.sub = "[" + c.tag + "]";
			r.kind = Tr("Clan");
			r.emblem = c.emblem;
			r.go = [id = c.id] { ClansOpen(id); };
			const int name = f.In(c.name), tag = f.In(c.tag);
			add(name < 0 ? tag : tag < 0 ? name : std::min(name, tag), 2, std::move(r));
		};
		clan(clans->mine.clan.row);
		for (const ClanRow &c : clans->board.rows) clan(c);
		for (const WarClan &c : clans->war.clans) clan(c);
		const TourneyListsView cups = LeagueTourneyLists();
		for (const auto *list : {&cups.live, &cups.open, &cups.finished}) {
			for (const TourneySummary &t : *list) {
				QuickRow r;
				r.title = t.name;
				r.kind = Tr("Tournament");
				r.art = "gladiator";
				r.go = [slug = t.slug] { TourneyShowPage(slug); };
				const int rank = f.In(t.name);
				add(rank, 3, std::move(r));
			}
		}
		std::unordered_set<uint64_t> people;
		const auto player = [&](uint64_t id, const std::string &name, const std::string &sub) {
			if ((id >> 32) != 0x01100001ULL || name.empty() || !people.insert(id).second) return;
			const int rank = f.In(name);
			if (rank < 0) return;
			QuickRow r;
			r.title = name;
			r.sub = sub.empty() ? PlayerClanOf(id).name : sub;
			r.kind = Tr("Player");
			r.face = id;
			r.go = [id, name] { ProfileUiOpenPublic(id, name); };
			add(rank, 4, std::move(r));
		};
		for (const OnlineLobby &g : st.lobbies) {
			for (size_t i = 0; i < g.playerIds.size() && i < g.playerNames.size(); i++) player(g.playerIds[i], g.playerNames[i], TrFmt("In %s", {g.name}));
		}
		for (const SteamFriendInfo &k : SteamFriendsInfo()) player(k.id, k.name, std::string());
		for (const auto *rows : {&st.ranked.view.top.rows, &st.ranked.view.page.rows, &st.ranked.view.around.rows}) {
			for (const LeagueBoardRow &k : *rows) player(IdOf(k.steamId), k.name, std::string());
		}
		for (const ClanPage *page : {&clans->mine.clan, &clans->page}) {
			for (const ClanMember &m : page->members) player(IdOf(m.steamId), m.name, page->row.name);
		}
	}
	std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
	std::vector<QuickRow> rows;
	// Two letters are enough to ask the ladder for the clans that are not among those read.
	const bool ask = f.part.size() >= 2;
	const size_t most = kFindRows - (ask ? 1 : 0);
	for (size_t i = 0; i < found.size() && i < most; i++) rows.push_back(std::move(found[i].second));
	if (ask) {
		QuickRow r;
		r.title = TrFmt("Look for \"%s\" among all the clans", {st.quick.text});
		r.art = "defence";
		r.go = [text = st.quick.text] {
			DoAction(kClanAct, kClLadder);
			g_s.clans.search = ClanSearchTyped(text);
			ClansFieldEdited(kClanSearchField);
		};
		rows.push_back(std::move(r));
	}
	return rows;
}

std::vector<QuickRow> News(const State &st)
{
	std::vector<QuickRow> rows;
	const int64_t now = LeagueServerNowMs();
	const auto add = [&](const std::string &title, const std::string &sub, const char *art, const std::string &emblem, std::function<void()> go) {
		QuickRow r;
		r.title = title;
		r.sub = sub;
		r.art = art;
		r.emblem = emblem;
		r.go = std::move(go);
		rows.push_back(std::move(r));
	};
	const auto cups = [] { DoAction(kTourney, kTourneyShowArg); };
	const auto mineView = LeagueTourneyMine();
	const TourneyMine &mine = mineView->mine;
	if (mine.next.present && mine.next.hasOpponent) {
		add(TrFmt("Your match of %s", {mine.next.name}), mine.next.opponent.name.empty() ? std::string() : TrFmt("Against %s", {mine.next.opponent.name}), "battle", std::string(), cups);
	}
	if (mine.checkin.present && !mine.checkin.checkedIn && mine.checkin.closesAt > now) {
		add(TrFmt("Confirm that you play %s", {mine.checkin.name}), TrFmt("%s left", {ClanTimeText(mine.checkin.closesAt - now)}), "gladiator", std::string(),
			[slug = mine.checkin.slug] { TourneyShowPage(slug); });
	}
	for (const TourneyInvite &i : mine.invites) {
		add(TrFmt("%s wants you in their team", {i.from.name}), i.name, "gladiator", std::string(), [slug = i.slug] { TourneyShowPage(slug); });
	}
	for (const LeaguePartyInvite &i : LeagueDuoState().invites) {
		add(TrFmt("%s invites you to a duo", {i.fromName}), Tr("Ranked"), "arena", std::string(), [] {
			DoAction(kRanked, 0);
			RankedAction(kRkQueueTeam);
		});
	}
	const auto view = st.clans.view ? st.clans.view : ClansState();
	const ClanMine &clan = view->mine;
	const ClanCounts waiting = ClanWaiting();
	const auto myClan = [] { DoAction(kClanAct, kClMine); };
	if (!view->mineLoaded) {
		if (waiting.invites) add(TrFmt("Clans that invite you: %s", {std::to_string(waiting.invites)}), std::string(), "defence", std::string(), [] { DoAction(kClanAct, kClShow); });
		if (waiting.requests) add(TrFmt("They ask to join your clan: %s", {std::to_string(waiting.requests)}), std::string(), "legionary", std::string(), myClan);
		if (waiting.challenges) add(TrFmt("Challenges without an answer: %s", {std::to_string(waiting.challenges)}), std::string(), "battle", std::string(), myClan);
		return rows;
	}
	const std::string me = std::to_string(SteamOwnId());
	for (const ClanChallenge &c : clan.challenges) {
		if (c.done) continue;
		const std::string place = c.War() ? Tr(WarProvinces()[c.province].name) : std::string();
		if (c.War() && c.on) {
			const ClanChallenge::Person *person = c.Of(me);
			if (c.counted) add(TrFmt("Battle for %s", {place}), Tr("Go to the battle"), nullptr, c.rival.emblem, myClan);
			else if (now >= c.playAt - kWarMeet && !(person && person->here)) add(TrFmt("Battle for %s", {place}), Tr("Confirm that you are here"), nullptr, c.rival.emblem, myClan);
			else if (!person || person->going < 0) add(TrFmt("Battle for %s", {place}), mpui_tourney_impl::WhenText(c.playAt), nullptr, c.rival.emblem, myClan);
		}
		else if (!c.on && !c.sent && clan.Runs()) {
			add(c.War() ? TrFmt("%s attacks %s", {c.rival.name, place}) : TrFmt("%s challenges you", {c.rival.name}),
				c.endsAt > now ? TrFmt("%s to answer", {ClanTimeText(c.endsAt - now)}) : std::string(), nullptr, c.rival.emblem, myClan);
		}
	}
	if (clan.Runs()) {
		for (const ClanAsker &a : clan.requests) {
			add(TrFmt("%s asks to join", {a.name.empty() ? Tr("Player") : a.name}), clan.clan.row.name, nullptr, std::string(), myClan);
			rows.back().face = IdOf(a.steamId);
		}
	}
	for (const ClanInvite &i : clan.invites) {
		add(TrFmt("%s invites you", {i.clan.name}), i.from, nullptr, i.clan.emblem, [id = i.clan.id] { ClansOpen(id); });
	}
	return rows;
}

std::vector<QuickRow> RowsOf(const State &st)
{
	std::vector<QuickRow> rows = st.quick.open == kQuickFind ? Find(st) : News(st);
	const size_t most = st.quick.open == kQuickFind ? kFindRows : kNewsRows;
	if (rows.size() > most) rows.resize(most);
	return rows;
}

void Close()
{
	g_s.quick = QuickScreen();
	if (g_s.focus == kQuickField) g_s.focus = kNoField;
}

// Only over the lobby's own screens, with nothing else open.
bool CanOpen()
{
	return (!g_s.game.active || RoomAway(g_s)) && !g_s.dropOpen && !g_s.searching && !g_s.connecting && !g_s.passPrompt && !g_s.syncConfirm && !g_s.syncPhase && !g_s.recoverAsk &&
		!g_s.setupDialog && !LinkOfferShown(g_s) && !g_s.ranked.resultOpen && !g_s.ranked.ceremonyOpen && !RejoinClientActive() && !g_s.clans.dialog && !g_s.clans.editing && !(g_s.room.id && !RoomAway(g_s));
}

void PaintPicture(Painter &p, const QuickRow &r, int x, int y, int size)
{
	if (r.face) PaintPlayerAvatar(p, x, y, size, r.face, r.title);
	else if (!r.emblem.empty()) DrawClanEmblem(p, x + (size - ClanEmblemWidth(size)) / 2, y, size, r.emblem);
	else if (r.art) DrawGameArtAt(p, x + size / 2, y + size / 2, size, r.art);
}

void PaintQuickRow(Painter &p, const State &st, const QuickRow &r, int i, int x, int y, int w, int h)
{
	const bool hot = p.Hover(x, y, w, h, st.mouseX, st.mouseY), on = st.quick.open == kQuickFind && st.quick.row == i;
	if (hot || on) p.Fill(x, y, w, h, pal::raised);
	if (on) p.Fill(x, y, 3, h, pal::red);
	p.AddHit(x, y, w, h, kQuickAct, kQkRow + i);
	const int size = h * 72 / 100, tx = x + 20 + size + 14;
	PaintPicture(p, r, x + 20, y + (h - size) / 2, size);
	int right = x + w - 20;
	if (!r.kind.empty()) {
		p.Font(3);
		p.raw = true;
		const int kw = p.TextWidth(r.kind) + 4;
		p.raw = false;
		RawText(p, right - kw, y, kw, h, r.kind, pal::caption, kRight);
		right -= kw + 14;
	}
	const bool two = !r.sub.empty();
	Body(p, 16, true);
	RawText(p, tx, two ? y + h / 2 - 21 : y, right - tx, two ? 22 : h, r.title, pal::text);
	if (!two) return;
	p.Font(3);
	RawText(p, tx, y + h / 2 + 1, right - tx, 18, r.sub, pal::textDim);
}

}

void QuickAction(int arg)
{
	if (arg == kQkClose) {
		Close();
		return;
	}
	if (arg == kQkFind || arg == kQkNews) {
		const int what = arg == kQkFind ? kQuickFind : kQuickNews;
		const bool same = g_s.quick.open == what;
		Close();
		if (same || !CanOpen()) return;
		g_s.quick.open = what;
		if (what == kQuickFind) FocusField(kQuickField);
		// The clans' tab reads them by itself, and watches the page it shows.
		else if (g_s.view != kViewClans) ClansWatch(ClansWatched());
		return;
	}
	const std::vector<QuickRow> rows = RowsOf(g_s);
	const size_t i = static_cast<size_t>(arg - kQkRow);
	if (i >= rows.size()) return;
	Close();
	if (rows[i].go) rows[i].go();
}

bool QuickKey(WPARAM key, bool ctrl)
{
	if (ctrl && key == 'K') {
		QuickAction(kQkFind);
		return true;
	}
	if (!g_s.quick.open) return false;
	const int n = static_cast<int>(RowsOf(g_s).size());
	if (key == VK_ESCAPE) Close();
	else if (key == VK_RETURN) QuickAction(kQkRow + g_s.quick.row);
	else if (key == VK_UP || key == VK_DOWN) g_s.quick.row = n ? (g_s.quick.row + (key == VK_UP ? n - 1 : 1)) % n : 0;
	// The rest is the field's; the notices have none.
	else return g_s.quick.open != kQuickFind;
	return true;
}

void QuickFrame()
{
	if (g_s.quick.open && !CanOpen()) Close();
}

void QuickEdited() { g_s.quick.row = 0; }

int PaintQuickButtons(Painter &p, const State &st, int right, int y, int room)
{
	const int side = kHeaderButtonH, both = 2 * side + kQuickGap;
	if (room < side) return right;
	const auto button = [&](int x, bool on, int arg) {
		const bool hot = p.Hover(x, y, side, side, st.mouseX, st.mouseY);
		p.Well(x, y, side, side, hot || on);
		p.AddHit(x, y, side, side, kQuickAct, arg);
		return hot || on ? pal::text : pal::textDim;
	};
	int x = right - side;
	const COLORREF ink = button(x, st.quick.open == kQuickNews, kQkNews);
	static const std::vector<Stroke> bell = {{5, 14.5f, 5, 9}, {5, 9, 6.4f, 5.6f}, {6.4f, 5.6f, 10, 4}, {10, 4, 13.6f, 5.6f}, {13.6f, 5.6f, 15, 9}, {15, 9, 15, 14.5f}, {3, 14.5f, 17, 14.5f}, {10, 2, 10, 4}, {8.4f, 17.4f, 11.6f, 17.4f}};
	PaintStrokes(p, x + (side - 20) / 2, y + (side - 20) / 2, 20, bell, 1.8f, ink);
	const int news = static_cast<int>(News(st).size());
	if (news) {
		const std::string count = news > 9 ? "9+" : std::to_string(news);
		const int cw = news > 9 ? 24 : 18;
		p.Ellipse(x + side - cw + 5, y - 6, cw, 18, pal::red);
		p.Font(4);
		RawText(p, x + side - cw + 5, y - 6, cw, 18, count, pal::onRed, kMiddle);
	}
	HoverTip(p, x, y, side, side, st.mouseX, st.mouseY, std::string(), Tr("Notices"));
	if (room < both) return x;
	x -= side + kQuickGap;
	const COLORREF look = button(x, st.quick.open == kQuickFind, kQkFind);
	static const std::vector<Stroke> glass = [] {
		std::vector<Stroke> k = {{12.9f, 12.9f, 17.4f, 17.4f}};
		for (int i = 0; i < 20; i++) {
			const float a = i * 0.31415927f, b = a + 0.31415927f;
			k.push_back({8.4f + 6 * std::cos(a), 8.4f + 6 * std::sin(a), 8.4f + 6 * std::cos(b), 8.4f + 6 * std::sin(b)});
		}
		return k;
	}();
	PaintStrokes(p, x + (side - 20) / 2, y + (side - 20) / 2, 20, glass, 1.9f, look);
	HoverTip(p, x, y, side, side, st.mouseX, st.mouseY, Tr("Search"), ControlKey{'K', kKeyCtrl});
	return x;
}

void PaintQuick(Painter &p, const State &st)
{
	if (!st.quick.open) return;
	const std::vector<QuickRow> rows = RowsOf(st);
	const int n = static_cast<int>(rows.size());
	const ScreenLayout l = ScreenLayoutFor(st.viewW, st.viewH);
	p.hits->clear();
	if (p.panes) p.panes->clear();
	p.noHover = false;
	p.AddHit(0, 0, st.viewW, st.viewH, kQuickAct, kQkClose);
	const auto card = [&](int x, int y, int w, int h) {
		p.Fill(x + 6, y + 6, w, h, pal::shadow);
		p.Fill(x, y, w, h, pal::panel);
		p.Frame(x, y, w, h, pal::edge);
		p.AddHit(x, y, w, h, -1, 0);
	};
	if (st.quick.open == kQuickFind) {
		const int w = std::min(kFindW, st.viewW - 40), h = 16 + 48 + 12 + n * kRowH + (n ? 10 : 0), x = (st.viewW - w) / 2, y = std::max(20, std::min(140, (st.viewH - 16 - 48 - 22 - kFindRows * kRowH) / 2));
		PaintVeil(p, 0, 0, st.viewW, st.viewH, pal::bg, 120);
		card(x, y, w, h);
		PaintField(p, st, x + 16, y + 16, w - 32, 48, st.quick.text, "", st.focus == kQuickField, kFieldQuick);
		if (st.quick.text.empty()) {
			p.Font(3);
			RawText(p, x + 30, y + 16, w - 60, 48, Tr("Players, clans, rooms, tournaments..."), pal::caption);
		}
		for (int i = 0; i < n; i++) PaintQuickRow(p, st, rows[static_cast<size_t>(i)], i, x + 1, y + 76 + i * kRowH, w - 2, kRowH);
		return;
	}
	const int w = std::min(kNewsW, st.viewW - 40), h = 50 + (n ? n * kNewsRowH : 96), x = l.w - l.margin - w, y = l.margin + kHeaderButtonH + 10;
	card(x, y, w, h);
	Heading(p, x, y, w, Tr("Notices"));
	if (!n) Empty(p, x + 24, y + 50, w - 48, 96, "Nothing waits for you.");
	for (int i = 0; i < n; i++) PaintQuickRow(p, st, rows[static_cast<size_t>(i)], i, x + 1, y + 50 + i * kNewsRowH, w - 2, kNewsRowH);
}

}
