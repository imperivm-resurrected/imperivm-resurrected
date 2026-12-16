// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnsession.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace {
using namespace turns;

constexpr unsigned kFirst = 20, kPlayers = 4, kAll = (1u << kPlayers) - 1;
constexpr uint64_t Id(unsigned seat) { return 10000000000ull + seat; }

struct View {
	unsigned mask = kAll, owner = 0;
};

struct Delivery {
	unsigned from, to;
	std::string wire;
};

enum class Fault { None, History, State, Proof };

Input Batch(unsigned seat, unsigned seq)
{
	return {seat, seq, 2, std::to_string(seat) + '\0' + std::to_string(seq)};
}

struct Peer {
	Session session;
	View view;
	unsigned sent = 0, next = kFirst;
	std::array<unsigned, kPlayers> applied{};
	std::vector<std::array<unsigned, kPlayers>> history;

	bool Step(uint64_t now, unsigned stop)
	{
		Frame frame;
		if (next == stop || !session.Next(now, frame)) return session.Error().empty();
		CHECK_EQ(frame.tick, next);
		SyncSnapshot state;
		state.tick = static_cast<int32_t>(next++);
		state.clock = frame.tick * kStepMs;
		state.speed = 1000;
		state.turn = kStepMs;
		for (const Input &input : frame.inputs) {
			if (input.seat >= kPlayers) return false;
			const Input expected = Batch(input.seat, ++applied[input.seat]);
			CHECK_EQ(input.sequence, expected.sequence);
			CHECK_EQ(input.packet, expected.packet);
			CHECK_EQ(input.commands, expected.commands);
		}
		history.push_back(applied);
		for (unsigned i = 0; i < kPlayers; ++i) state.counters[i] = applied[i];
		return session.Record(state);
	}
};

// Each link is FIFO. The slow seat has a 500 ms round trip. Steam membership
// notifications arrive independently, up to three polls apart.
struct Match {
	unsigned slow;
	std::array<Peer, kPlayers> peers;
	std::multimap<uint64_t, Delivery> transit;
	View current, previous;
	uint64_t now = 0, changed = 0;
	unsigned replays = 0, missing = 0;
	Fault fault = Fault::None;
	std::string error;

	unsigned Delay(unsigned from, unsigned to) const { return from == slow || to == slow ? 250 : 15; }
	bool Alive(unsigned seat) const { return current.mask & (1u << seat); }

	explicit Match(unsigned lagged) : slow(lagged)
	{
		for (unsigned i = 0; i < kPlayers; ++i) {
			Room room;
			room.lobby = 71;
			room.match = 902;
			room.local = i;
			for (unsigned j = 0; j < kPlayers; ++j) {
				room.roster[j] = Id(j);
				if (i != j) room.costs[j] = static_cast<uint16_t>(2 * Delay(i, j));
			}
			CHECK(peers[i].session.Start(room, kFirst, now));
		}
	}

	bool Failed(unsigned seat)
	{
		error = "seat " + std::to_string(seat) + " at " + std::to_string(now) + " ms: " + peers[seat].session.Error();
		return false;
	}

	void Alter(Delivery &d, const Packet &packet)
	{
		Packet changedPacket = packet;
		if (fault == Fault::State && packet.kind == Kind::State) {
			changedPacket.state.counters[0] ^= 1;
		} else if (fault == Fault::History && packet.kind == Kind::Resume) {
			changedPacket.history ^= 1;
		} else if (fault == Fault::Proof && packet.kind == Kind::Replay && d.to == slow) {
			bool changedProof = false;
			for (auto &input : changedPacket.frame.inputs) {
				if (Alive(input.seat) || input.sequence != missing) continue;
				input.proof[0] ^= 1;
				changedProof = true;
				break;
			}
			if (!changedProof) return;
		} else {
			return;
		}
		d.wire = Encode(changedPacket);
		CHECK(!d.wire.empty());
		CHECK(d.wire != Encode(packet));
		fault = Fault::None;
	}

