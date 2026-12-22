// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/matchvote.h"
#include "net/steamnet_vote.h"
#include "core/lagvote.h"
#include "core/log.h"
#include "core/uiport.h"
#include "i18n/tr.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace {
using lagvote::Act;
using lagvote::Action;
using lagvote::Election;
using lagvote::Phase;

std::mutex g_uiLock;
MatchVoteView g_view;
std::atomic<bool> g_visible{false};
struct Request {
	uint64_t lobby = 0;
	Action action;
} g_request;

// Only the Steam worker reads or writes the session, including the authoritative ballots.
struct VoteSession {
	uint64_t lobby = 0, match = 0, owner = 0;
	uint64_t opened = 0, ended = 0, announced = 0, sentVote = 0, lastProposalAt = 0;
	// When the result of the vote under way was first heard, and the last vote that is over here.
	uint64_t resultAt = 0, doneId = 0;
	std::set<uint64_t> approved;
	std::vector<uint64_t> roster;
	std::string observation;
	Election election;
	lagvote::Ballots ballots;
	std::map<uint64_t, uint64_t> proposals;
	struct HighPings { uint64_t previous = 0, latest = 0; };
	std::map<uint64_t, HighPings> high;
	uint64_t sampledAt = 0;
	lagvote::Observation local;
	struct RemoteReport { uint64_t sample = 0, received = 0; };
	std::map<uint64_t, RemoteReport> reports;
} g_session;

uint64_t NextId(uint64_t now)
{
	static uint64_t last = 0;
	last = (std::max)(last + 1, now);
	return last;
}

const SteamVotePeer *Peer(const SteamVoteRoom &room, uint64_t id)
{
	for (const SteamVotePeer &p : room.peers) {
		if (p.id == id) return &p;
	}
	return nullptr;
}

lagvote::Observation SamplePings(const SteamVoteRoom &room, uint64_t now)
{
	using lagvote::PingState;
	uint64_t target = 0;
	bool complete = true, ambiguous = false;
	for (const auto &p : room.peers) {
		if (p.id == room.self) continue;
		if (p.pingMs < 0) complete = false;
		if (p.pingMs <= lagvote::kHighPingMs) continue;
		if (target) ambiguous = true;
		target = p.id;
	}
	const uint64_t stamp = now + 1;
	const bool poll = !g_session.sampledAt || stamp - g_session.sampledAt >= lagvote::kPingPollMs;
	if (poll) g_session.sampledAt = stamp;
	PingState state = PingState::Clear;
	if (ambiguous) {
		state = PingState::Ambiguous;
		target = 0;
	}
	else if (target) {
		state = PingState::High;
		auto &h = g_session.high[target];
		if (poll && complete) {
			h.previous = h.latest;
			h.latest = stamp;
		}
		if (complete && h.previous && stamp - h.previous < lagvote::kPingWindowMs && stamp - h.latest < lagvote::kPingFreshMs)
			state = PingState::Repeated;
	}
	auto &local = g_session.local;
	if (!local.sample || local.target != target || local.state != state || (poll && state != PingState::Clear))
		local = {room.self, target, (std::max)(local.sample + 1, stamp), state};
	return local;
}

uint64_t UpdateEvidence(const SteamVoteRoom &room, const std::vector<uint64_t> &roster, uint64_t now)
{
	const lagvote::Observation local = SamplePings(room, now);
	const std::string wire = lagvote::Encode(room.match, local);
	const auto *self = Peer(room, room.self);
	if (wire != g_session.observation || (self && self->observation != wire)) {
		SteamVoteSetObservation(room.lobby, room.match, wire);
		g_session.observation = wire;
	}
	std::vector<lagvote::Observation> reports{local};
	for (const auto &p : room.peers) {
		if (p.id == room.self) continue;
		lagvote::Observation r;
		if (!lagvote::ReadObservation(p.observation, room.match, p.id, r) || (r.target && !Peer(room, r.target))) return 0;
		auto &last = g_session.reports[p.id];
		// Lobby metadata survives a silent peer. Only a sample seen to advance on this computer proves it is still reporting.
		if (!last.sample) last.sample = r.sample;
		if (r.sample > last.sample) last = {r.sample, now + 1};
		if (last.received && r.sample == last.sample && now + 1 - last.received < lagvote::kPingFreshMs) reports.push_back(r);
	}
	return lagvote::Candidate(roster, room.owner, reports);
}

void PublishView(const MatchVoteView &view)
{
	std::lock_guard<std::mutex> lock(g_uiLock);
	g_view = view;
	g_visible = view.election != 0;
}

bool Open(const Election &vote) { return vote.id && vote.phase == Phase::Open; }

