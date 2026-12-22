// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "core/lagvote.h"
#include "core/uiport.h"
#include "i18n/tr.h"
#include "net/matchvote.h"
#include "net/peerdelay.h"
#include "net/steamnet_vote.h"

namespace {
constexpr uint64_t kHost = 10, kWitness = 20, kTarget = 30;
SteamVoteRoom room;
using lagvote::PingState;
uint64_t serial = 100;
uint64_t now = 1000;
std::vector<uint64_t> removals;
bool allowRemoval = true;

SteamVotePeer &Member(uint64_t id)
{
	return room.peers.at(static_cast<size_t>(id / 10 - 1));
}

void Tick(uint64_t advance = 100)
{
	now += advance;
	const SteamVoteRoom snapshot = room;
	MatchVoteTick(snapshot, now);
}

void Report(uint64_t from, PingState state = PingState::Clear, uint64_t target = 0)
{
	Member(from).observation = lagvote::Encode(room.match, {from, target, ++serial, state});
}

void PublishPeers()
{
	for (auto &p : room.peers) {
		if (p.id == room.self) continue;
		if (p.id == kHost || p.id == kWitness) Report(p.id, PingState::Repeated, kTarget);
		else Report(p.id);
	}
}

void Reset(int players = 3, uint64_t self = kHost, bool prime = true)
{
	MatchVoteTick({}, ++now);
	room = {500, 600, kHost, self};
	removals.clear();
	allowRemoval = true;
	for (int i = 1; i <= players; i++) {
		const uint64_t id = i * 10;
		room.peers.push_back({id, i, std::to_string(i)});
		Member(id).pingMs = id == self ? -1 : id == kTarget ? 375 : 40;
	}
	PublishPeers();
	Tick();
	if (prime) {
		PublishPeers();
		Tick(lagvote::kPingPollMs);
	}
}

void Ballot(uint64_t from, uint64_t election, lagvote::Act action)
{
	Member(from).ballot = lagvote::Encode({action, room.match, election, kTarget});
}

void ExpectPhase(lagvote::Phase phase)
{
	lagvote::Election v;
	CHECK(lagvote::ReadElection(room.election, room.match, v));
	CHECK(v.phase == phase);
}

uint64_t Propose()
{
	CHECK(MatchVotePropose(room.lobby, room.match, kTarget));
	Tick();
	const auto view = MatchVoteCurrent();
	CHECK(view.election != 0);
	CHECK_EQ(view.yes, 0);
	CHECK(view.canVote);
	CHECK(MatchVoteVisible());
	return view.election;
}

void PingOnlyEligibility()
{
	Reset(3, kHost, false);
	PublishPeers();
	Tick(lagvote::kPingPollMs - 1);
	CHECK(!MatchVoteCurrent().canPropose);
	Tick(1);
	CHECK(MatchVoteCurrent().canPropose);
	CHECK(removals.empty());
	// The transport is running on time for the entire vote.
	PeerDelayWindow turns;
	for (uint32_t tick = 1; tick <= 3; tick++) turns.CompleteTurn(now, tick, 120, 120);
	CHECK(turns.Evidence(now, {2, 3}).empty());
	const auto election = Propose();
	Ballot(kHost, election, lagvote::Act::Yes);
	Ballot(kWitness, election, lagvote::Act::Yes);
	Tick();
	ExpectPhase(lagvote::Phase::Passed);
	CHECK(removals == (std::vector<uint64_t>{kTarget}));

	Reset();
	Member(kTarget).pingMs = 250;
	for (uint32_t tick = 1; tick <= 2; tick++) {
		turns.Note(now, tick, 127, 77, 0, 2, 10);
		turns.Note(now, tick, 127, 77, 0, 3, 650);
		turns.CompleteTurn(now, tick, 770, 120);
		PublishPeers();
		Tick(lagvote::kPingPollMs);
	}
	CHECK_EQ(turns.Evidence(now, {2, 3}).size(), 1u);
	CHECK(!MatchVoteCurrent().canPropose);
	Member(kTarget).pingMs = -1;
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
}

void PingWindowAndRoster()
{
	Reset(3, kHost, false);
	PublishPeers();
	Tick(lagvote::kPingWindowMs);
	CHECK(!MatchVoteCurrent().canPropose);
	PublishPeers();
	Tick(lagvote::kPingPollMs);
	CHECK(MatchVoteCurrent().canPropose);
	Member(kWitness).pingMs = -1;
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	Member(kWitness).pingMs = 100;
	Member(kTarget).pingMs = 80;
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	const auto normal = Member(kHost).observation;
	Tick(lagvote::kPingPollMs);
	CHECK_EQ(Member(kHost).observation, normal);
	Reset(4);
	room.peers.pop_back();
	PublishPeers();
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
}

void HostDecision()
{
	Reset();
	CHECK(!MatchVotePropose(room.lobby, room.match + 1, kTarget));
	const auto election = Propose();
	CHECK_EQ(MatchVoteCurrent().needed, 2);
	Ballot(kTarget, election, lagvote::Act::No);
	CHECK(MatchVoteCast(room.lobby, room.match, election, true));
	Tick();
	CHECK_EQ(MatchVoteCurrent().yes, 1);
	CHECK(!MatchVoteCurrent().canVote);
	CHECK(removals.empty());
	Ballot(kWitness, election, lagvote::Act::Yes);
	Tick();
	ExpectPhase(lagvote::Phase::Passed);
	CHECK(MatchVoteApproved(room.lobby, room.match, kTarget));
	Tick();
	CHECK(removals == (std::vector<uint64_t>{kTarget}));
	CHECK(!MatchVoteVisible());

	Reset(4);
	const auto fourPlayerVote = Propose();
	CHECK_EQ(MatchVoteCurrent().needed, 2);
	Ballot(kHost, fourPlayerVote, lagvote::Act::Yes);
	Ballot(kTarget, fourPlayerVote, lagvote::Act::Yes);
	Tick();
	CHECK_EQ(MatchVoteCurrent().yes, 1);
	CHECK(removals.empty());
	Ballot(40, fourPlayerVote, lagvote::Act::No);
	Ballot(kWitness, fourPlayerVote, lagvote::Act::Yes);
	Tick();
	ExpectPhase(lagvote::Phase::Passed);
	CHECK(removals == (std::vector<uint64_t>{kTarget}));
}

void EligibilityAndTimeout()
{
	Reset();
	Member(kWitness).observation.clear();
	Tick();
	CHECK(!MatchVotePropose(room.lobby, room.match, kTarget));
	Report(kWitness, PingState::High, kTarget);
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);

