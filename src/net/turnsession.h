// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/syncdiag.h"
#include "net/turnelection.h"
#include "net/turnqueue.h"
#include "net/turnwire.h"

namespace turns {
struct Room {
	uint64_t lobby = 0, match = 0;
	// Not 0 in a match that everybody loaded again, or its messages would be taken for those of the time before.
	uint64_t run = 0;
	// The initial Steam owner, as this computer sees it. Session tracks ownership changes independently.
	// Its seat is kSeats while nobody knows which one it is: the owner says it, as every player does.
	unsigned local = 0, host = 0;
	uint64_t owner = 0;
	std::array<uint64_t, kSeats> roster{};
	LinkCosts costs{};
	// A match of the league: the coordinator's own orders wait what everybody else's take to go and come back.
	bool even = false;
	// When the players' games differ, everybody stops until all of them load the same copy, instead of closing the match: how many times it
	// was done already, and the game's clock of the last one.
	bool repair = false;
	unsigned repairs = 0;
	uint32_t repairedAt = 0;
	// Whose army nobody plays in the match that was loaded again, since they left while it stopped: they are told as dropped.
	unsigned out = 0;
};

class Session {
public:
	bool Start(const Room &room, unsigned tick, uint64_t now);
	bool Receive(uint64_t peer, const std::string &wire, uint64_t now);
	bool Observe(unsigned mask, unsigned owner, uint64_t now);
	bool Migrating() const { return (move_.frozen & (1u << room_.local)) != 0; }
	unsigned Mask() const { return mask_; }
	unsigned Destinations() const { return Migrating() ? move_.remaining : mask_; }
	unsigned Recipients(const std::string &wire) const;
	unsigned Excluded() const { return excluded_; }
	bool Removed() const { return (excluded_ & (1u << room_.local)) != 0; }
	// Out because nobody else answered here, not because the others left this computer behind.
	bool LostTouch() const { return lost_; }
	// This computer has no connection to Steam: when nobody answers, it is the one cut off.
	void Offline(bool offline) { offline_ = offline; }
	// For how long nothing has come from each player the match, or their part in it, waits for: 0 for whoever is up to date.
	std::array<unsigned, kSeats> Silent() const;
	// Who played at the start and is not in the match any more, without any turn run here having said so.
	unsigned Untold() const { return initial_ & ~mask_ & ~told_; }
	unsigned QueuedFrames() const { return static_cast<unsigned>(frames_.size()); }
	bool HasInputCredit() const;
	unsigned Owner() const { return room_.host; }
	bool Submit(Input input, uint64_t now);
	// A false return without a failure means the game should poll again.
	bool Next(uint64_t now, Frame &frame);
	bool Record(const SyncSnapshot &state);
	void Abort(const std::string &reason);
	const std::string &Error() const { return error_; }
	unsigned Checked() const { return checked_; }
	// The next turn of which each player has to say that it ran.
	const std::array<unsigned, kSeats> &NextStates() const { return nextState_; }
	unsigned Coordinator() const { return election_.seat; }
	const char *ElectionReason() const { return election_.reason; }
	bool Started() const { return mask_ != 0; }
	// Who plays is decided. Begun: and the first turn has run here.
	bool Running() const { return running_; }
	bool Begun() const { return begun_; }
	// Who the players are, once each one has said which seat is theirs.
	const std::array<uint64_t, kSeats> &Roster() const { return room_.roster; }
	// What stands for a player nobody has been recognised as yet.
	static constexpr uint64_t Unknown(unsigned seat) { return seat + 1; }
	static constexpr bool Known(uint64_t peer) { return peer > kSeats; }
	// Every other player left: there is no one to agree with any more.
	bool Alone() const { return alone_; }
	// The players' games differ. Any other error is this computer's own, and the others go on without it.
	bool Diverged() const { return diverged_; }
	// The turn on which they did, and the two states; its tick is 0 when it was not the states that differed.
	const SyncSnapshot &DivergedMine() const { return divergedMine_; }
	const SyncSnapshot &DivergedOther() const { return divergedOther_; }
	// Not 0: the players' games differ on that turn. Each computer stops after running it, without leaving the match or taking anybody out,
	// until everybody loads the same copy.
	unsigned SplitTick() const { return split_.tick; }
	struct Copy {
		// 0 until it is decided; it grows when another player has to give it. The seats that have it, who gives it and who decided it.
		unsigned round = 0, group = 0, donor = kSeats, decider = kSeats;
	};
	const Copy &Chosen() const { return split_.copy; }
	unsigned Local() const { return room_.local; }
	// It ran here already: this computer's game does not move any more.
	bool Halted() const { return split_.tick && !inTick_ && receiver_.Next() > split_.tick; }
	// Who can still load the match again, this computer included.
	unsigned Staying() const { return mask_ & ~gone_; }
	// How the game of each player was on that turn, of those who said it.
	unsigned SplitStates(std::array<SyncSnapshot, kSeats> &states) const;
	const std::string &SplitReason() const { return split_.why; }
	// Why the match was closed instead, on the computer that decided it.
	const char *Refusal() const { return split_.refusal; }
	// This computer could not give its copy: somebody else has to.
	void Unable();
	// There is no way to repair it: the match closes, as when it cannot be repaired.
	void GiveUp(const std::string &reason);
	// This player left by an order of the match, run by everyone on the same turn: no need to wait for the room to say it.
	void Retire(unsigned seat);
	// The orders received and not run yet, by seat and in the order each player gave them.
	std::vector<Input> TakePending();
	// The match is stopped for everybody (a player is coming back): the time meanwhile does not count.
	void Hold(uint64_t now);
	std::vector<std::string> TakeOutput();

private:
	struct Check {
		std::array<SyncSnapshot, kSeats> states;
		unsigned seen = 0, firstSeat = 0;
	};
	struct Split {
		unsigned tick = 0, players = 0, failed = 0;
		// Since when somebody has to decide: first, or again because who gave the copy was lost.
		uint64_t since = 0;
		bool lost = false;
		Copy copy;
		std::string why;
		const char *refusal = "";
	};
	bool Fail(const std::string &reason);
	bool Diverge(const std::string &reason);
	bool Leave(unsigned remaining);
	unsigned StepMs() const;
	void Measure(unsigned seat, unsigned tick);
	unsigned OwnDelay() const;
	void Stall(unsigned seats);
	bool CutOff() const;
	Election Successor(unsigned remaining) const;
	bool Freeze(unsigned remaining, uint64_t now);
	bool Broadcast(Packet packet);
	bool Accept(Packet packet, uint64_t now);
	bool Hello();
	bool Introduce(uint64_t peer, const Packet &p);
	bool Greet(const Packet &p);
	bool Decide();
	bool Open(Packet p);
	bool Defer(uint64_t peer, const std::string &wire);
	bool Begin();
	bool CheckState(unsigned seat, SyncSnapshot state);
	bool CheckDeadline();
	bool Part(unsigned tick, const std::string &why);
	bool Missed(Packet p);
	bool Settle();
	bool Choose(const Packet &p);
	bool Exclude(const Packet &p);
	void LeaveLocally();
	bool AdvanceClock(uint64_t now);
	bool ConfirmInputs(const Frame &frame) const;
	struct Migration {
		unsigned remaining = 0, frozen = 0, resumed = 0;
		Election election;
		std::array<unsigned, kSeats> at{};
		unsigned source = kSeats, target = 0, cursor = 0, sender = kSeats;
		uint64_t digest = 0;
		unsigned end = 0;
		std::deque<Frame> replay;
		std::deque<Packet> future;
	};
	bool Marker(const Packet &p, uint64_t now);
	bool Mark(const Packet &p);
	bool Restart(uint64_t now);
	bool Replay(Packet p);
	bool Migrate(uint64_t now);
	bool FinishMigration(uint64_t now);
	void Remember(const Frame &frame);
	bool CreateKey(Proof &publicKey);
	bool Sign(Input &in) const;
	bool Verify(const Input &in) const;
	struct Keys;
	std::shared_ptr<Keys> keys_;
	std::array<Proof, kSeats> publicKeys_{};