void Announce(const Election &vote, const SteamVoteRoom &room)
{
	const auto *peer = Peer(room, vote.target);
	if (g_session.announced == vote.id || !peer) return;
	g_session.announced = vote.id;
	if (vote.phase == Phase::Passed) UiToast(TrFmt("The vote to remove %s passed.", {peer->name}));
	else if (vote.phase == Phase::NoMajority) UiToast(TrFmt("The vote to remove %s did not reach a majority.", {peer->name}));
	else UiToast(TrFmt("The vote to remove %s was cancelled.", {peer->name}));
}

// Whoever left since the vote began does not stop it; the player voted on has to be there, and nobody new.
bool StillOn(const Election &vote, const std::vector<uint64_t> &roster)
{
	return std::binary_search(roster.begin(), roster.end(), vote.target) && std::includes(vote.roster.begin(), vote.roster.end(), roster.begin(), roster.end());
}

// The host says when a vote opens and how it ends. A removal is taken from the ballots, which every player writes in their own data and are
// the same on every computer, and never from what this one sees of the lag: with some removing the player and some not, the game would split.
void ReceiveElection(const SteamVoteRoom &room, const std::vector<uint64_t> &roster, uint64_t now)
{
	Election vote;
	if (!lagvote::ReadElection(room.election, room.match, vote) || vote.target == room.owner || vote.id == g_session.doneId || !StillOn(vote, roster)) {
		g_session.election = {};
		return;
	}
	Election &mine = g_session.election;
	const bool known = mine.id == vote.id && mine.roster == vote.roster && mine.target == vote.target;
	const auto done = [&] {
		g_session.doneId = vote.id;
		g_session.ended = now;
		mine = {};
	};
	if (vote.phase != Phase::Open && vote.phase != Phase::Passed) {
		if (known) Announce(vote, room);
		return done();
	}
	if (!known) {
		if (vote.id == mine.id) return;
		mine = vote;
		mine.phase = Phase::Open;
		g_session.opened = now;
		g_session.resultAt = 0;
		g_session.ballots = {};
	}
	if (vote.phase == Phase::Open) return;
	if (!g_session.resultAt) g_session.resultAt = now;
	for (const auto &p : room.peers) {
		Action a;
		if (lagvote::ReadAction(p.ballot, room.match, a)) g_session.ballots.Record(mine, p.id, a);
	}
	if (g_session.ballots.Result(vote, true, 0) == Phase::Passed) {
		g_session.approved.insert(vote.target);
		Announce(vote, room);
		done();
	}
	else if (now - g_session.resultAt >= lagvote::kResultMs) {
		LogW("steam", "lag vote: the host says the vote on %llu passed, but the ballots seen here do not (%d yes); not removed",
			static_cast<unsigned long long>(vote.target), g_session.ballots.Yes());
		done();
	}
}

bool NewSession(const SteamVoteRoom &r)
{
	return r.lobby != g_session.lobby || r.match != g_session.match || r.owner != g_session.owner;
}
}

MatchVoteView MatchVoteCurrent()
{
	std::lock_guard<std::mutex> lock(g_uiLock);
	return g_view;
}

bool MatchVoteVisible() { return g_visible; }

bool MatchVotePropose(uint64_t lobby, uint64_t match, uint64_t candidate)
{
	std::lock_guard<std::mutex> lock(g_uiLock);
	if (!g_view.canPropose || lobby != g_view.lobby || match != g_view.match || candidate != g_view.candidate || g_request.lobby) return false;
	g_request = {lobby, {Act::Propose, match, 0, candidate}};
	g_view.canPropose = false;
	return true;
}

bool MatchVoteCast(uint64_t lobby, uint64_t match, uint64_t election, bool yes)
{
	std::lock_guard<std::mutex> lock(g_uiLock);
	if (!g_view.canVote || lobby != g_view.lobby || match != g_view.match || election != g_view.election || g_request.lobby) return false;
	g_request = {lobby, {yes ? Act::Yes : Act::No, match, election, g_view.candidate}};
	g_view.canVote = false;
	return true;
}

void MatchVoteTick(const SteamVoteRoom &room)
{
	MatchVoteTick(room, GetTickCount64());
}

bool MatchVoteApproved(uint64_t lobby, uint64_t match, uint64_t player)
{
	return lobby != 0 && match != 0 && g_session.lobby == lobby && g_session.match == match && g_session.approved.count(player) != 0;
}

