// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "core/lagvote.h"
#include "core/uiport.h"
#include "i18n/tr.h"
#include "net/matchvote.h"
#include "net/nettune.h"
#include "net/steamnet_vote.h"

namespace {
constexpr uint64_t kHost = 10, kWitness = 20, kTarget = 30;
SteamVoteRoom room;
std::vector<NetLagEvidence> measured;
uint64_t now = 1000;
std::vector<uint64_t> removals;
bool allowRemoval = true;
bool localShared = false;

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

void Reset(int players = 3, uint64_t self = kHost)
{
	MatchVoteTick({}, ++now);
	room = {500, 600, kHost, self};
	measured.clear();
	removals.clear();
	allowRemoval = true;
	localShared = false;
	for (int i = 1; i <= players; i++) {
		const uint64_t id = i * 10;
		room.peers.push_back({id, i, std::to_string(i), "R2 " + std::to_string(room.match)});
		if (id == kHost || id == kWitness) {
			Member(id).observation = lagvote::Encode(room.match, {id, kTarget, 52, {50, 52}});
			if (id == self) measured.push_back({3, {50, 52}, 52});
		}
	}
	Tick();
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
	CHECK_EQ(MatchVoteCurrent().needed, 3);
	Ballot(kHost, fourPlayerVote, lagvote::Act::Yes);
	Ballot(kWitness, fourPlayerVote, lagvote::Act::Yes);
	Tick();
	CHECK_EQ(MatchVoteCurrent().yes, 2);
	CHECK(removals.empty());
	Ballot(kTarget, fourPlayerVote, lagvote::Act::Yes);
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
	Member(kWitness).observation = lagvote::Encode(room.match, {kWitness, kTarget, 53, {52, 53}});
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);

	Reset(4);
	const auto election = Propose();
	Ballot(kHost, election, lagvote::Act::Yes);
	Ballot(kWitness, election, lagvote::Act::Yes);
	Tick();
	Ballot(kTarget, election, lagvote::Act::Yes);
	measured = {{3, {150, 152}, 152}};
	Member(kWitness).observation = lagvote::Encode(room.match, {kWitness, kTarget, 152, {150, 152}});
	Tick(lagvote::kVotingMs);
	ExpectPhase(lagvote::Phase::NoMajority);
	CHECK(removals.empty());

	Reset();
	const auto unsupported = Propose();
	Ballot(kHost, unsupported, lagvote::Act::Yes);
	Ballot(kWitness, unsupported, lagvote::Act::Yes);
	measured.clear();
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
	fourth = "A2 " + std::to_string(room.match);
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	fourth = "R2 " + std::to_string(room.match);
	Member(kTarget).observation = "A2 " + std::to_string(room.match);
	Tick();
	CHECK(MatchVoteCurrent().canPropose);
	Tick(8000);
	CHECK(!MatchVoteCurrent().canPropose);
	measured = {{3, {150, 152}, 152}};
	Member(kWitness).observation = lagvote::Encode(room.match, {kWitness, kTarget, 152, {150, 152}});
	Tick();
	CHECK(MatchVoteCurrent().canPropose);
	localShared = true;
	measured.clear();
	Tick();
	CHECK(!MatchVoteCurrent().canPropose);
	CHECK_EQ(Member(kHost).observation, "A2 " + std::to_string(room.match));
}

lagvote::Election ClientVote()
{
	Reset(3, kTarget);
	lagvote::Election v{room.match, 888, kTarget, {kHost, kWitness, kTarget}};
	room.election = lagvote::Encode(v);
	Tick();
	CHECK(MatchVoteCurrent().canVote);
	return v;
}

void ClientCertificates()
{
	auto vote = ClientVote();
	CHECK(MatchVoteCast(room.lobby, room.match, vote.id, false));
	Tick();
	lagvote::Action a;
	CHECK(lagvote::ReadAction(Member(kTarget).ballot, room.match, a));
	CHECK(a.kind == lagvote::Act::No);
	Ballot(kHost, vote.id, lagvote::Act::Yes);
	vote.phase = lagvote::Phase::Passed;
	room.election = lagvote::Encode(vote);
	Tick();
	CHECK(!MatchVoteApproved(room.lobby, room.match, kTarget));
	CHECK(!MatchVoteCurrent().canVote);
	Ballot(kWitness, vote.id, lagvote::Act::Yes);
	Tick();
	CHECK(MatchVoteApproved(room.lobby, room.match, kTarget));
	CHECK(!MatchVoteApproved(room.lobby, room.match + 1, kTarget));
	CHECK(!MatchVoteApproved(room.lobby, room.match, kWitness));
	CHECK(removals.empty());

	vote = ClientVote();
	vote.phase = lagvote::Phase::Passed;
	room.election = lagvote::Encode(vote);
	Ballot(kHost, vote.id, lagvote::Act::Yes);
	Tick();
	Tick(3100);
	CHECK(!MatchVoteApproved(room.lobby, room.match, kTarget));
	Ballot(kWitness, vote.id, lagvote::Act::Yes);
	Tick();
	CHECK(!MatchVoteApproved(room.lobby, room.match, kTarget));

	vote = ClientVote();
	Member(kWitness).observation.clear();
	Ballot(kHost, vote.id, lagvote::Act::Yes);
	Ballot(kWitness, vote.id, lagvote::Act::Yes);
	vote.phase = lagvote::Phase::Passed;
	room.election = lagvote::Encode(vote);
	Tick();
	CHECK(!MatchVoteApproved(room.lobby, room.match, kTarget));
}
}

std::vector<NetLagEvidence> NetTuneLagEvidence(uint64_t match, const std::vector<NetPeerPing> &pings, bool *ambiguous)
{
	if (ambiguous) *ambiguous = localShared;
	std::vector<int> expected;
	for (const auto &p : room.peers) if (p.id != room.self) expected.push_back(p.number);
	CHECK_EQ(match, room.match);
	CHECK_EQ(pings.size(), expected.size());
	for (size_t i = 0; i < pings.size() && i < expected.size(); i++) {
		CHECK_EQ(pings[i].number, expected[i]);
		CHECK_EQ(pings[i].id, static_cast<uint64_t>(expected[i] * 10));
		CHECK_EQ(pings[i].ms, Member(pings[i].id).pingMs);
	}
	return measured;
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
	HostDecision();
	EligibilityAndTimeout();
	RosterOrSessionChanges();
	ParticipationAndFreshness();
	ClientCertificates();
	return test::Summary("matchvote");
}