	Reset(4);
	const auto election = Propose();
	Ballot(kHost, election, lagvote::Act::Yes);
	Ballot(kTarget, election, lagvote::Act::Yes);
	Tick();
	Ballot(kWitness, election, lagvote::Act::Yes);
	Report(kWitness, PingState::Repeated, kTarget);
	Tick(lagvote::kVotingMs);
	ExpectPhase(lagvote::Phase::NoMajority);
	CHECK(removals.empty());

	Reset();
	const auto unsupported = Propose();
	Ballot(kHost, unsupported, lagvote::Act::Yes);
	Ballot(kWitness, unsupported, lagvote::Act::Yes);
	Member(kTarget).pingMs = 250;
	Tick();
	ExpectPhase(lagvote::Phase::Cancelled);
	CHECK(removals.empty());

	Reset();
	const auto refused = Propose();
	Ballot(kHost, refused, lagvote::Act::Yes);
	Ballot(kWitness, refused, lagvote::Act::Yes);
	allowRemoval = false;
	Tick();
	ExpectPhase(lagvote::Phase::Cancelled);
	CHECK(!MatchVoteApproved(room.lobby, room.match, kTarget));
}

void RosterOrSessionChanges()
{
	Reset(4);
	const auto election = Propose();
	Ballot(kHost, election, lagvote::Act::Yes);
	Ballot(kWitness, election, lagvote::Act::Yes);
	room.peers.pop_back();
	Tick();
	ExpectPhase(lagvote::Phase::Cancelled);
	CHECK(removals.empty());

	Reset();
	const auto oldVote = Propose();
	CHECK(MatchVoteCast(room.lobby, room.match, oldVote, true));
	Ballot(kWitness, oldVote, lagvote::Act::Yes);
	++room.match;
	Tick();
	CHECK(!MatchVoteVisible());
	CHECK(room.election.empty());
	CHECK(removals.empty());
	CHECK(!MatchVoteApproved(room.lobby, room.match, kTarget));

	Reset();
	Member(kWitness).number = Member(kTarget).number;
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);

	Reset();
	const auto interrupted = Propose();
	MatchVoteTick({}, ++now);
	CHECK(!MatchVoteVisible());
	Ballot(kHost, interrupted, lagvote::Act::Yes);
	Ballot(kWitness, interrupted, lagvote::Act::Yes);
	Tick();
	CHECK(room.election.empty());
	CHECK(removals.empty());
}

