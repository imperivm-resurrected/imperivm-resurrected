// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/turnsession.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace turns {
namespace {
constexpr unsigned kGraceMs = 1000;

bool SameFrame(const Frame &a, const Frame &b)
{
	if (a.tick != b.tick || a.dropped != b.dropped || a.inputs.size() != b.inputs.size()) return false;
	for (unsigned i = 0; i < a.inputs.size(); ++i) {
		const auto &x = a.inputs[i], &y = b.inputs[i];
		if (x.seat != y.seat || x.sequence != y.sequence || x.commands != y.commands || x.packet != y.packet || x.proof != y.proof) return false;
	}
	return true;
}
}

void Session::Remember(const Frame &frame)
{
	// An additional divergence check over the exact ordered batches, independent
	// of the game's counters. This checksum is not an authentication mechanism.
	auto mix = [&](uint64_t value) { digest_ = (digest_ ^ value) * 1099511628211ull; };
	mix(frame.tick);
	mix(frame.dropped);
	mix(frame.inputs.size());
	for (const Input &in : frame.inputs) {
		mix(in.seat);
		mix(in.sequence);
		mix(in.commands);
		mix(in.packet.size());
		for (unsigned char c : in.packet) mix(c);
	}
	if (history_.size() == kWindow) history_.pop_front();
	history_.push_back(frame);
}

bool Session::Observe(unsigned mask, unsigned owner, uint64_t now)
{
	if (Removed()) return true;
	if (!Started() || !error_.empty() || !AdvanceClock(now)) return false;
	if (Removed()) return true;
	const unsigned me = 1u << room_.local;
	if (!(mask & me)) return Fail("invalid Steam membership");
	if (!running_ && !alone_ && time_ >= helloAt_ && !Hello()) return false;
	if (split_.tick) {
		if (owner < kSeats && (mask & (1u << owner))) owner_ = owner;
		const unsigned missing = Staying() & ~mask;
		if (missing != observed_) {
			observed_ = missing;
			since_ = now;
		}
		if (missing && now - since_ >= kGraceMs) gone_ |= missing;
		return Settle();
	}
	// Steam may still list who already left the match, and lists again who is coming back to it: neither plays this one.
	mask &= (Migrating() ? move_.remaining : mask_) & ~gone_;
	if (owner < kSeats && (mask & (1u << owner))) owner_ = owner;
	if (!Migrating() && (mask & (1u << owner_))) room_.host = owner_;
	if (mask == (Migrating() ? move_.remaining : mask_) && mask != me) {
		observed_ = absent_ = 0;
		return Decide();
	}
	if (mask != observed_) {
		observed_ = mask;
		since_ = now;
	}
	const unsigned lost = mask_ & ~mask;
	if (((lost & ~gone_) && now - since_ < kGraceMs) || inTick_) return true;
	if (!running_) {
		absent_ = lost;
		return Decide();
	}
	// First everybody runs the first turn, which waits for nobody.
	if (!begun_) return true;
	if (mask == me) {
		if (CutOff()) {
			lost_ = true;
			LeaveLocally();
			return true;
		}
		if (running_ && (mask_ & silent_)) {
			// Whoever fell silent may only have stopped for a while. Told of it, they leave and can come back, instead of going on by themselves
			// as well.
			Packet p;
			p.kind = Kind::Exclude;
			p.remaining = me;
			p.next = p.oldest = receiver_.Next();
			if (!Broadcast(std::move(p))) return false;
		}
		alone_ = true;
		return true;
	}
	if (mask & (1u << Coordinator()) && !Migrating()) {
		// The turns go on: the coordinator is the one to leave out whoever is gone.
		return room_.local != Coordinator() || !frames_.empty() || Leave(mask);
	}
	if (move_.remaining && move_.remaining != mask) {
		// Another player already proposed who goes on: whoever either of them misses is out.
		gone_ |= mask & ~move_.remaining;
		mask &= move_.remaining;
		if (move_.remaining != mask && !Restart(now)) return false;
		if (mask == me || Removed()) return true;
	}
	return Freeze(mask, now);
}