	Migration move_;
	Split split_;
	std::deque<Frame> history_;
	uint64_t digest_ = 14695981039346656037ull;
	unsigned observed_ = 0, owner_ = 0, firstHost_ = 0;
	uint64_t since_ = 0;
	// Out for good, though the room or the coordinator have not said it yet.
	unsigned gone_ = 0;
	bool alone_ = false, diverged_ = false, lost_ = false, offline_ = false;
	// Who stopped answering without the room saying that they left, and when each player was last heard.
	unsigned silent_ = 0;
	std::array<uint64_t, kSeats> heardAt_{};

	Room room_;
	CostTable costs_{};
	Election election_;
	// Before the match opens: who the room says is not in it. Then: how it opened, who passed that on, which is what makes the rest of what
	// they send part of it, and what came before the first turn ran here.
	unsigned absent_ = 0, joined_ = 0;
	Packet opened_;
	std::array<uint64_t, kSeats> seated_{};
	std::deque<std::pair<uint64_t, std::string>> early_;
	// Input/state packets from a third peer can overtake an exclusion.
	// Keep their wire roster stable until the next ordinary migration.
	unsigned wireMask_ = 0, excluded_ = 0;
	unsigned initial_ = 0, told_ = 0;
	// When the coordinator published each turn, since which one, and how long each player's word of having run it takes to come back.
	std::array<uint64_t, kWindow> published_{};
	unsigned publishedFrom_ = 0;
	std::array<unsigned, kSeats> lag_{};
	unsigned mask_ = 0, ready_ = 0, localSeq_ = 0, checked_ = 0, first_ = 0;
	// time_ only counts while this computer runs, and every wait is measured with it: one that was suspended does not blame the others.
	uint64_t time_ = 0, last_ = 0, progress_ = 0, helloAt_ = 0;
	bool running_ = false, begun_ = false, inTick_ = false;
	TurnQueue queue_;
	Receiver receiver_;
	std::array<std::deque<Input>, kSeats> inputs_;
	std::array<std::deque<Proof>, kSeats> awaitingDirect_;
	std::array<unsigned, kSeats> sequences_{}, nextState_{};
	std::array<uint64_t, kSeats> stateAt_{};
	std::deque<Frame> frames_;
	std::map<unsigned, Check> checks_;
	// The states of the turns before this one are no longer compared here.
	unsigned unchecked_ = 0;
	SyncSnapshot divergedMine_, divergedOther_;
	std::vector<std::string> output_;
	std::string error_;
};
}