void ParticipationAndFreshness()
{
	Reset(4);
	auto &fourth = Member(40).observation;
	fourth = "R " + std::to_string(room.match);
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	fourth = "E " + std::to_string(room.match) + " 30 52 50 52";
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	fourth.clear();
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	fourth = "I " + std::to_string(room.match) + " 30 52 50 52";
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	Report(40, PingState::Ambiguous);
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	Report(40);
	Report(kTarget, PingState::Ambiguous);
	Tick();
	CHECK(MatchVoteCurrent().canPropose);
	Tick(lagvote::kPingFreshMs);
	CHECK(!MatchVoteCurrent().canPropose);
	Report(kWitness, PingState::Repeated, kTarget);
	Tick();
	CHECK(MatchVoteCurrent().canPropose);
	Member(kWitness).pingMs = 499;
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	lagvote::Observation local;
	CHECK(lagvote::ReadObservation(Member(kHost).observation, room.match, kHost, local));
	CHECK(local.state == PingState::Ambiguous);
}

lagvote::Election ClientVote(uint64_t self, int players = 3)
{
	Reset(players, self);
	lagvote::Election v{room.match, 888, kTarget, {}};
	for (const auto &p : room.peers) v.roster.push_back(p.id);
	room.election = lagvote::Encode(v);
	Tick();
	CHECK_EQ(MatchVoteCurrent().election, v.id);
	CHECK(MatchVoteCurrent().canVote == (self != kTarget));
	return v;
}

void Announce(lagvote::Election vote, lagvote::Phase phase)
{
	vote.phase = phase;
	room.election = lagvote::Encode(vote);
}

bool Removed() { return MatchVoteApproved(room.lobby, room.match, kTarget); }

void ClientCertificates()
{
	auto vote = ClientVote(kWitness);
	CHECK(MatchVoteCast(room.lobby, room.match, vote.id, false));
	Tick();
	lagvote::Action a;
	CHECK(lagvote::ReadAction(Member(kWitness).ballot, room.match, a));
	CHECK(a.kind == lagvote::Act::No);

	// The host's word alone removes nobody; the ballots, however late they come, do.
	vote = ClientVote(kTarget);
	CHECK(!MatchVoteCast(room.lobby, room.match, vote.id, false));
	Ballot(kHost, vote.id, lagvote::Act::Yes);
	Announce(vote, lagvote::Phase::Passed);
	Tick();
	CHECK(!Removed());
	CHECK(!MatchVoteCurrent().canVote);
	Ballot(kWitness, vote.id, lagvote::Act::Yes);
	Tick(lagvote::kResultMs - 200);
	CHECK(Removed());
	CHECK(!MatchVoteApproved(room.lobby, room.match + 1, kTarget));
	CHECK(!MatchVoteApproved(room.lobby, room.match, kWitness));
	CHECK(removals.empty());

	vote = ClientVote(kTarget);
	Announce(vote, lagvote::Phase::Passed);
	Ballot(kHost, vote.id, lagvote::Act::Yes);
	Tick();
	Tick(lagvote::kResultMs);
	Ballot(kWitness, vote.id, lagvote::Act::Yes);
	Tick();
	CHECK(!Removed());

	// The host cancelled it, whatever the ballots say.
	vote = ClientVote(kWitness);
	Ballot(kHost, vote.id, lagvote::Act::Yes);
	Ballot(kWitness, vote.id, lagvote::Act::Yes);
	Announce(vote, lagvote::Phase::Cancelled);
	Tick();
	CHECK(!Removed());
}