// The same on every computer, whatever the room says at that moment: only the players left and what was agreed at the start count.
Election Session::Successor(unsigned remaining) const
{
	unsigned host = firstHost_;
	if (!(remaining & (1u << host))) {
		for (host = 0; host < kSeats && !(remaining & (1u << host));) ++host;
	}
	return Elect(remaining, host, costs_);
}

bool Session::Freeze(unsigned remaining, uint64_t now)
{
	Packet p;
	p.kind = Kind::Freeze;
	p.seat = room_.local;
	p.remaining = remaining;
	p.next = receiver_.Next();
	p.owner = p.coordinator = Successor(remaining).seat;
	return Marker(p, now) && (Removed() || Broadcast(std::move(p)));
}

// The agreement was made for players who are not all there any more. Another computer may have finished it all the same, if the one who left
// said goodbye to it and not to this one: what it sent since then still counts, except for its turns, which the next agreement brings.
bool Session::Restart(uint64_t now)
{
	auto future = std::move(move_.future);
	move_ = Migration{};
	for (auto &p : future) {
		if (p.kind == Kind::Frame || p.kind == Kind::Exclude) continue;
		if (!Accept(std::move(p), now)) return false;
		if (Removed()) return true;
	}
	return true;
}

bool Session::Marker(const Packet &p, uint64_t now)
{
	auto &m = move_;
	if (!(p.remaining & (1u << room_.local))) {
		LeaveLocally();
		return true;
	}
	if (p.next != nextState_[p.seat] || p.next <= first_) return Fail("invalid migration checkpoint");
	if (p.kind == Kind::Freeze && p.seat != room_.local && !Migrating() && (p.remaining & (1u << Coordinator()))) {
		// Whoever sends it did not see the last agreement finish, the one that chose this coordinator. Nobody can take its turns and that
		// player's too: everybody agrees again.
		const unsigned both = p.remaining & mask_;
		if (both == p.remaining && !Mark(p)) return false;
		return both == (1u << room_.local) || Freeze(both, now);
	}
	if (p.kind == Kind::Freeze && m.remaining && p.remaining != m.remaining) {
		// Somebody else left meanwhile. The agreement starts again with those who are left, and one on more players is void: whoever proposed
		// it proposes again once it knows.
		const bool mine = Migrating();
		if (mine) gone_ |= m.remaining & ~p.remaining;
		if (p.remaining & ~m.remaining) return true;
		if (!Restart(now)) return false;
		// What was waiting may have brought an agreement on even fewer.
		if (Removed() || (move_.remaining && move_.remaining != p.remaining)) return true;
		if (!Mark(p)) return false;
		return !mine || Migrating() || Freeze(p.remaining, now);
	}
	return Mark(p);
}

bool Session::Mark(const Packet &p)
{
	auto &m = move_;
	const unsigned bit = 1u << p.seat;
	if (!m.remaining) {
		m.remaining = p.remaining;
		m.election = Successor(p.remaining);
	}
	if (p.remaining != m.remaining || p.coordinator != m.election.seat) return Fail("migration disagreement");
	if (p.kind == Kind::Freeze) {
		if ((m.frozen & bit) || p.history) return Fail("invalid freeze");
		m.frozen |= bit;
		m.at[p.seat] = p.next;
	} else {
		if (!(m.frozen & bit) || (m.resumed & bit) || (m.resumed && (m.end != p.next || m.digest != p.history)))
			return Diverge("migration history mismatch");
		m.resumed |= bit;
		m.end = p.next;
		m.digest = p.history;
	}
	progress_ = time_;
	return true;
}

bool Session::Replay(Packet p)
{
	auto &m = move_;
	if (!(m.frozen & (1u << p.seat)) || (m.sender != kSeats && m.sender != p.seat) ||
		m.replay.size() >= kWindow || p.frame.tick >= m.at[p.seat]) return Fail("invalid migration replay");
	m.sender = p.seat;
	m.replay.push_back(std::move(p.frame));
	return true;
}