	bool Run(unsigned duration, unsigned stop = 0)
	{
		const uint64_t end = now + duration;
		for (; now < end; now += 5) {
			while (!transit.empty() && transit.begin()->first <= now) {
				const auto &d = transit.begin()->second;
				if (Alive(d.to) && !peers[d.to].session.Receive(Id(d.from), d.wire, now)) return Failed(d.to);
				transit.erase(transit.begin());
			}
			for (unsigned i = 0; i < kPlayers; ++i) {
				if (!Alive(i)) continue;
				auto &peer = peers[i];
				auto &s = peer.session;
				if (now % 250 == 0) {
					const View v = now < changed + i * 250 ? previous : peer.view;
					if (!s.Observe(v.mask, v.owner, now)) return Failed(i);
				}
				const unsigned before = peer.next;
				if (!peer.Step(now, stop)) return Failed(i);
				if (!stop && before != peer.next && !s.Migrating() && !s.Submit(Batch(i, ++peer.sent), now)) return Failed(i);
				for (const auto &wire : s.TakeOutput()) {
					Packet packet;
					CHECK(Decode(wire, packet));
					if (packet.kind == Kind::Replay) ++replays;
					if (packet.kind == Kind::Frame) CHECK_EQ(i, s.Coordinator());
					for (unsigned j = 0; j < kPlayers; ++j) {
						if (j == i || !Alive(j) || !(s.Destinations() & (1u << j))) continue;
						Delivery d{i, j, wire};
						if (fault != Fault::None) Alter(d, packet);
						transit.emplace(now + Delay(i, j), d);
					}
				}
			}
		}
		return true;
	}

	bool Play(unsigned duration, unsigned stop = 0)
	{
		const bool ok = Run(duration, stop);
		Check(ok, error);
		return ok;
	}

	// Simulate the process dying halfway through a broadcast. One survivor
	// has already executed this frame. Another must recover it from a peer.
	void CutLastFrame(unsigned from)
	{
		auto cut = transit.end();
		unsigned tick = 0;
		for (auto it = transit.begin(); it != transit.end(); ++it) {
			const auto &d = it->second;
			Packet p;
			if (d.from != from || d.to != slow || !Decode(d.wire, p) || p.kind != Kind::Frame) continue;
			cut = it;
			tick = p.frame.tick;
		}
		CHECK(cut != transit.end());
		bool executed = false;
		for (unsigned i = 0; i < kPlayers; ++i) {
			if (i != from && peers[i].next > tick) executed = true;
		}
		CHECK(executed);
		while (cut != transit.end()) {
			if (cut->second.from == from && cut->second.to == slow) cut = transit.erase(cut);
			else ++cut;
		}
	}

	void CutAll(unsigned from)
	{
		for (auto it = transit.begin(); it != transit.end();) {
			const auto &d = it->second;
			if (d.from != from || d.to != slow) {
				++it;
				continue;
			}
			Packet p;
			CHECK(Decode(d.wire, p));
			if (p.kind == Kind::Input) {
				for (unsigned i = 0; i < kPlayers; ++i) {
					if (i != from && i != slow && peers[i].applied[from] >= p.input.sequence) missing = p.input.sequence;
				}
			}
			it = transit.erase(it);
		}
		CHECK(missing != 0);
	}

	void Drop(unsigned seat, unsigned owner)
	{
		previous = current;
		current = {current.mask & ~(1u << seat), owner};
		changed = now;
		for (auto &peer : peers) peer.view = current;
	}

	void Verify(unsigned coordinator)
	{
		for (unsigned i = 0; i < kPlayers; ++i) {
			if (!Alive(i)) continue;
			const auto &s = peers[i].session;
			CHECK_EQ(s.Mask(), current.mask);
			CHECK_EQ(s.Owner(), current.owner);
			CHECK_EQ(s.Coordinator(), coordinator);
			CHECK(!s.Migrating());
			CHECK(s.Error().empty());
		}
	}

	void Drain()
	{
		unsigned stop = 0;
		for (unsigned i = 0; i < kPlayers; ++i) {
			if (Alive(i) && peers[i].next > stop) stop = peers[i].next;
		}
		stop += 20;
		if (!Play(5000, stop)) return;
		CHECK(transit.empty());
		for (unsigned i = 0; i < kPlayers; ++i) {
			if (!Alive(i)) continue;
			const auto &peer = peers[i];
			CHECK_EQ(peer.next, stop);
			CHECK_EQ(peer.session.Checked(), stop - kFirst);
			CHECK(peer.history == peers[current.owner].history);
			for (unsigned j = 0; j < kPlayers; ++j) {
				if (Alive(j)) CHECK_EQ(peer.applied[j], peers[j].sent);
			}
		}
	}
};

void Departure(unsigned slow, unsigned initial, unsigned leaving, unsigned owner, unsigned expected)
{
	Match match(slow);
	if (!match.Play(5000)) return;
	match.Verify(initial);
	const auto before = match.peers[owner].next;
	const bool interrupted = leaving == initial;
	if (interrupted) match.CutLastFrame(leaving);
	match.Drop(leaving, owner);
	if (!match.Play(6500)) return;
	match.Verify(expected);
	CHECK(match.peers[owner].next > before + 10);
	if (interrupted) CHECK(match.replays > 0);

	// A delayed Abort from the retired roster cannot end the new session.
	Packet old;
	old.kind = Kind::Abort;
	old.lobby = 71;
	old.match = 902;
	old.mask = kAll;
	old.seat = leaving;
	CHECK(match.peers[owner].session.Receive(Id(leaving), Encode(old), match.now));
	match.Drain();
}

