// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/clans.h"
#include "core/leagueteam.h"
#include "net/leagueclient.h"

// The clans of the league server. Nothing is asked until the Clans screen is open: what waits for an answer comes with the duo's poll,
// and the clan beside a name with the players' lookup (net/patrons.h).

struct ClansView {
	// The server has no clans yet; asked again only now and then.
	bool missing = false;
	// A change of the player's is on its way: no other until it is answered.
	bool busy = false;
	bool mineLoaded = false, mineFailed = false;
	ClanMine mine;
	// The ladder, or what a search found.
	bool boardLoaded = false, boardLoading = false, boardFailed = false;
	std::string query;
	ClanBoard board;
	// The clan whose page was asked for.
	int pageId = 0;
	bool pageLoading = false, pageFailed = false, pageGone = false;
	ClanPage page;
};
std::shared_ptr<const ClansView> ClansState();
// The Clans screen is up: what it shows is read, and again when it is old. The ladder and a clan's page only while they are shown.
void ClansWatch(bool board, int page);
void ClansSearch(const std::string &query);
// The next rows of the ladder.
void ClansMore();
// Read again at once: the button after a failure.
void ClansRetry();
void ClanDo(const ClanAsk &ask);
// The changes answered since the last call: a screen closes its dialog when its own went well.
struct ClanAnswer {
	ClanOp op = ClanOp::Join;
	bool ok = false;
};
std::vector<ClanAnswer> ClanTakeAnswers();
std::vector<LeagueDuoNotice> ClanTakeNotices();
ClanCounts ClanWaiting();
// "3 days", "5 hours", "12 minutes": a wait as it is told.
std::string ClanTimeText(int64_t ms);