bool Session::Migrate(uint64_t now)
{
	auto &m = move_;
	if (m.frozen != m.remaining) return false;
	if (m.source == kSeats) {
		// Choose the longest executed prefix, with native seat as a tie breaker.
		// Discard proposals that nobody still in the match has executed.
		m.cursor = receiver_.Next();
		for (unsigned i = 0; i < kSeats; ++i) {
			if (!(m.remaining & (1u << i))) continue;
			m.cursor = (std::min)(m.cursor, m.at[i]);
			if (m.at[i] > m.target) {
				m.source = i;
				m.target = m.at[i];
			}
		}
		if (m.target - m.cursor > kWindow) return Fail("migration outside replay window");
		frames_.clear();
		if (m.source == room_.local) {
			for (const Frame &f : history_) {
				if (f.tick < m.cursor) continue;
				if (f.tick != m.cursor++) return Fail("missing migration history");
				Packet packet;
				packet.kind = Kind::Replay;
				packet.frame = f;
				packet.remaining = m.remaining;
				if (!Broadcast(std::move(packet))) return false;
			}
			if (m.cursor != m.target) return Fail("incomplete migration history");
		}
	}
	if (m.sender != kSeats && m.sender != m.source) return Fail("unexpected replay sender");
	while (!m.replay.empty()) {
		const Frame &f = m.replay.front();
		if (f.tick != m.cursor++ || f.tick >= m.target) return Fail("wrong replay tick");
		if (f.tick < receiver_.Next()) {
			const auto i = std::find_if(history_.begin(), history_.end(), [&](const Frame &old) { return old.tick == f.tick; });
			if (i == history_.end() || !SameFrame(*i, f)) return Diverge("conflicting replay");
		} else {
			frames_.push_back(std::move(m.replay.front()));
		}
		m.replay.pop_front();
	}
	if (m.cursor != m.target) return false;
	// Let Next and Record execute the missing suffix through the normal
	// direct-sender, sequence, native command and state checks.
	if (receiver_.Next() < m.target) return !frames_.empty();
	if (!(m.resumed & (1u << room_.local))) {
		Packet p;
		p.kind = Kind::Resume;
		p.seat = room_.local;
		p.remaining = m.remaining;
		p.owner = m.election.seat;
		p.coordinator = m.election.seat;
		p.next = m.target;
		p.history = digest_;
		if (!Marker(p, now) || !Broadcast(std::move(p))) return false;
	}
	if (m.resumed != m.remaining) return false;
	return FinishMigration(now);
}

bool Session::FinishMigration(uint64_t now)
{
	auto &m = move_;
	for (const auto &entry : checks_) {
		if (entry.first >= m.target) continue;
		if ((entry.second.seen & m.remaining) != m.remaining) return Fail("incomplete migration state");
		++checked_;
	}
	checks_.clear();
	if (m.remaining != wireMask_ && !receiver_.Reduce(m.remaining)) return Fail("invalid resumed roster");
	excluded_ |= mask_ & ~m.remaining;
	wireMask_ = mask_ = ready_ = joined_ = m.remaining;
	room_.host = (mask_ & (1u << owner_)) ? owner_ : m.election.seat;
	election_ = m.election;
	if (room_.local == Coordinator() && !queue_.Start(mask_, m.target, time_, receiver_.Consumed()))
		return Fail("cannot restart turn queue");
	publishedFrom_ = m.target;
	lag_ = {};
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!(mask_ & (1u << i))) {
			inputs_[i].clear();
			awaitingDirect_[i].clear();
			room_.roster[i] = 0;
			continue;
		}
		if (nextState_[i] != m.target) return Fail("unconfirmed migration tick");
		// Every survivor has the direct batches that preceded each Freeze.
		// The receiver already removed exactly those in the executed prefix.
		if (room_.local == Coordinator()) {
			for (const Input &in : inputs_[i]) {
				if (!queue_.Submit(in, time_)) return Fail("cannot restore pending inputs");
			}
		}
	}
	auto future = std::move(m.future);
	move_ = Migration{};
	observed_ = 0;
	progress_ = time_;
	stateAt_.fill(time_);
	for (auto &p : future) {
		if (!(mask_ & (1u << p.seat))) continue;
		if (!Accept(std::move(p), now)) return false;
	}
	return true;
}
}
