// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/turnsession.h"

#include <algorithm>
#include <map>
#include <utility>

namespace turns {
namespace {
// No turns from the coordinator for as long as it would wait for another player.
constexpr unsigned kLostMs = kWindow * kStepMs;
constexpr unsigned kMigrationMs = 8000;
// A player with no news for this long is not slow but stuck: the others do not wait.
constexpr unsigned kMovingMs = 2000;
// Players whose last word came this close to each other fell silent at the same time.
constexpr unsigned kTogetherMs = 4000;
// Orders run from the signed copy of a turn while the player's own copy is on its way: half an hour of them, for two players who cannot
// reach each other but both reach the coordinator.
constexpr unsigned kMaxAwaiting = 16384;
// The coordinator's own orders never wait longer than this for the others', however bad their links are.
constexpr unsigned kMaxOwnDelayMs = 400;
}

bool Session::Start(const Room &room, unsigned tick, uint64_t now)
{
	*this = Session{};
	if (room.local >= kSeats || !room.roster[room.local] || (room.host < kSeats ? !room.roster[room.host] : !room.owner)) return Fail("invalid seats");
	room_ = room;
	firstHost_ = owner_ = room.host;
	first_ = tick;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!room.roster[i]) continue;
		if (std::count(room.roster.begin(), room.roster.end(), room.roster[i]) != 1) return Fail("invalid seats");
		mask_ |= 1u << i;
	}
	if (!receiver_.Start(mask_, tick)) return Fail("invalid roster");
	wireMask_ = initial_ = mask_;
	initial_ |= room.out & ((1u << kSeats) - 1);
	// Nobody publishes the first one.
	publishedFrom_ = tick + 1;
	nextState_.fill(tick);
	ready_ = 1u << room.local;
	costs_[room.local] = room.costs;
	last_ = now;
	Packet hello;
	if (!CreateKey(hello.publicKey)) return Fail("cannot create match key");
	publicKeys_[room.local] = hello.publicKey;
	hello.costs = room.costs;
	return Broadcast(std::move(hello));
}

bool Session::Fail(const std::string &reason)
{
	Abort(reason);
	return false;
}

bool Session::Diverge(const std::string &reason)
{
	diverged_ = true;
	return Fail(reason);
}

void Session::Hold(uint64_t now)
{
	last_ = now;
	progress_ = time_;
	since_ = observed_ = 0;
	stateAt_.fill(time_);
}

std::vector<Input> Session::TakePending()
{
	std::array<std::map<unsigned, Input>, kSeats> pending;
	for (auto &queue : inputs_) {
		for (Input &in : queue) pending[in.seat].emplace(in.sequence, std::move(in));
		queue.clear();
	}
	// A turn may carry an order whose own copy has not arrived.
	for (Frame &f : frames_) {
		for (Input &in : f.inputs) {
			if (Verify(in)) pending[in.seat].emplace(in.sequence, std::move(in));
		}
	}
	frames_.clear();
	std::vector<Input> out;
	for (auto &seat : pending) {
		for (auto &entry : seat) out.push_back(std::move(entry.second));
	}
	return out;
}

void Session::Retire(unsigned seat)
{
	if (seat < kSeats && seat != room_.local) gone_ |= 1u << seat;
}

void Session::Stall(unsigned seats)
{
	const unsigned me = 1u << room_.local;
	gone_ |= seats & ~me;
	silent_ |= seats & ~me;
	progress_ = time_;
	if (!(mask_ & ~gone_ & ~me) && CutOff()) {
		lost_ = true;
		LeaveLocally();
	}
}

// Nobody answers any more: whether it is this computer that lost the others, who go on without it. Several do not fall silent together by
// themselves, but between two players either may be the one, and only what Steam says of this computer's connection can tell. In doubt the
// match goes on here: whoever still has a connection must not lose it for the other's.
bool Session::CutOff() const
{
	if (!silent_ || offline_) return silent_ != 0;
	uint64_t last = 0;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (silent_ & (1u << i)) last = (std::max)(last, heardAt_[i]);
	}
	unsigned together = 0;
	for (unsigned i = 0; i < kSeats; ++i) together += (silent_ & (1u << i)) && last - heardAt_[i] <= kTogetherMs;
	return together > 1;
}

