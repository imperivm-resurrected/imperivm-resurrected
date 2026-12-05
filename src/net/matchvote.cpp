// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/matchvote.h"
#include "net/nettune.h"
#include "net/steamnet_vote.h"
#include "core/lagvote.h"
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
	uint64_t certifiedId = 0, certifiedAt = 0;
	uint64_t resultAt = 0;
	std::set<uint64_t> approved;
	std::vector<uint64_t> roster;
	std::string observation;
	Election election;
	lagvote::Ballots ballots;
	std::map<uint64_t, uint64_t> proposals;
	struct RemoteReport { uint32_t lastTick; uint64_t received; };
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

uint64_t UpdateEvidence(const SteamVoteRoom &room, const std::vector<uint64_t> &roster, uint64_t now)
{
	std::vector<NetPeerPing> pings;
	for (const auto &p : room.peers) {
		if (p.id != room.self) pings.push_back({p.number, p.id, p.pingMs});
	}
	const std::string epoch = std::to_string(room.match);
	// Every participant must publish ping-aware status before the room can use this vote protocol.
	const std::string ready = "R2 " + epoch, conflict = "A2 " + epoch;
	bool ambiguous = false;
	const auto measured = NetTuneLagEvidence(room.match, pings, &ambiguous);
	std::string local = ambiguous ? conflict : ready;
	if (measured.size() == 1) {
		const NetLagEvidence &e = measured.front();
		for (const auto &p : room.peers) {
			if (e.number == p.number && p.id != room.self)
				local = lagvote::Encode(room.match, {room.self, p.id, e.firstRecentTick, e.ticks});
		}
	}
	const auto *self = Peer(room, room.self);
	if (local != g_session.observation || (self && self->observation != local)) {
		SteamVoteSetObservation(room.lobby, room.match, local);
		g_session.observation = local;
	}
	std::vector<lagvote::Observation> reports;
	std::vector<uint64_t> conflicts;
	for (const auto &p : room.peers) {
		const std::string &wire = p.id == room.self ? local : p.observation;
		if (wire == ready || wire == conflict) {
			if (wire == conflict) conflicts.push_back(p.id);
			continue;
		}
		lagvote::Observation r;
		if (!lagvote::ReadObservation(wire, room.match, p.id, r)) return 0;
		if (p.id != room.self) {
			auto &last = g_session.reports[p.id];
			const auto tick = r.ticks.back();
			if (!last.received || tick > last.lastTick) last = {tick, now};
			if (tick != last.lastTick || now - last.received >= 8000) continue;
		}
		reports.push_back(std::move(r));
	}
	const uint64_t candidate = lagvote::Candidate(roster, room.owner, reports);
	for (uint64_t from : conflicts) if (from != candidate) return 0;
	return candidate;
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

void ReceiveElection(const SteamVoteRoom &room, const std::vector<uint64_t> &roster, uint64_t candidate, uint64_t now)
{
	Election vote;
	if (!lagvote::ReadElection(room.election, room.match, vote) || vote.target == room.owner) {
		g_session.election = {};
		return;
	}
	if (!Open(vote)) {
		if (g_session.election.id == vote.id && g_session.election.roster == vote.roster && g_session.election.target == vote.target) {
			if (!g_session.resultAt) g_session.resultAt = now;
			if (vote.phase == Phase::Passed && vote.roster == roster && candidate == vote.target &&
				now - g_session.opened < lagvote::kVotingMs) {
				for (const auto &p : room.peers) {
					Action a;
					if (lagvote::ReadAction(p.ballot, room.match, a)) g_session.ballots.Record(g_session.election, p.id, a);
				}
				if (g_session.ballots.Result(vote, true, 0) == Phase::Passed) {
					g_session.certifiedId = vote.id;
					g_session.certifiedAt = now;
				}
			}
			if (vote.phase != Phase::Passed || (vote.roster == roster && candidate == vote.target &&
				g_session.certifiedId == vote.id && now - g_session.certifiedAt < 3000)) {
				if (vote.phase == Phase::Passed) g_session.approved.insert(vote.target);
				Announce(vote, room);
				g_session.ended = now;
			}
			else if (now - g_session.resultAt < 3000) return;
		}
		g_session.election = {};
		return;
	}
	if (vote.roster != roster) {
		g_session.election = {};
		return;
	}
	if (vote.id != g_session.election.id) {
		g_session.opened = now;
		g_session.resultAt = 0;
		g_session.ballots = {};
	}
	else if (vote.roster != g_session.election.roster || vote.target != g_session.election.target) return;
	g_session.election = std::move(vote);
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
	g_session.roster = roster;
	const uint64_t candidate = UpdateEvidence(room, roster, now);
	if (!host) ReceiveElection(room, roster, candidate, now);
	Election &vote = g_session.election;
	std::string ownBallot = Peer(room, room.self)->ballot;
	if (!fresh && !rosterChanged && candidate && request.lobby == room.lobby && request.action.match == room.match && request.action.target == candidate) {
		Action a = request.action;
		const bool proposing = a.kind == Act::Propose;
		const bool permitted = proposing ? !Open(vote) : Open(vote) && !g_session.resultAt && vote.id == a.id && g_session.sentVote != a.id;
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
	if (!host && Open(vote) && vote.roster == roster && candidate == vote.target &&
		now - g_session.opened < lagvote::kVotingMs && g_session.ballots.Result(vote, true, 0) == Phase::Passed) {
		g_session.certifiedId = vote.id;
		g_session.certifiedAt = now;
	}
	// Retry the final lobby update without executing the removal again.
	if (host && vote.id && !Open(vote) && room.election != lagvote::Encode(vote)) SteamVoteSetElection(room.lobby, room.match, lagvote::Encode(vote));

	MatchVoteView view;
	view.lobby = room.lobby;
	view.match = room.match;
	const bool voting = Open(vote) && !g_session.resultAt && vote.target == candidate && vote.roster == roster && now - g_session.opened < lagvote::kVotingMs;
	view.candidate = voting ? vote.target : candidate;
	if (const auto *p = Peer(room, view.candidate)) view.name = p->name;
	if (voting) {
		view.election = vote.id;
		view.needed = static_cast<int>(roster.size() / 2 + 1);
		view.yes = g_session.ballots.Yes();
		view.canVote = !g_session.ballots.cast.count(room.self) && g_session.sentVote != vote.id;
	}
	else view.canPropose = !Open(vote) && candidate && (!g_session.ended || now - g_session.ended >= lagvote::kVotingMs) &&
		(!g_session.lastProposalAt || now - g_session.lastProposalAt >= 3000);
	PublishView(view);
}
