// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/clanemblem.h"
#include "core/json.h"
#include "core/league.h"

// The league's clans as the game reads them (docs/plans/clans.md). Nothing here talks to the network or the game.

constexpr int kClanMembers = 20, kClanScorers = 3, kClanTagMax = 4, kClanNameMin = 3, kClanNameMax = 20;

enum class ClanJoin { Open, Request, Invite };
ClanJoin ClanJoinFrom(const std::string &s);
const char *ClanJoinId(ClanJoin join);
const char *ClanRoleId(ClanRole role);

// A clan of the ladder; place 0 is one not listed (alone, or nobody active), which only its name finds.
struct ClanRow : ClanMark {
	int place = 0, members = 0, active = 0, points = 0, wins = 0, losses = 0;
	ClanJoin join = ClanJoin::Request;
};
struct ClanBoard {
	int total = 0;
	std::vector<ClanRow> rows;
};
// GET /v1/clans.
bool ParseClanBoard(const Json &j, ClanBoard &out);

struct ClanMember {
	std::string steamId, name;
	ClanRole role = ClanRole::Member;
	// -1 until placed in a queue; `counts` for those whose Glory makes the clan's points.
	int glory = -1;
	bool counts = false, active = false;
	int64_t joinedAt = 0;
};
struct ClanSeason {
	int season = 0, place = 0, points = 0;
};
struct ClanBattle {
	int64_t id = 0, at = 0;
	bool won = false, counted = true, challenge = false;
	int size = 0;
	std::string map;
	ClanMark rival;
};
struct ClanPage {
	ClanRow row;
	std::vector<ClanMember> members;
	std::vector<ClanSeason> seasons;
	std::vector<ClanBattle> battles;
	bool Present() const { return row.Shown(); }
};
// GET /v1/clans/:id, and the clan of GET /v1/clans/mine.
bool ParseClanPage(const Json &j, ClanPage &out);

// A player who asked to join, or was invited.
struct ClanAsker {
	std::string steamId, name;
	int64_t at = 0;
};
// A clan that invited the player, or that they asked to join.
struct ClanInvite {
	ClanMark clan;
	int members = 0;
	std::string from;
	int64_t at = 0;
};
struct ClanChallenge {
	int64_t id = 0, endsAt = 0;
	// Sent by this clan, not got; under way, or over.
	bool sent = false, on = false, done = false;
	int size = 0, bestOf = 0, wins = 0, losses = 0;
	ClanMark rival;
};
struct ClanMine {
	ClanPage clan;
	ClanRole role = ClanRole::None;
	// Until when the name and the tag can't change, and until when the player can't be in another clan; 0 when they can.
	int64_t renameAt = 0, waitUntil = 0;
	std::vector<ClanAsker> requests, invited;
	std::vector<ClanInvite> invites, asked;
	std::vector<ClanChallenge> challenges;
	bool Runs() const { return role == ClanRole::Leader || role == ClanRole::Officer; }
};
// GET /v1/clans/mine, and what every change of it answers. A clan that can't be read is no clan.
bool ParseClanMine(const Json &j, ClanMine &out);
// An officer removes members, the leader anybody but themselves.
bool ClanCanRemove(ClanRole mine, ClanRole theirs);

// What a player asks of the server about clans, and the request it is.
enum class ClanOp { Found, Change, Disband, Leave, Join, Unask, Accept, Decline, Invite, AcceptRequest, DeclineRequest, SetRole, Remove, Report, Challenge, AcceptChallenge, DeclineChallenge };
struct ClanAsk {
	ClanOp op = ClanOp::Join;
	// The clan or the challenge it is about; the other player, and what to call the one or the other when it is done.
	int64_t id = 0;
	std::string steamId, about;
	ClanRole role = ClanRole::Member;
	std::string reason;
	int size = 0, bestOf = 0;
	// Found and Change: an empty name, tag or emblem is not sent, so it stays as it is.
	std::string name, tag, emblem;
	ClanJoin join = ClanJoin::Request;
};
struct ClanCall {
	const char *method = "POST";
	std::string path, body;
};
ClanCall ClanCallOf(const ClanAsk &ask);

// What a refusal says, for Tr(); `%s` in it is what ClanRefusalArg gives: the time left for `Time`, a number for `Max`.
struct ClanRefusal {
	enum Arg { None, Time, Max } arg = None;
	const char *text = nullptr;
};
ClanRefusal ClanRefusalOf(const std::string &code);

// What can be typed for a tag: up to four letters (Ñ too) or digits, in capitals. Anything else is left out.
std::string ClanTagTyped(const std::string &typed);
// A name as it is typed: one line, one space at a time, up to kClanNameMax letters.
std::string ClanNameTyped(const std::string &typed);
// What is looked for in the ladder: a line of up to 40 letters, the most the league takes.
std::string ClanSearchTyped(const std::string &typed);
int ClanLetters(const std::string &s);
bool ClanNameOk(const std::string &name);
bool ClanTagOk(const std::string &tag);

// The emblem being edited: what is chosen, what is undone and the limits of each part. The screen only draws it.
struct ClanEditor {
	ClanEmblem emblem;
	int selected = -1;

	void Begin(const ClanEmblem &e);
	// Keeps the emblem as it is to undo back to it. A drag or a slider keeps once, when it starts; changes that change nothing leave no
	// step.
	void Keep();
	bool CanUndo() const;
	bool CanRedo() const { return !m_redo.empty(); }
	void Undo();
	void Redo();

	ClanLayer *Selected();
	bool Add(int symbol, uint32_t ink);
	void Duplicate();
	void Remove();
	// The chosen layer one place up or down; `ends` takes it to the top or the bottom.
	void Raise(int by, bool ends = false);
	// The same at the other side of the shape, as a mirror shows it.
	void Mirror();
	void Place(double x, double y);
	void Stretch(double wide, double high);
	// The layer as `from` was, that many times larger; as tall for its width as it was.
	void Scale(const ClanLayer &from, double times);
	void Turn(double turn);
	void Opacity(double percent);
	// The layer as `from` was with one of its handles (ClanHandle) taken from the first point to the second, in the units of the box.
	void Pull(int handle, const ClanLayer &from, double x0, double y0, double x, double y);
	void Whole(const ClanEmblem &e);

private:
	void Fix();
	std::vector<ClanEmblem> m_undo, m_redo;
};
constexpr size_t kClanUndo = 50;