std::array<unsigned, kSeats> Session::Silent() const
{
	std::array<unsigned, kSeats> out{};
	const auto since = [this](uint64_t at) { return static_cast<unsigned>((std::min<uint64_t>)(time_ - at, 60000)); };
	if (split_.tick) return out;
	if (!running_) {
		for (unsigned i = 0; Started() && !alone_ && i < kSeats; ++i) {
			if (mask_ & ~ready_ & ~gone_ & ~absent_ & (1u << i)) out[i] = since(0);
		}
		return out;
	}
	if (!begun_) return out;
	const auto &m = move_;
	for (unsigned i = 0; i < kSeats; ++i) {
		const unsigned bit = 1u << i;
		if (i == room_.local || !(Destinations() & ~gone_ & bit)) continue;
		if (Migrating()) {
			const bool all = m.frozen == m.remaining;
			if (!all ? !(m.frozen & bit) : m.source != room_.local && m.cursor != m.target ? i == m.source : !(m.resumed & bit)) out[i] = since(progress_);
			continue;
		}
		if (i == Coordinator() && frames_.empty()) out[i] = since(progress_);
		// Two guests who cannot reach each other play all the same: past the time the coordinator would wait, it does hear from them.
		else if (receiver_.Next() > nextState_[i] && time_ - stateAt_[i] <= kLostMs) out[i] = since(stateAt_[i]);
	}
	return out;
}

unsigned Session::StepMs() const
{
	for (unsigned i = 0; i < kSeats; ++i) {
		if (i == room_.local || !(mask_ & (1u << i))) continue;
		if (receiver_.Next() >= nextState_[i] + kSlowBehind && time_ - stateAt_[i] < kMovingMs) return kSlowStepMs;
	}
	return kStepMs;
}

// How long a turn takes to reach a player and their state to come back, which is what their orders take to go and come back as a turn. The
// shortest of late counts: a computer that hangs for a moment is not farther away.
void Session::Measure(unsigned seat, unsigned tick)
{
	if (Migrating() || room_.local != Coordinator() || tick < publishedFrom_ || seat == room_.local) return;
	const unsigned took = static_cast<unsigned>((std::min<uint64_t>)(time_ - published_[tick % kWindow], 60000));
	unsigned &lag = lag_[seat];
	lag = !lag || took <= lag ? (std::max)(took, 1u) : lag + (took - lag + 63) / 64;
}

unsigned Session::OwnDelay() const
{
	if (!room_.even) return 0;
	unsigned sum = 0, players = 0;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (i == room_.local || !(mask_ & (1u << i)) || !lag_[i]) continue;
		sum += lag_[i];
		++players;
	}
	return players ? (std::min)(sum / players, kMaxOwnDelayMs) : 0;
}

void Session::Abort(const std::string &reason)
{
	if (Removed() || !error_.empty()) return;
	error_ = reason.empty() ? "session aborted" : reason;
	// Where the games differ, the others see it by themselves with the last state of this one.
	const bool different = diverged_ && (divergedMine_.tick || split_.tick);
	if (!different) output_.clear();
	if (mask_) {
		Packet p;
		p.kind = Kind::Abort;
		p.diverged = different;
		Broadcast(std::move(p));
	}
}

bool Session::Broadcast(Packet p)
{
	p.lobby = room_.lobby;
	p.match = room_.match ^ room_.run;
	p.mask = p.kind == Kind::Exclude ? mask_ : p.kind == Kind::Open ? initial_ : wireMask_;
	p.seat = room_.local;
	auto wire = Encode(p);
	if (wire.empty() || output_.size() >= kWindow * 4) return Fail("cannot encode turn message");
	output_.push_back(std::move(wire));
	return true;
}

unsigned Session::Recipients(const std::string &wire) const
{
	// Whoever is left out has to know it, if they can still hear.
	const Kind kind = wire.size() >= 24 ? static_cast<Kind>(wire[5]) : Kind::Abort;
	if (kind == Kind::Exclude || kind == Kind::Freeze || kind == Kind::Open)
		return static_cast<uint8_t>(wire[7]);
	if (kind == Kind::Split || kind == Kind::Verdict) return mask_;
	return Removed() ? 0 : Destinations();
}