void MatchVoteTick(const SteamVoteRoom &room, uint64_t now)
{
	Request request;
	{
		std::lock_guard<std::mutex> lock(g_uiLock);
		request = g_request;
		g_request = {};
	}
	std::vector<uint64_t> roster;
	std::set<int> numbers;
	for (const auto &p : room.peers) {
		roster.push_back(p.id);
		if (p.number > 0) numbers.insert(p.number);
	}
	std::sort(roster.begin(), roster.end());
	if (!room.match || !room.lobby || numbers.size() != roster.size() || !lagvote::ValidRoster(roster) || !Peer(room, room.self) || !Peer(room, room.owner)) {
		g_session = {};
		PublishView({});
		return;
	}
	const bool host = room.owner == room.self;
	const bool fresh = NewSession(room);
	if (fresh) {
		g_session = {};
		g_session.lobby = room.lobby;
		g_session.match = room.match;
		g_session.owner = room.owner;
		if (host && !room.election.empty()) SteamVoteSetElection(room.lobby, room.match, {});
	}
	const bool rosterChanged = roster != g_session.roster;
	if (rosterChanged) {
		g_session.high.clear();
		g_session.local = {};
		g_session.sampledAt = 0;
		g_session.reports.clear();
	}
	g_session.roster = roster;
	const uint64_t candidate = UpdateEvidence(room, roster, now);
	if (!host) ReceiveElection(room, roster, now);
	Election &vote = g_session.election;
	std::string ownBallot = Peer(room, room.self)->ballot;
	if (!fresh && !rosterChanged && request.lobby == room.lobby && request.action.match == room.match) {
		Action a = request.action;
		const bool proposing = a.kind == Act::Propose;
		// A vote under way is everybody's, also of who sees no lag: only opening one takes seeing it.
		const bool permitted = proposing ? !Open(vote) && candidate && a.target == candidate :
			Open(vote) && !g_session.resultAt && vote.id == a.id && a.target == vote.target && vote.target != room.self && g_session.sentVote != a.id;
		if (permitted) {
			if (proposing) {
				a.id = NextId(now);
				g_session.lastProposalAt = now;
			}
			else g_session.sentVote = a.id;
			ownBallot = lagvote::Encode(a);
			SteamVoteSetBallot(room.lobby, room.match, ownBallot);
		}
	}

	bool proposal = false;
	for (const auto &p : room.peers) {
		Action a;
		if (!lagvote::ReadAction(p.id == room.self ? ownBallot : p.ballot, room.match, a)) continue;
		if (a.kind != Act::Propose) {
			if (Open(vote) && now - g_session.opened < lagvote::kVotingMs) g_session.ballots.Record(vote, p.id, a);
			continue;
		}
		if (host && a.id > g_session.proposals[p.id]) {
			g_session.proposals[p.id] = a.id;
			if (!fresh && !rosterChanged && candidate && a.target == candidate) proposal = true;
		}
	}

	if (host && Open(vote)) {
		vote.phase = g_session.ballots.Result(vote, vote.roster == roster && candidate == vote.target, now - g_session.opened);
		if (!Open(vote)) {
			if (vote.phase == Phase::Passed) {
				g_session.approved.insert(vote.target);
				if (!SteamVoteRemove(room.lobby, room.match, vote.target)) {
					g_session.approved.erase(vote.target);
					vote.phase = Phase::Cancelled;
				}
			}
			g_session.ended = now;
			Announce(vote, room);
		}
	}
	else if (host && proposal && (!g_session.ended || now - g_session.ended >= lagvote::kVotingMs)) {
		Election next{room.match, NextId(now), candidate, roster};
		if (SteamVoteSetElection(room.lobby, room.match, lagvote::Encode(next))) {
			vote = std::move(next);
			g_session.ballots = {};
			g_session.opened = now;
		}
	}
	// Retry the final lobby update without executing the removal again.
	if (host && vote.id && !Open(vote) && room.election != lagvote::Encode(vote)) SteamVoteSetElection(room.lobby, room.match, lagvote::Encode(vote));

	MatchVoteView view;
	view.lobby = room.lobby;
	view.match = room.match;
	const bool voting = Open(vote) && !g_session.resultAt && vote.roster == roster && now - g_session.opened < lagvote::kVotingMs;
	view.candidate = voting ? vote.target : candidate;
	if (const auto *p = Peer(room, view.candidate)) view.name = p->name;
	if (voting) {
		view.election = vote.id;
		view.needed = lagvote::Needed(roster);
		view.yes = g_session.ballots.Yes();
		view.canVote = vote.target != room.self && !g_session.ballots.cast.count(room.self) && g_session.sentVote != vote.id;
	}
	else view.canPropose = !Open(vote) && candidate && (!g_session.ended || now - g_session.ended >= lagvote::kVotingMs) &&
		(!g_session.lastProposalAt || now - g_session.lastProposalAt >= 3000);
	PublishView(view);
}
