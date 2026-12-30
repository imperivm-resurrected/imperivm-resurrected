// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/desyncvote.h"
#include "net/turnsession.h"

#include <array>
#include <cstdint>
#include <string>
#include <utility>

// What the players do when their games are no longer the same: each one stops after the turn on which they differ, and one of them says whose
// copy everybody loads.
namespace turns {
namespace {
// How long to wait for a player's state of that turn: they may have some turns left to run. In the league, where every one counts, for as
// long as the coordinator waits for somebody who falls behind.
constexpr unsigned kVoteMs = 5000;
constexpr unsigned kPatientMs = kWindow * kStepMs;
// And then, how long each player waits for the one before them to decide.
constexpr unsigned kNextMs = 3000;
}

unsigned Session::SplitStates(std::array<SyncSnapshot, kSeats> &states) const
{
	const auto i = checks_.find(split_.tick);
	if (!split_.tick || i == checks_.end()) return 0;
	states = i->second.states;
	return i->second.seen & split_.players;
}

bool Session::Part(unsigned tick, const std::string &why)
{
	if (split_.tick && tick >= split_.tick) return true;
	if (!split_.tick) {
		if (!room_.repair || !running_) return Diverge(why);
		split_.players = Staying();
		if (room_.repairs >= kMaxRepairs || (room_.even && SeatCount(split_.players) < 3)) split_.refusal = "not with this many players or repairs";
		split_.since = time_;
		observed_ = 0;
	}
	split_.tick = tick;
	split_.why = why;
	Packet p;
	p.kind = Kind::Split;
	p.next = tick;
	// Also when it closes at once: everybody keeps what their computer did on that turn.
	return Broadcast(std::move(p)) && (!*split_.refusal || Diverge(why));
}

// What arrives once the games differ, or says so. Orders are lost, and turns only count up to that one.
bool Session::Missed(Packet p)
{
	const unsigned bit = 1u << p.seat;
	switch (p.kind) {
	case Kind::Split:
	case Kind::Verdict:
		// Nobody is further ahead than what the coordinator lets anybody fall behind.
		if (p.next < first_ || p.next > receiver_.Next() + frames_.size() + kWindow + kInputCredit) return Fail("invalid turn of the difference");
		if (p.kind == Kind::Split && p.failed) split_.failed |= bit;
		if (!Part(p.next, "another player's game is not the same on tick " + std::to_string(p.next))) return false;
		if (p.kind == Kind::Verdict && !Choose(p)) return false;
		break;
	case Kind::State:
		if (static_cast<unsigned>(p.state.tick) != nextState_[p.seat]) return true;
		stateAt_[p.seat] = time_;
		if (!CheckState(p.seat, p.state)) return false;
		break;
	case Kind::Frame:
		if (p.seat == Coordinator() && p.frame.tick <= split_.tick && p.frame.tick == receiver_.Next() + frames_.size()) frames_.push_back(std::move(p.frame));
		return true;
	case Kind::Exclude:
		if (p.seat != Coordinator()) return true;
		if (p.mask == mask_ && p.oldest >= first_ && p.next == receiver_.Next() + frames_.size() && nextState_[p.seat] == p.next) return Exclude(p);
		if (!(p.remaining & (1u << room_.local))) LeaveLocally();
		else gone_ |= mask_ & ~p.remaining;
		break;
	default:
		return true;
	}
	return Settle();
}

// One player decides, with every state in hand: the coordinator, whom everybody reaches, or the next one when they are gone or do not.
bool Session::Settle()
{
	if (!split_.tick || alone_ || Removed() || !error_.empty()) return error_.empty();
	const unsigned me = 1u << room_.local, here = Staying();
	if (here == me) {
		if (room_.even) return Diverge(split_.why);
		alone_ = true;
		return true;
	}
	auto &copy = split_.copy;
	const bool again = copy.round != 0;
	if (again) {
		if (here & ~split_.failed & (1u << copy.donor)) return true;
		if (!split_.lost) {
			split_.lost = true;
			split_.since = time_;
		}
	}
	unsigned before = 0;
	for (unsigned i = 0; i < kSeats; ++i) {
		if ((here & (1u << i)) && room_.local != Coordinator() && (i < room_.local || i == Coordinator())) ++before;
	}
	const uint64_t waited = time_ - split_.since;
	const unsigned patience = again ? 0 : room_.even ? kPatientMs : kVoteMs;
	if (before && waited < patience + before * kNextMs) return true;

	Packet p;
	p.kind = Kind::Verdict;
	p.next = split_.tick;
	p.round = copy.round + 1;
	p.decider = room_.local;
	p.remaining = copy.group;
	if (!again) {
		std::array<SyncSnapshot, kSeats> states;
		DesyncBallot b;
		b.players = split_.players;
		b.voted = SplitStates(states);
		b.owner = owner_;
		b.league = room_.even;
		b.repairs = room_.repairs;
		b.repairedAt = room_.repairedAt;
		for (unsigned i = 0; i < kSeats; ++i) {
			if (!(b.voted & (1u << i))) continue;
			b.clock = states[i].clock;
			b.same[i] = i;
			for (unsigned j = i; j-- > 0;) {
				if ((b.voted & (1u << j)) && SyncSnapshotDiff(states[i], states[j]).empty()) b.same[i] = j;
			}
		}
		const auto outcome = DesyncCount(b);
		if ((b.voted & here) != here && waited < kPatientMs && (waited < kVoteMs || (room_.even && !outcome.group))) return true;
		p.remaining = outcome.group;
		split_.refusal = outcome.why;
	}
	p.coordinator = DesyncDonor(p.remaining, here, split_.failed, owner_);
	if (p.remaining && p.coordinator == kSeats) split_.refusal = "nobody with that copy can give it";
	return Choose(p);
}

// Two may decide, when one does not hear the other: everybody keeps the same one.
bool Session::Choose(const Packet &p)
{
	auto &copy = split_.copy;
	if (p.round < copy.round || (p.round == copy.round && p.decider >= copy.decider)) return true;
	copy = {p.round, p.remaining, p.coordinator, p.decider};
	split_.since = time_;
	split_.lost = false;
	Packet out;
	out.kind = Kind::Verdict;
	out.next = split_.tick;
	out.round = p.round;
	out.remaining = p.remaining;
	out.coordinator = p.coordinator;
	out.decider = p.decider;
	if (!Broadcast(std::move(out))) return false;
	return p.coordinator < kSeats || Diverge(split_.why);
}

void Session::Unable()
{
	if (!split_.tick || !error_.empty() || Removed()) return;
	split_.failed |= 1u << room_.local;
	Packet p;
	p.kind = Kind::Split;
	p.next = split_.tick;
	p.failed = true;
	if (Broadcast(std::move(p))) Settle();
}

void Session::GiveUp(const std::string &reason)
{
	if (split_.tick) Diverge(split_.why + "; " + reason);
}
}