void TwoDepartures()
{
	Match match(3);
	if (!match.Play(5000)) return;
	match.Drop(0, 3);
	if (!match.Play(6000)) return;
	match.Verify(1);
	match.Drop(1, 3);
	if (!match.Play(6000)) return;
	match.Verify(3);
	match.Drain();
}

void LostDirectInput(bool tamper)
{
	Match match(3);
	if (!match.Play(5000)) return;
	match.CutAll(0);
	match.Drop(0, 3);
	if (tamper) {
		match.fault = Fault::Proof;
		CHECK(!match.Run(6000));
		CHECK(match.fault == Fault::None);
		CHECK_EQ(match.peers[3].session.Mask(), kAll);
		CHECK(match.peers[3].session.Error().find("invalid proof for departed player") != std::string::npos);
		return;
	}
	if (!match.Play(6500)) return;
	match.Verify(1);
	CHECK(match.replays > 0);
	match.Drain();
}

void BriefAbsence()
{
	Match match(0);
	if (!match.Play(5000)) return;
	match.peers[2].view.mask &= ~(1u << 1);
	if (!match.Play(500)) return;
	match.peers[2].view = match.current;
	if (!match.Play(3000)) return;
	match.Verify(1);
	match.Drain();
}

void Disagreement(bool owner)
{
	Match match(3);
	if (!match.Play(5000)) return;
	match.Drop(0, 1);
	if (owner) match.peers[3].view.owner = 2;
	else match.peers[3].view.mask &= ~(1u << 2);
	CHECK(!match.Run(20000));
	for (unsigned i = 1; i < kPlayers; ++i) CHECK_EQ(match.peers[i].session.Mask(), kAll);
}

void DifferentHistory()
{
	Match match(3);
	if (!match.Play(5000)) return;
	match.Drop(0, 3);
	match.fault = Fault::History;
	CHECK(!match.Run(6000));
	CHECK(match.error.find("migration history mismatch") != std::string::npos);
}

void DivergenceAfterHandoff()
{
	Match match(0);
	if (!match.Play(5000)) return;
	match.Drop(1, 0);
	if (!match.Play(6500)) return;
	match.Verify(2);
	match.fault = Fault::State;
	CHECK(!match.Run(1000));
	CHECK(match.error.find("state mismatch") != std::string::npos);
}

// Optional timing sweep. Cut the departing player's last link to the
// slow survivor or, if the slow player leaves, to the next active seat.
void TimingMatrix()
{
	unsigned rounds = 0;
	for (bool cut : {false, true}) {
		for (unsigned lag = 0; lag < kPlayers; ++lag) {
			for (unsigned left = 0; left < kPlayers; ++left) {
				const unsigned start = lag == 0 ? 1 : 0;
				const unsigned owner = left == 0 ? 3 : 0;
				const unsigned receiver = lag == left ? (lag + 1) % kPlayers : lag;
				unsigned expected = start;
				if (left == start) expected = owner == lag ? (lag == 3 ? 1 : 2) : owner;
				for (unsigned ms = 2000; ms < 3000; ms += 55) {
					Match match(lag);
					if (!match.Play(ms)) return;
					if (cut) {
						auto msg = match.transit.begin();
						while (msg != match.transit.end()) {
							if (msg->second.from == left && msg->second.to == receiver) msg = match.transit.erase(msg);
							else ++msg;
						}
					}
					match.Drop(left, owner);
					if (match.Play(6000)) {
						match.Verify(expected);
						match.Drain();
					}
					if (test::g_failed) {
						std::printf("slow %u, left %u at %u ms, cut %d\n", lag, left, ms, int(cut));
						return;
					}
					++rounds;
				}
			}
		}
	}
	std::printf("Timing matrix completed %u rounds\n", rounds);
}
}

int main(int argc, char **argv)
{
	if (argc == 2 && std::string(argv[1]) == "--matrix") {
		TimingMatrix();
		return test::Summary("turnmigration --matrix");
	}
	Departure(3, 0, 0, 3, 1); // Owner and coordinator leave together.
	Departure(0, 1, 1, 0, 2); // Slow owner keeps the room.
	Departure(0, 1, 0, 3, 1); // Coordinator stays despite a new owner.
	Departure(3, 0, 3, 0, 0); // Only the slow guest leaves.
	LostDirectInput(false);
	LostDirectInput(true);
	TwoDepartures();
	BriefAbsence();
	Disagreement(true);
	Disagreement(false);
	DifferentHistory();
	DivergenceAfterHandoff();
	return test::Summary("turnmigration");
}
