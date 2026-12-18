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
	if (a.tick != b.tick || a.inputs.size() != b.inputs.size()) return false;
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
	// Steam may still list the lagging seat until its game thread exits.
	// This is not a second departure and must not freeze the survivors.
	mask &= ~excluded_;
	if (owner < kSeats && (excluded_ & (1u << owner))) owner = Coordinator();
	if (owner >= kSeats || !(mask & (1u << owner)) || !(mask & (1u << room_.local)) || (mask & mask_) != mask)
		return Fail("invalid Steam membership");
	if (Migrating()) {
		if (move_.remaining != mask || move_.owner != owner) return Fail("membership changed during migration");
		return true;
	}
	if (mask == mask_) {
		observed_ = 0;
		if (running_) room_.host = owner;
		return true;
	}
	if (mask != observed_ || owner != owner_) {
		observed_ = mask;
		owner_ = owner;
		since_ = now;
		return true;
	}
	if (now - since_ < kGraceMs || inTick_ || !running_ || receiver_.Next() == first_) return true;
	if (!(mask & (mask - 1))) return Fail("fewer than two players remain");
	Packet p;
	p.kind = Kind::Freeze;
	p.seat = room_.local;
	p.owner = owner;
	p.remaining = mask;
	p.next = receiver_.Next();
	p.coordinator = (mask & (1u << Coordinator())) ? Coordinator() : Elect(mask, owner, costs_).seat;
	return Marker(p, now) && Broadcast(std::move(p));
}

bool Session::Marker(const Packet &p, uint64_t now)
{
	auto &m = move_;
	const unsigned bit = 1u << p.seat;
	if (!(p.remaining & (1u << room_.local)) || p.next != nextState_[p.seat] || p.next <= first_)
		return Fail("invalid migration checkpoint");
	if (!m.remaining) {
		m.remaining = p.remaining;
		m.owner = p.owner;
		m.election = (p.remaining & (1u << Coordinator())) ? election_ : Elect(p.remaining, p.owner, costs_);
	}
	if (p.remaining != m.remaining || p.owner != m.owner || p.coordinator != m.election.seat)
		return Fail("migration disagreement");
	if (p.kind == Kind::Freeze) {
		if ((m.frozen & bit) || p.history) return Fail("invalid freeze");
		m.frozen |= bit;
		m.at[p.seat] = p.next;
	} else {
		if (!(m.frozen & bit) || (m.resumed & bit) || (m.resumed && (m.end != p.next || m.digest != p.history)))
			return Fail("migration history mismatch");
		m.resumed |= bit;
		m.end = p.next;
		m.digest = p.history;
	}
	progress_ = now;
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
			if (i == history_.end() || !SameFrame(*i, f)) return Fail("conflicting replay");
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
		p.owner = m.owner;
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
	if (!receiver_.Reduce(m.remaining)) return Fail("invalid resumed roster");
	wireMask_ = mask_ = ready_ = confirmed_ = m.remaining;
	room_.host = m.owner;
	election_ = m.election;
	proposed_ = Coordinator();
	if (room_.local == Coordinator() && !queue_.Start(mask_, m.target, time_, receiver_.Consumed()))
		return Fail("cannot restart turn queue");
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
	progress_ = now;
	for (auto &p : future) {
		if (!Accept(std::move(p), now)) return false;
	}
	return true;
}
}