void Session::LeaveLocally()
{
	const unsigned bit = 1u << room_.local;
	excluded_ |= bit;
	mask_ &= ~bit;
	running_ = false;
	output_.clear();
}

bool Session::Exclude(const Packet &p)
{
	if (!running_ || p.seat != Coordinator() || p.mask != mask_ || p.oldest < first_ ||
		p.next != receiver_.Next() + frames_.size() || nextState_[p.seat] != p.next)
		return Fail("invalid exclusion boundary");
	const unsigned dropped = mask_ & ~p.remaining;
	if (!dropped || (p.remaining & mask_) != p.remaining || !(p.remaining & (1u << Coordinator())))
		return Fail("invalid exclusion roster");
	if (room_.local == Coordinator() && !queue_.Reduce(p.remaining)) return Fail("cannot reduce turn queue");
	excluded_ |= dropped;
	mask_ = p.remaining;
	if (Removed()) {
		LeaveLocally();
		return true;
	}
	if (dropped & (1u << room_.host)) room_.host = Coordinator();
	observed_ = 0;
	if (!Migrating()) move_ = Migration{};
	for (unsigned i = 0; i < kSeats; ++i) {
		if (!(dropped & (1u << i))) continue;
		// Frames already published are immutable. They carry their own
		// signed copies, including any orders still in transit at the cut.
		inputs_[i].clear();
		awaitingDirect_[i].clear();
	}
	for (auto it = checks_.begin(); it != checks_.end();) {
		if (!split_.tick && (it->second.seen & mask_) == mask_) {
			++checked_;
			it = checks_.erase(it);
		} else ++it;
	}
	return true;
}

bool Session::CheckDeadline()
{
	// Only the coordinator decides, after the last receive pump and
	// immediately before the 129th outstanding turn would be published.
	const unsigned next = receiver_.Next();
	unsigned remaining = mask_;
	for (unsigned i = 0; i < kSeats; ++i) {
		if (i == room_.local || !(mask_ & (1u << i)) || next <= nextState_[i] || next - nextState_[i] < kWindow) continue;
		remaining &= ~(1u << i);
		if (time_ - stateAt_[i] >= kMovingMs) silent_ |= 1u << i;
	}
	if (remaining == mask_) return true;
	if (remaining == (1u << room_.local) && CutOff()) {
		lost_ = true;
		LeaveLocally();
		return false;
	}
	return Leave(remaining);
}

// The coordinator alone says who is no longer in the match, between two turns, so nobody has to stop and agree on it.
bool Session::Leave(unsigned remaining)
{
	const unsigned next = receiver_.Next();
	unsigned oldest = next;
	for (unsigned i = 0; i < kSeats; ++i) {
		if ((mask_ & ~remaining) & (1u << i)) oldest = (std::min)(oldest, nextState_[i]);
	}
	Packet p;
	p.kind = Kind::Exclude;
	p.seat = room_.local;
	p.mask = mask_;
	p.remaining = remaining;
	p.next = next;
	p.oldest = next - oldest > kWindow ? next - kWindow : oldest;
	progress_ = time_;
	return Broadcast(p) && Exclude(p);
}

std::vector<std::string> Session::TakeOutput()
{
	std::vector<std::string> out;
	out.swap(output_);
	return out;
}

bool Session::AdvanceClock(uint64_t now)
{
	if (now < last_) return Fail("local clock moved backwards");
	// A suspended game must not produce a burst of overdue frames on resume.
	time_ += std::min<uint64_t>(now - last_, kStepMs);
	last_ = now;
	const uint64_t idle = time_ - progress_;
	// Stopped on purpose: nobody is late.
	if (!running_ || split_.tick) return true;
	if (!begun_) {
		// The others play without this computer, which cannot run the first turn.
		if (idle > kLostMs) {
			lost_ = true;
			LeaveLocally();
		}
	} else if (Migrating()) {
		if (idle <= kMigrationMs) return true;
		const auto &m = move_;
		if (m.frozen != m.remaining) Stall(m.remaining & ~m.frozen);
		else if (m.source != kSeats && m.source != room_.local && m.cursor != m.target) Stall(1u << m.source);
		else Stall(m.remaining & ~m.resumed);
	} else if (room_.local != Coordinator() && idle > kLostMs) {
		Stall(1u << Coordinator());
	}
	return true;
}

