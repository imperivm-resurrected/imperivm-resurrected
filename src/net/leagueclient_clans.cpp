// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "net/leagueclient_clans.h"
#include "core/guard.h"
#include "core/json.h"
#include "core/log.h"
#include "i18n/tr.h"
#include "net/leagueclient_internal.h"
#include "net/patrons.h"
#include "net/steamnet.h"

using namespace leagueclient_impl;

namespace {

// The server keeps the ladder two minutes and a clan's page one: asking sooner brings the same.
const DWORD kKeepMs = 120000, kMissingMs = 600000;
const DWORD kFirstRetryMs = 15000, kRetryCapMs = 600000;
const int kBoardPage = 50;

// When something was last read, and the wait after reads that failed.
struct Pace {
	DWORD at = 0, wait = 0;
	int fails = 0;
	bool reading = false;
	bool Due(bool have) const
	{
		if (reading) return false;
		const DWORD age = GetTickCount() - at;
		return !at || (fails ? age >= wait : !have || age >= kKeepMs);
	}
	void Done(const HttpReply &r, bool ok)
	{
		reading = false;
		at = std::max<DWORD>(1, GetTickCount());
		fails = ok ? 0 : fails + 1;
		wait = ok ? 0 : RetryDelayMs(r, fails, 0, kFirstRetryMs, kRetryCapMs);
	}
};

std::mutex g_mx;
std::shared_ptr<const ClansView> g_view = std::make_shared<const ClansView>();
Pace g_mine, g_board, g_page;
DWORD g_missingAt = 0;
// Changes with every request of the player and with each search, so that an answer to what was asked before is not shown.
unsigned g_mineGen = 1, g_boardGen = 1;
std::string g_steamId;
ClanCounts g_counts;
std::vector<ClanAnswer> g_answers;
std::vector<LeagueDuoNotice> g_notices;

// Under g_mx.
void Notice(const std::string &text, bool bad = false)
{
	if (g_notices.size() >= 8) g_notices.erase(g_notices.begin());
	g_notices.push_back({text, bad});
}

// Under g_mx: the player's clan as it is now, beside their name too.
void SetMine(const ClanMine &mine)
{
	ClanMark mark = mine.clan.row;
	mark.role = mine.role;
	PlayerClanSet(SteamOwnId(), mark);
	g_counts = ClanCounts();
	g_counts.invites = static_cast<int>(mine.invites.size());
	if (mine.Runs()) {
		g_counts.requests = static_cast<int>(mine.requests.size());
		g_counts.challenges = static_cast<int>(std::count_if(mine.challenges.begin(), mine.challenges.end(), [](const ClanChallenge &c) { return !c.sent && !c.on && !c.done; }));
	}
	ChangeView(g_view, [&](ClansView &v) {
		v.mineLoaded = true;
		v.mineFailed = false;
		v.mine = mine;
		// The server's ladder can be minutes old: the player's own row is as they left it.
		for (ClanRow &r : v.board.rows) {
			if (mine.clan.Present() && r.id == mine.clan.row.id) r = mine.clan.row;
		}
		if (v.pageId && v.pageId == mine.clan.row.id) v.page = mine.clan;
	});
}

std::string RefusalText(const HttpReply &r, const Json &j)
{
	if (r.failure == "not linked" || r.status == 401) return Tr("Link your league account to be in a clan.");
	if (!r.status) return Tr(FailureText(r));
	const LeagueError e = LeagueParseError(j);
	const ClanRefusal refusal = ClanRefusalOf(e.code);
	if (e.code == "in_clan" && (e.steamId.empty() || e.steamId == OwnId())) return Tr("You are already in a clan.");
	if (refusal.text) {
		if (refusal.arg == ClanRefusal::Time) return TrFmt(refusal.text, {ClanTimeText(e.until - LeagueServerNowMs())});
		return refusal.arg == ClanRefusal::Max ? TrFmt(refusal.text, {std::to_string(e.max)}) : Tr(refusal.text);
	}
	if (r.status == 429) return Tr("Too many requests: wait a few seconds and try again.");
	return Tr(FailureText(r));
}

void MineThread(unsigned gen)
{
	const HttpReply r = Http("GET", "/v1/clans/mine", "", true);
	Json j;
	ClanMine mine;
	const bool ok = r.Ok() && Json::Parse(r.body, j) && ParseClanMine(j, mine);
	if (!ok) LogD("league", "clans: the player's own could not be read (%s)", r.Describe().c_str());
	std::lock_guard<std::mutex> lock(g_mx);
	g_mine.Done(r, ok);
	if (gen != g_mineGen) return;
	if (ok) SetMine(mine);
	else ChangeView(g_view, [](ClansView &v) { v.mineFailed = true; });
}

void BoardThread(unsigned gen, std::string query, int offset)
{
	const std::string path = "/v1/clans?limit=" + std::to_string(kBoardPage) + (offset ? "&offset=" + std::to_string(offset) : std::string()) +
		(query.empty() ? std::string() : "&q=" + UrlEncode(query));
	const HttpReply r = Http("GET", path, "", false);
	Json j;
	ClanBoard board;
	const bool ok = r.Ok() && Json::Parse(r.body, j) && ParseClanBoard(j, board);
	if (!ok) LogD("league", "clans: the ladder could not be read (%s)", r.Describe().c_str());
	std::lock_guard<std::mutex> lock(g_mx);
	g_board.Done(r, ok);
	if (r.status == 404) g_missingAt = std::max<DWORD>(1, GetTickCount());
	const bool shown = gen == g_boardGen;
	if (!shown) g_board.at = 0;
	ChangeView(g_view, [&](ClansView &v) {
		v.missing = r.status == 404;
		v.boardLoading = false;
		if (!shown) return;
		v.boardFailed = !ok;
		if (!ok) return;
		v.boardLoaded = true;
		if (!offset) v.board = board;
		else {
			// A clan that moved between two reads could come twice.
			for (const ClanRow &row : board.rows) {
				if (std::none_of(v.board.rows.begin(), v.board.rows.end(), [&](const ClanRow &o) { return o.id == row.id; })) v.board.rows.push_back(row);
			}
			v.board.total = board.rows.empty() ? static_cast<int>(v.board.rows.size()) : board.total;
		}
		for (ClanRow &row : v.board.rows) {
			if (v.mine.clan.Present() && row.id == v.mine.clan.row.id) {
				const int place = row.place;
				row = v.mine.clan.row;
				row.place = place;
			}
		}
	});
}

void PageThread(int id)
{
	const HttpReply r = Http("GET", "/v1/clans/" + std::to_string(id), "", false);
	Json j;
	ClanPage page;
	const bool ok = r.Ok() && Json::Parse(r.body, j) && ParseClanPage(j, page);
	std::lock_guard<std::mutex> lock(g_mx);
	g_page.Done(r, ok || r.status == 404);
	if (g_view->pageId != id) return;
	ChangeView(g_view, [&](ClansView &v) {
		v.pageLoading = false;
		v.pageGone = r.status == 404;
		v.pageFailed = !ok && !v.pageGone;
		if (ok) v.page = page;
	});
}

std::string DoneText(const ClanAsk &a, const Json &j)
{
	const bool joined = j.GetBool("joined");
	switch (a.op) {
	case ClanOp::Join: return TrFmt(joined ? "You are now in %s." : "%s has your request.", {a.about});
	case ClanOp::Accept: return TrFmt("You are now in %s.", {a.about});
	case ClanOp::Invite: return TrFmt(joined ? "%s is now in the clan." : "Invitation sent to %s.", {a.about});
	case ClanOp::Challenge: return TrFmt("Challenge sent to %s.", {a.about});
	case ClanOp::Report: return Tr("Thank you: the league's team will look at it.");
	default: return std::string();
	}
}

void AskThread(ClanAsk a)
{
	const ClanCall call = ClanCallOf(a);
	const HttpReply r = Http(call.method, call.path, call.body, true);
	Json j;
	const bool parsed = !r.body.empty() && Json::Parse(r.body, j);
	ClanMine mine;
	const bool read = r.Ok() && parsed && ParseClanMine(j, mine);
	std::lock_guard<std::mutex> lock(g_mx);
	g_mineGen++;
	ChangeView(g_view, [](ClansView &v) { v.busy = false; });
	g_answers.push_back({a.op, r.Ok()});
	if (!r.Ok()) {
		LogW("league", "clans: %s %s refused (%s)", call.method, call.path.c_str(), r.Describe().c_str());
		Notice(RefusalText(r, j), true);
		// What the screen shows is no longer so.
		if (r.status == 404 || r.status == 409 || r.status == 403) g_mine.at = 0;
		return;
	}
	LogI("league", "clans: %s %s done", call.method, call.path.c_str());
	if (read) {
		SetMine(mine);
		g_mine.at = std::max<DWORD>(1, GetTickCount());
	}
	const std::string text = DoneText(a, j);
	if (!text.empty()) Notice(text);
}

}

