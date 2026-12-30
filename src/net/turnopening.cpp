// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/turnsession.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

// How a match takes its turns: every player says that they are there, one of them decides who plays, and the first turn, always empty, runs
// everywhere without waiting for anybody. Whoever is not in it is told as a drop on the next one.
namespace turns {
namespace {
// Whoever does not say anything for this long starts out of the match, as long as they would have in the middle of it.
constexpr unsigned kOpenMs = kWindow * kStepMs;
// Loading the match again, somebody's computer may take far longer than the rest: what the game itself waits for a player at the start.
constexpr unsigned kOpenAgainMs = 90000;
// And then, how long each player waits for the one before them to decide.
constexpr unsigned kNextMs = 3000;
constexpr unsigned kHelloMs = 1000;
constexpr unsigned kMaxEarly = kWindow * kSeats * 3;

unsigned Count(unsigned mask)
{
	unsigned n = 0;
	for (; mask; mask &= mask - 1) ++n;
	return n;
}

// Two computers may both have decided, when neither heard the other. Everybody keeps the same one.
bool Better(const Packet &a, const Packet &b)
{
	const unsigned x = Count(a.remaining), y = Count(b.remaining);
	return x != y ? x > y : a.remaining != b.remaining ? a.remaining < b.remaining : a.decider < b.decider;
}
}

// Said again until the match opens: a computer that is still loading it hears nothing of what is said meanwhile.
bool Session::Hello()
{
	Packet p;
	p.publicKey = publicKeys_[room_.local];
	p.costs = costs_[room_.local];
	helloAt_ = time_ + kHelloMs;
	return Broadcast(std::move(p));
}

bool Session::Introduce(uint64_t peer, const Packet &p)
{
	auto &roster = room_.roster;
	if (roster[p.seat] == peer) return true;
	// What each player says of their own seat counts more than what was guessed here, by a name or because nobody else was left.
	if (running_ || p.seat == room_.local || !(mask_ & (1u << p.seat)) || (ready_ & (1u << p.seat)) || (p.kind != Kind::Ready && p.kind != Kind::Open)) return false;
	const auto before = std::find(roster.begin(), roster.end(), peer);
	// Somebody nobody has seen in the room only takes a seat that is still nobody's.
	if (before == roster.end() && Known(roster[p.seat])) return false;
	if (before != roster.end()) *before = Unknown(static_cast<unsigned>(before - roster.begin()));
	roster[p.seat] = peer;
	if (peer == room_.owner) firstHost_ = owner_ = room_.host = p.seat;
	return true;
}

bool Session::Greet(const Packet &p)
{
	const unsigned bit = 1u << p.seat;
	// Late: the match was opened with them, or without them, and an Open told them so.
	if (running_ || (ready_ & bit)) return true;
	costs_[p.seat] = p.costs;
	publicKeys_[p.seat] = p.publicKey;
	ready_ |= bit;
	return true;
}

// The room's owner decides as soon as it has heard from everybody still in the room, and the others only when who goes before them does not.
bool Session::Decide()
{
	if (!Started() || running_ || alone_ || Removed() || !error_.empty()) return true;
	const unsigned me = 1u << room_.local;
	unsigned here = mask_ & ~gone_ & ~absent_;
	unsigned turn = 0;
	const unsigned wait = room_.run ? kOpenAgainMs : kOpenMs;
	const bool late = time_ >= wait;
	for (unsigned n = 0; n <= kSeats; ++n) {
		const unsigned seat = n ? n - 1 : firstHost_;
		const unsigned bit = 1u << seat;
		if (seat >= kSeats || (n && seat == firstHost_) || !(here & bit)) continue;
		if (late && !(ready_ & bit)) continue;
		if (seat == room_.local) break;
		++turn;
		if (time_ < wait + turn * kNextMs) return true;
		silent_ |= bit;
		here &= ~bit;
	}
	if (here & ~ready_) {
		if (!late) return true;
		silent_ |= here & ~ready_;
		here &= ready_;
	}
	if (here == me) {
		if (CutOff()) {
			lost_ = true;
			LeaveLocally();
			return true;
		}
		// If the other one only stopped for a while, it is told, and leaves.
		if (silent_) {
			Packet p;
			p.kind = Kind::Exclude;
			p.remaining = me;
			p.next = p.oldest = first_;
			if (!Broadcast(std::move(p))) return false;
		}
		alone_ = true;
		return true;
	}
	Packet p;
	p.kind = Kind::Open;
	p.seat = p.decider = room_.local;
	p.remaining = here;
	p.owner = here & (1u << owner_) ? owner_ : room_.local;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!(here & (1u << i))) continue;
		p.roster[i] = room_.roster[i];
		p.keys[i] = publicKeys_[i];
		for (unsigned j = 0; j < kSeats; ++j) p.table[i][j] = here & (1u << j) ? costs_[i][j] : 0;
	}
	p.coordinator = Elect(here, p.owner, p.table).seat;
	return Open(std::move(p));
}

bool Session::Open(Packet p)
{
	const unsigned me = 1u << room_.local, from = 1u << p.seat;
	if (running_) {
		const bool same = p.remaining == opened_.remaining && p.decider == opened_.decider;
		if (same) joined_ |= from;
		if (same || !Better(p, opened_)) return true;
		// Somebody else's match goes on instead of this one, which has not run a turn yet.
		if (begun_ || inTick_) p.remaining &= ~me;
	}
	if (!(p.remaining & me)) {
		lost_ = running_;
		LeaveLocally();
		return true;
	}
	const auto election = Elect(p.remaining, p.owner, p.table);
	if (election.seat != p.coordinator || p.keys[room_.local] != publicKeys_[room_.local]) return Fail("coordinator disagreement");
	frames_.clear();
	early_.clear();
	excluded_ = 0;
	const uint64_t mine = room_.roster[room_.local];
	if (!running_) seated_ = room_.roster;
	room_.roster = p.roster;
	room_.roster[room_.local] = mine;
	costs_ = p.table;
	publicKeys_ = p.keys;
	election_ = election;
	mask_ = wireMask_ = ready_ = p.remaining;
	excluded_ = initial_ & ~mask_;
	joined_ = me | from;
	firstHost_ = room_.host = p.owner;
	if (!(mask_ & (1u << owner_))) owner_ = p.owner;
	if (!receiver_.Start(mask_, first_)) return Fail("invalid roster");
	silent_ = observed_ = 0;
	progress_ = time_;
	stateAt_.fill(time_);
	running_ = true;
	Frame first;
	first.tick = first_;
	frames_.push_back(std::move(first));
	opened_ = p;
	// Before anything else of this match, so whoever gets something of it knows it. Also to who is left out.
	p.seat = room_.local;
	return Broadcast(std::move(p));
}

bool Session::Defer(uint64_t peer, const std::string &wire)
{
	if (early_.size() >= kMaxEarly) return Fail("the first turn does not run");
	early_.emplace_back(peer, wire);
	return true;
}

// The first turn has run here: what came meanwhile is of the next ones.
bool Session::Begin()
{
	begun_ = true;
	if (room_.local == Coordinator() && !queue_.Start(mask_, receiver_.Next(), time_)) return Fail("cannot start turn queue");
	auto early = std::move(early_);
	early_.clear();
	for (const auto &m : early) {
		if (!Receive(m.first, m.second, last_)) return false;
		if (Removed()) break;
	}
	return true;
}
}