bool Session::Receive(uint64_t peer, const std::string &wire, uint64_t now)
{
	if (Removed()) return true;
	if (!Started() || !error_.empty()) return false;
	if (!peer || peer == room_.roster[room_.local]) return true;
	const bool known = std::find(room_.roster.begin(), room_.roster.end(), peer) != room_.roster.end();
	Packet p;
	if (!Decode(wire, p)) return !known || Fail("invalid message");
	if (p.lobby != room_.lobby || p.match != (room_.match ^ room_.run)) return true;
	const unsigned bit = 1u << p.seat;
	// Also from who is not in this match: there may be two, and only one goes on.
	if (running_ && p.kind == Kind::Open && seated_[p.seat] == peer) return !alone_ && AdvanceClock(now) && !Removed() ? Open(std::move(p)) : error_.empty();
	if (!Introduce(peer, p)) return !known || !running_ || Fail("sender does not match the room");
	if (!(mask_ & bit)) return true;
	if (p.kind == Kind::Abort) {
		if (p.diverged && running_ && (joined_ & bit)) return Diverge("another player's game is not the same");
		gone_ |= bit;
		return true;
	}
	if (alone_) return true;
	if (p.kind == Kind::Ready || p.kind == Kind::Open) {
		if (!AdvanceClock(now) || Removed()) return error_.empty();
		heardAt_[p.seat] = time_;
		return p.kind == Kind::Open ? Open(std::move(p)) : Greet(p) && Decide();
	}
	if (p.kind == Kind::Exclude && p.remaining == bit && p.seat != Coordinator()) {
		// This computer stopped for so long that the last of the others went on by itself.
		lost_ = true;
		LeaveLocally();
		return true;
	}
	// From somebody who has not heard yet how the match opened, or plays another one.
	if (!(joined_ & bit)) return true;
	if (!begun_) {
		if (!AdvanceClock(now) || Removed()) return error_.empty();
		heardAt_[p.seat] = time_;
		if (p.kind != Kind::Exclude || (p.remaining & (1u << room_.local))) return Defer(peer, wire);
		LeaveLocally();
		return true;
	}
	if (split_.tick || p.kind == Kind::Split || p.kind == Kind::Verdict) {
		if (!AdvanceClock(now)) return false;
		heardAt_[p.seat] = time_;
		return Missed(std::move(p));
	}
	if (move_.source != kSeats && !(move_.remaining & bit)) return true;
	// Its turns are no longer taken once this computer stopped to agree on another coordinator, and who it left out goes with them.
	const bool resumed = (move_.resumed & bit) != 0;
	if (p.kind == Kind::Exclude && Migrating() && !(resumed && p.mask == move_.remaining)) {
		if (!(p.remaining & (1u << room_.local))) LeaveLocally();
		return true;
	}
	if (p.mask != (p.kind == Kind::Exclude ? mask_ : wireMask_)) {
		const bool marker = p.kind == Kind::Freeze || p.kind == Kind::Replay || p.kind == Kind::Resume;
		if (resumed && p.mask == move_.remaining) {
			// A new turn can overtake a different peer's final Resume.
			if (move_.future.size() >= kWindow * kSeats * 3) return Fail("unexpected turn roster");
			move_.future.push_back(std::move(p));
			return true;
		}
		// One of the two did not see the last agreement finish, because somebody left just then, and they are agreeing again. Orders and
		// states are the same whoever plays; turns come with the agreement.
		const bool older = (p.mask & wireMask_) == wireMask_, newer = (p.mask & wireMask_) == p.mask && Migrating();
		if (!marker && !older && !newer) return Fail("unexpected turn roster");
		if (p.kind == Kind::Frame || p.kind == Kind::Exclude) return true;
		if (!marker && p.kind != Kind::Input && p.kind != Kind::State) return Fail("unexpected turn roster");
	}
	if (!AdvanceClock(now)) return false;
	heardAt_[p.seat] = time_;
	return Removed() || Accept(std::move(p), now);
}