namespace leagueclient_impl {

void ClansTick(bool linked)
{
	const std::string id = linked ? OwnId() : std::string();
	std::lock_guard<std::mutex> lock(g_mx);
	if (id == g_steamId) return;
	g_steamId = id;
	g_mineGen++;
	g_mine.at = 0;
	g_mine.fails = 0;
	g_counts = ClanCounts();
	ChangeView(g_view, [](ClansView &v) {
		v.mine = ClanMine();
		v.mineLoaded = v.mineFailed = false;
	});
}

void ClansCounted(const ClanCounts &now)
{
	std::lock_guard<std::mutex> lock(g_mx);
	const ClanCounts was = g_counts;
	if (was.invites != now.invites || was.requests != now.requests || was.challenges != now.challenges) g_mine.at = 0;
	g_counts = now;
	if (now.invites > was.invites) Notice(Tr("A clan invites you. Answer in Multiplayer, Clans."));
	if (now.requests > was.requests) Notice(Tr("A player asks to join your clan. Answer in Multiplayer, Clans."));
	if (now.challenges > was.challenges) Notice(Tr("Another clan challenges yours. Answer in Multiplayer, Clans."));
}

}

std::shared_ptr<const ClansView> ClansState()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return g_view;
}

void ClansWatch(bool board, int page)
{
	const bool linked = LeagueLinked();
	std::lock_guard<std::mutex> lock(g_mx);
	if (page != g_view->pageId) {
		g_page = Pace();
		ChangeView(g_view, [&](ClansView &v) {
			v.pageId = page;
			v.page = ClanPage();
			v.pageLoading = v.pageFailed = v.pageGone = false;
			// What the ladder says of it shows until its page comes.
			for (const ClanRow &r : v.board.rows) {
				if (r.id == page) v.page.row = r;
			}
			if (page && page == v.mine.clan.row.id) v.page = v.mine.clan;
		});
	}
	if (g_view->missing && GetTickCount() - g_missingAt < kMissingMs) return;
	if (PlayerAway()) return;
	if (board && g_board.Due(g_view->boardLoaded)) {
		g_board.reading = true;
		ChangeView(g_view, [](ClansView &v) { v.boardLoading = true; });
		SafeThread(BoardThread, g_boardGen, g_view->query, 0).detach();
	}
	if (linked && !g_view->busy && g_mine.Due(g_view->mineLoaded)) {
		g_mine.reading = true;
		SafeThread(MineThread, g_mineGen).detach();
	}
	if (page && page != g_view->mine.clan.row.id && !g_view->pageGone && g_page.Due(!g_view->page.members.empty())) {
		g_page.reading = true;
		ChangeView(g_view, [](ClansView &v) { v.pageLoading = true; });
		SafeThread(PageThread, page).detach();
	}
}