// Every computer takes the same result, whatever it sees of the lag by then.
void SameForAll()
{
	for (uint64_t self : {kWitness, kTarget, uint64_t{40}, uint64_t{50}}) {
		// Nobody's reports are fresh here any more, and this one's own pings are good.
		auto vote = ClientVote(self, 5);
		for (auto &p : room.peers) {
			if (p.id != self) p.pingMs = 40;
			p.observation.clear();
		}
		Tick(lagvote::kPingFreshMs);
		CHECK_EQ(MatchVoteCurrent().election, vote.id);
		CHECK(!MatchVoteCurrent().canPropose);
		// Still able to vote on what the others see.
		if (self == 40) {
			CHECK(MatchVoteCast(room.lobby, room.match, vote.id, true));
			Tick();
			lagvote::Action a;
			CHECK(lagvote::ReadAction(Member(40).ballot, room.match, a) && a.kind == lagvote::Act::Yes);
		}
		Ballot(kHost, vote.id, lagvote::Act::Yes);
		Ballot(kWitness, vote.id, lagvote::Act::Yes);
		Ballot(40, vote.id, lagvote::Act::Yes);
		Announce(vote, lagvote::Phase::Passed);
		// The last yes came as the vote ran out.
		Tick(lagvote::kVotingMs);
		CHECK(Removed());

		// Without having seen it open: this one's game was not being read then.
		vote = ClientVote(self, 5);
		MatchVoteTick({}, ++now);
		Ballot(kHost, vote.id, lagvote::Act::Yes);
		Ballot(kWitness, vote.id, lagvote::Act::Yes);
		Ballot(40, vote.id, lagvote::Act::Yes);
		Announce(vote, lagvote::Phase::Passed);
		Tick();
		CHECK(Removed());
	}
	// Somebody else left meanwhile.
	const auto vote = ClientVote(kWitness, 5);
	Ballot(kHost, vote.id, lagvote::Act::Yes);
	Ballot(kWitness, vote.id, lagvote::Act::Yes);
	Ballot(40, vote.id, lagvote::Act::Yes);
	room.peers.pop_back();
	Tick();
	Announce(vote, lagvote::Phase::Passed);
	Tick();
	CHECK(Removed());
}
}

bool SteamVoteSetElection(uint64_t lobby, uint64_t match, const std::string &wire)
{
	CHECK(lobby == room.lobby && match == room.match && room.self == room.owner);
	room.election = wire;
	return true;
}

void SteamVoteSetObservation(uint64_t lobby, uint64_t match, const std::string &wire)
{
	CHECK(lobby == room.lobby && match == room.match);
	Member(room.self).observation = wire;
}

void SteamVoteSetBallot(uint64_t lobby, uint64_t match, const std::string &wire)
{
	CHECK(lobby == room.lobby && match == room.match);
	Member(room.self).ballot = wire;
}

bool SteamVoteRemove(uint64_t lobby, uint64_t match, uint64_t target)
{
	CHECK(lobby == room.lobby && match == room.match && room.self == room.owner);
	CHECK(MatchVoteApproved(lobby, match, target));
	if (allowRemoval) removals.push_back(target);
	return allowRemoval;
}

std::string TrFmt(const std::string &english, const std::vector<std::string> &) { return english; }
void UiToast(const std::string &, bool) {}

int main()
{
	PingOnlyEligibility();
	PingWindowAndRoster();
	HostDecision();
	EligibilityAndTimeout();
	RosterOrSessionChanges();
	ParticipationAndFreshness();
	ClientCertificates();
	SameForAll();
	return test::Summary("matchvote");
}