bool Session::Accept(Packet p, uint64_t now)
{
	const unsigned bit = 1u << p.seat;
	// From an agreement that somebody else leaving made void.
	if ((p.kind == Kind::Replay || p.kind == Kind::Resume) && p.remaining != move_.remaining) return true;
	if ((move_.resumed & bit) && p.kind != Kind::Freeze) return Fail("old traffic after resume");
	switch (p.kind) {
	case Kind::Exclude:
		return Exclude(p);
	case Kind::Freeze:
	case Kind::Resume:
		return Marker(p, now);
	case Kind::Replay:
		return Replay(std::move(p));
	case Kind::Input: {
		if ((move_.frozen & bit) || nextState_[p.seat] == first_ || p.input.seat != p.seat ||
			p.input.sequence != ++sequences_[p.seat])
			return Fail("invalid input sequence or backlog");
		auto &pending = awaitingDirect_[p.seat];
		if (!pending.empty()) {
			if (pending.front() != p.input.proof || !Verify(p.input)) return Fail("conflicting late input");
			pending.pop_front();
			return true;
		}
		if (inputs_[p.seat].size() >= kWindow + kInputCredit) return Fail("direct input backlog");
		inputs_[p.seat].push_back(p.input);
		if (!Migrating() && room_.local == election_.seat && !queue_.Submit(std::move(p.input), time_, p.seat == room_.local ? OwnDelay() : 0)) return Fail("coordinator input queue");
		return true;
	}
	case Kind::Frame:
		if (move_.frozen & bit) return Fail("frame after freeze");
		if (Migrating() && !(move_.remaining & bit)) return true;
		if (p.seat != election_.seat || frames_.size() >= kWindow || p.frame.tick != receiver_.Next() + frames_.size())
			return Fail("invalid frame source or tick");
		for (const Input &in : p.frame.inputs) {
			if (!(mask_ & (1u << in.seat))) return Fail("order after exclusion");
		}
		frames_.push_back(std::move(p.frame));
		return true;
	case Kind::State:
		if (!Migrating() && room_.local == election_.seat && static_cast<unsigned>(p.state.tick) >= receiver_.Next())
			return Fail("state before the coordinator published its turn");
		stateAt_[p.seat] = time_;
		Measure(p.seat, static_cast<unsigned>(p.state.tick));
		return CheckState(p.seat, p.state);
	default:
		return Fail("unknown message");
	}
}

bool Session::HasInputCredit() const
{
	return begun_ && running_ && !split_.tick && !Migrating() && error_.empty() && inputs_[room_.local].size() < kInFlight;
}

bool Session::Submit(Input input, uint64_t now)
{
	if (!running_ || !begun_ || split_.tick || Migrating() || !error_.empty() || !AdvanceClock(now) || Removed()) return false;
	Packet p;
	p.seat = room_.local;
	p.kind = Kind::Input;
	input.sequence = ++localSeq_;
	if (!Sign(input)) return Fail("cannot sign local batch");
	p.input = std::move(input);
	return Broadcast(p) && Accept(std::move(p), now);
}

bool Session::ConfirmInputs(const Frame &frame) const
{
	std::array<unsigned, kSeats> taken{};
	for (const Input &in : frame.inputs) {
		if (in.seat >= kSeats) return false;
		const unsigned at = taken[in.seat]++;
		if (at >= inputs_[in.seat].size()) {
			if (in.seat == room_.local || !Verify(in) || awaitingDirect_[in.seat].size() + kMaxBatches > kMaxAwaiting) return false;
			continue;
		}
		const Input &direct = inputs_[in.seat][at];
		if (in.sequence != direct.sequence || in.commands != direct.commands || in.packet != direct.packet || in.proof != direct.proof) return false;
	}
	return true;
}