void ClansSearch(const std::string &query)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (g_view->query == query) return;
	g_boardGen++;
	g_board.at = 0;
	g_board.fails = 0;
	ChangeView(g_view, [&](ClansView &v) {
		v.query = query;
		v.boardLoaded = false;
		v.board = ClanBoard();
	});
}

void ClansMore()
{
	std::lock_guard<std::mutex> lock(g_mx);
	const int have = static_cast<int>(g_view->board.rows.size());
	if (g_board.reading || !g_view->boardLoaded || have >= g_view->board.total) return;
	g_board.reading = true;
	ChangeView(g_view, [](ClansView &v) { v.boardLoading = true; });
	SafeThread(BoardThread, g_boardGen, g_view->query, have).detach();
}

void ClansRetry()
{
	std::lock_guard<std::mutex> lock(g_mx);
	g_mine.at = g_board.at = g_page.at = 0;
	g_missingAt = 0;
	ChangeView(g_view, [](ClansView &v) { v.missing = false; });
}

void ClanDo(const ClanAsk &ask)
{
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (g_view->busy) return;
		g_mineGen++;
		ChangeView(g_view, [](ClansView &v) { v.busy = true; });
	}
	SafeThread(AskThread, ask).detach();
}

std::vector<ClanAnswer> ClanTakeAnswers()
{
	std::lock_guard<std::mutex> lock(g_mx);
	std::vector<ClanAnswer> out;
	out.swap(g_answers);
	return out;
}

std::vector<LeagueDuoNotice> ClanTakeNotices()
{
	std::lock_guard<std::mutex> lock(g_mx);
	std::vector<LeagueDuoNotice> out;
	out.swap(g_notices);
	return out;
}

ClanCounts ClanWaiting()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return g_counts;
}

std::string ClanTimeText(int64_t ms)
{
	const int64_t minutes = std::max<int64_t>(1, (ms + 59999) / 60000), hours = (minutes + 59) / 60, days = (hours + 23) / 24;
	const auto say = [](int64_t n, const char *one, const char *many) { return n == 1 ? Tr(one) : TrFmt(many, {std::to_string(static_cast<long long>(n))}); };
	if (minutes < 60) return say(minutes, "1 minute", "%s minutes");
	if (hours < 48) return say(hours, "1 hour", "%s hours");
	return say(days, "1 day", "%s days");
}