bool Session::Next(uint64_t now, Frame &frame)
{
	if (!Started() || Removed() || !error_.empty() || !AdvanceClock(now) || !Decide() || !running_) return false;
	if (inTick_) return Fail("missing local state");
	if (split_.tick) {
		if (!Settle() || receiver_.Next() > split_.tick) return false;
	} else if (Migrating() && !Migrate(now)) return false;
	if (begun_ && !split_.tick && !Migrating() && election_.seat == room_.local && frames_.empty() && queue_.Due(time_)) {
		if (!CheckDeadline()) return false;
		Packet p;
		p.kind = Kind::Frame;
		if (!queue_.Pop(time_, p.frame, StepMs())) return Fail("cannot close frame");
		p.frame.dropped = Untold();
		published_[p.frame.tick % kWindow] = time_;
		if (!Broadcast(p)) return Fail("cannot close frame");
		frames_.push_back(std::move(p.frame));
	}
	if (frames_.empty()) return false;
	// A late direct copy must not stall a healthy peer. Verify the signed
	// batch carried in the frame and reconcile its direct copy on arrival.
	if (!ConfirmInputs(frames_.front()))
		return Diverge(Migrating() ? "invalid proof for departed player" : "canonical frame differs from direct input");
	// Nobody is told to have left twice, nor while still playing.
	if (frames_.front().dropped & (told_ | ~initial_ | Destinations())) return Diverge("a turn leaves out who is in the match");
	if (!receiver_.Accept(frames_.front())) return Fail("invalid frame sequence");
	told_ |= frames_.front().dropped;
	frame = std::move(frames_.front());
	frames_.pop_front();
	Remember(frame);
	for (const Input &in : frame.inputs) {
		if (!inputs_[in.seat].empty()) inputs_[in.seat].pop_front();
		else if (Destinations() & (1u << in.seat)) awaitingDirect_[in.seat].push_back(in.proof);
	}
	progress_ = time_;
	inTick_ = true;
	return true;
}

bool Session::CheckState(unsigned seat, SyncSnapshot state)
{
	// The players the sender counts are not part of the match: two computers may hear at different moments that somebody left.
	state.mask = 0;
	if (state.tick < 0 || static_cast<unsigned>(state.tick) != nextState_[seat]++) return Fail("state sequence");
	if (static_cast<unsigned>(state.tick) < unchecked_ || (split_.tick && static_cast<unsigned>(state.tick) > split_.tick)) return true;
	auto &check = checks_[state.tick];
	// Other senders can overtake the coordinator's roster notification. Two players who cannot reach each other still play while both reach
	// the coordinator, which compares everybody's.
	if (!split_.tick && checks_.size() > kWindow + kInputCredit) {
		if (room_.local == Coordinator()) return Fail("unconfirmed states");
		unchecked_ = checks_.begin()->first + 1;
		checks_.erase(checks_.begin());
		if (static_cast<unsigned>(state.tick) < unchecked_) return true;
	}
	check.states[seat] = state;
	const bool first = !check.seen;
	check.seen |= 1u << seat;
	if (first) {
		check.firstSeat = seat;
	} else {
		const SyncSnapshot &other = check.states[check.firstSeat];
		const std::string diff = SyncSnapshotDiff(other, state);
		if (!diff.empty()) {
			std::string why = "state mismatch on tick " + std::to_string(state.tick) + " in " + diff +
				" (seats " + std::to_string(check.firstSeat) + " and " + std::to_string(seat);
			if (other.counters[5] != state.counters[5])
				why += ", netcmds " + std::to_string(other.counters[5]) + " and " + std::to_string(state.counters[5]);
			if (!split_.tick || static_cast<unsigned>(state.tick) < split_.tick) {
				divergedMine_ = other;
				divergedOther_ = state;
			}
			return Part(static_cast<unsigned>(state.tick), why + ")");
		}
	}
	if (!split_.tick && (check.seen & mask_) == mask_) {
		++checked_;
		checks_.erase(state.tick);
	}
	return true;
}

bool Session::Record(const SyncSnapshot &state)
{
	if (!error_.empty()) return false;
	if (!inTick_ || state.tick < 0 || static_cast<unsigned>(state.tick) != receiver_.Next() - 1) return Fail("wrong local state tick");
	inTick_ = false;
	Packet p;
	p.kind = Kind::State;
	p.state = state;
	p.state.mask = wireMask_;
	const SyncSnapshot mine = p.state;
	// Sent before it is compared: if the games differ, the others have to be able to tell too.
	return Broadcast(std::move(p)) && CheckState(room_.local, mine) && (begun_ || Begin());
}
}
