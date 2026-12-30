// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnsampling.h"
#include "net/turnsession.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <random>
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

enum class Fault { None, History, State, Proof, NetCommands };

Input Batch(unsigned seat, unsigned seq)
{
	return {seat, seq, 2, std::to_string(seat) + '\0' + std::to_string(seq)};
}

struct Peer {
	Session session;
	Room room;
	View view;
	unsigned sent = 0, next = kFirst;
	std::array<unsigned, kSeats> applied{};
	std::vector<std::array<unsigned, kSeats>> history;
	// Who each turn says is out, and all of them so far.
	std::vector<unsigned> drops;
	unsigned out = 0;
	// From that turn on, its game is another one.
	unsigned oddFrom = 0, odd = 0;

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
			if (input.seat >= kSeats || !room.roster[input.seat]) return false;
			const Input expected = Batch(input.seat, ++applied[input.seat]);
			CHECK_EQ(input.sequence, expected.sequence);
			CHECK_EQ(input.packet, expected.packet);
			CHECK_EQ(input.commands, expected.commands);
		}
		history.push_back(applied);
		CHECK(!(frame.dropped & out));
		drops.push_back(frame.dropped);
		out |= frame.dropped;
		// The game does something for each of them: on another turn, it would no longer be the same.
		state.speed += out;
		for (unsigned i = 0; i < kSeats; ++i) state.counters[i] = applied[i];
		if (oddFrom && frame.tick >= oddFrom) state.counters[1] ^= odd << 20;
		return session.Record(state);
	}
};

// Each link is FIFO. The slow seat has a 500 ms round trip. Steam membership
// notifications arrive a poll later for each successive seat.
struct Match {
	unsigned slow;
	std::vector<Peer> peers;
	std::multimap<uint64_t, Delivery> transit;
	View current, previous;
	uint64_t specLobby = 0;
	int viewers = 0;
	uint64_t now = 0, changed = 0;
	unsigned replays = 0, missing = 0, opens = 0, freezes = 0;
	Fault fault = Fault::None;
	std::string error;
	// A computer that stops with an error does not end the simulation: the others are told and go on.
	bool closes = false;
	unsigned closed = 0, aborts = 0, divergedAborts = 0;
	// Computers that stop answering, still in the room, until that moment, and those that need this long for each turn.
	std::array<uint64_t, kSeats> hungUntil{}, turnMs{}, busyUntil{};
	// Two seats that no longer reach each other, and one without a connection.
	unsigned cut = 0, isolated = kSeats;
	// Uneven links: the usual delay of each one, how much it varies, and when its last message arrives (they never overtake each other).
	bool uneven = false;
	std::array<std::array<unsigned, kSeats>, kSeats> usual{}, varies{};
	std::array<std::array<uint64_t, kSeats>, kSeats> arrives{};
	std::mt19937 weather;

	unsigned Delay(unsigned from, unsigned to) const { return from == slow || to == slow ? 250 : 15; }
	uint64_t Arrival(unsigned from, unsigned to)
	{
		if (!uneven) return now + Delay(from, to);
		uint64_t at = now + usual[from][to] + weather() % (varies[from][to] + 1);
		// Now and then something is lost and has to be sent again.
		if (weather() % 100 == 0) at += 200 + weather() % 600;
		// Never at the same moment as a computer that answers again, which is a multiple of 5 and one more.
		return arrives[from][to] = (std::max)(arrives[from][to], (at + 4) / 5 * 5);
	}
	bool Alive(unsigned seat) const { return current.mask & (1u << seat); }

	OnlineRoom Lobby(const Room &room, View view) const
	{
		OnlineRoom lobby;
		lobby.id = lobby.info.id = room.lobby;
		lobby.info.owner = room.roster[view.owner];
		lobby.owner = room.local == view.owner;
		lobby.info.specLobby = specLobby;
		lobby.info.spectators = lobby.info.watching = viewers;
		lobby.info.specDelay = specLobby ? 30 : 0;
		for (unsigned i = kSeats; i-- > 0;) {
			if (!(view.mask & (1u << i))) continue;
			OnlineMember m;
			m.id = room.roster[i];
			m.owner = i == view.owner;
			m.me = i == room.local;
			lobby.members.push_back(m);
		}
		return lobby;
	}

	void Sample(Room &room) const
	{
		const auto lobby = Lobby(room, current);
		std::vector<NetPeerStat> stats;
		for (const auto &m : lobby.members) {
			if (m.me) continue;
			NetPeerStat link;
			link.id = m.id;
			link.connected = true;
			link.quality = 1.0f;
			link.ping = m.id == Id(slow) || room.local == slow ? 500 : 30;
			stats.push_back(link);
		}
		LobbySamples samples;
		samples.Observe(lobby, 17, stats, 0);
		CHECK(samples.Matches(room, 17, 100));
		room.costs = samples.Read(room, 17, stats, 100);
	}

	explicit Match(unsigned lagged, unsigned count = kPlayers, uint64_t broadcast = 0)
		: slow(lagged), peers(count), current{(1u << count) - 1, 0}, previous(current), specLobby(broadcast)
	{
		for (unsigned i = 0; i < count; ++i) {
			auto &room = peers[i].room;
			peers[i].view = current;
			room.lobby = 71;
			room.match = 902;
			room.local = i;
			for (unsigned j = 0; j < count; ++j) room.roster[j] = Id(j);
			Sample(room);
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
		} else if (fault == Fault::NetCommands && packet.kind == Kind::State && packet.state.tick == 21) {
			changedPacket.state.counters[5] ^= 1;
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
				const auto d = transit.begin()->second;
				if (now < hungUntil[d.to]) {
					transit.erase(transit.begin());
					transit.emplace(hungUntil[d.to], d);
					continue;
				}
				if (Alive(d.to) && !(closed & (1u << d.to)) && !peers[d.to].session.Alone() && !peers[d.to].session.Receive(Id(d.from), d.wire, now) && !closes) return Failed(d.to);
				transit.erase(transit.begin());
			}
			for (unsigned i = 0; i < peers.size(); ++i) {
				if (!Alive(i) || (closed & (1u << i)) || now < hungUntil[i] || peers[i].session.Removed() || peers[i].session.Alone()) continue;
				auto &peer = peers[i];
				auto &s = peer.session;
				if (now % 250 == 0) {
					const View v = now < changed + i * 250 ? previous : peer.view;
					auto lobby = Lobby(peer.room, v);
					lobby.info.playing = true;
					lobby.info.startedMs = peer.room.match;
					unsigned mask, owner;
					if (!Membership(lobby, peer.room, Id(i), mask, owner)) {
						error = "invalid player lobby";
						return false;
					}
					if (!s.Observe(mask, owner, now) && !closes) return Failed(i);
				}
				const unsigned before = peer.next;
				if (now >= busyUntil[i] && !peer.Step(now, stop) && !closes) return Failed(i);
				if (before != peer.next) busyUntil[i] = now + turnMs[i];
				if (!stop && before != peer.next && s.HasInputCredit() && !s.Submit(Batch(i, ++peer.sent), now)) return Failed(i);
				if (!s.Error().empty()) closed |= 1u << i;
				for (const auto &wire : s.TakeOutput()) {
					Packet packet;
					CHECK(Decode(wire, packet));
					CHECK_EQ(packet.lobby, peer.room.lobby);
					if (packet.kind == Kind::Open) ++opens;
					if (packet.kind == Kind::Freeze) ++freezes;
					if (packet.kind == Kind::Replay) ++replays;
					if (packet.kind == Kind::Abort) ++aborts;
					if (packet.kind == Kind::Abort && packet.diverged) ++divergedAborts;
					if (packet.kind == Kind::Frame) CHECK_EQ(i, s.Coordinator());
					for (unsigned j = 0; j < peers.size(); ++j) {
						if (j == i || !Alive(j) || i == isolated || j == isolated || cut == ((1u << i) | (1u << j)) || !(s.Recipients(wire) & (1u << j))) continue;
						Delivery d{i, j, wire};
						if (fault != Fault::None) Alter(d, packet);
						transit.emplace(Arrival(i, j), d);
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
		for (unsigned i = 0; i < peers.size(); ++i) {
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
				for (unsigned i = 0; i < peers.size(); ++i) {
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
		for (unsigned i = 0; i < peers.size(); ++i) {
			if (!Alive(i)) continue;
			const auto &s = peers[i].session;
			CHECK_EQ(s.Mask(), current.mask);
			CHECK_EQ(s.Destinations(), current.mask);
			CHECK_EQ(s.Owner(), current.owner);
			CHECK_EQ(s.Coordinator(), coordinator);
			CHECK(!s.Migrating());
			CHECK(s.Error().empty());
		}
	}

	void Drain()
	{
		unsigned stop = 0;
		for (unsigned i = 0; i < peers.size(); ++i) {
			if (Alive(i) && peers[i].next > stop) stop = peers[i].next;
		}
		stop += 20;
		if (!Play(5000, stop)) return;
		CHECK(transit.empty());
		for (unsigned i = 0; i < peers.size(); ++i) {
			if (!Alive(i)) continue;
			const auto &peer = peers[i];
			CHECK_EQ(peer.next, stop);
			CHECK_EQ(peer.session.Checked(), stop - kFirst);
			CHECK(peer.history == peers[current.owner].history);
			CHECK(peer.drops == peers[current.owner].drops);
			CHECK_EQ(peer.out, ((1u << peers.size()) - 1) & ~peer.session.Mask());
			CHECK_EQ(peer.session.Untold(), 0u);
			for (unsigned j = 0; j < peers.size(); ++j) {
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
	match.Verify(2);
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

// The room may say its owner at another moment on each computer: it does not count. Whoever one player misses is out for all.
void Disagreement(bool owner)
{
	Match match(3);
	if (!match.Play(5000)) return;
	match.Drop(0, 1);
	if (owner) match.peers[3].view.owner = 2;
	else match.peers[3].view.mask &= ~(1u << 2);
	if (!match.Play(20000)) return;
	CHECK_EQ(match.peers[2].session.Removed(), !owner);
	for (unsigned i : {1u, 3u}) CHECK_EQ(match.peers[i].session.Mask(), owner ? 14u : 10u);
	CHECK(match.peers[1].history == match.peers[3].history || match.peers[1].next != match.peers[3].next);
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

// The players' games are no longer the same, in a room where everybody may load the same copy again.
struct Parted {
	Match match;

	// One letter for each seat, as from `tick` on: who has the same one plays the same game.
	explicit Parted(const std::string &games, unsigned slow = 0, bool league = false, unsigned repairs = 0, uint32_t repairedAt = 0, unsigned tick = 60)
		: match(slow, static_cast<unsigned>(games.size()))
	{
		match.closes = true;
		for (unsigned i = 0; i < games.size(); ++i) {
			auto &peer = match.peers[i];
			peer.room.repair = true;
			peer.room.even = league;
			peer.room.repairs = repairs;
			peer.room.repairedAt = repairedAt;
			peer.oddFrom = tick;
			peer.odd = static_cast<unsigned>(games[i] - 'a');
			CHECK(peer.session.Start(peer.room, kFirst, 0));
		}
	}

	unsigned All() const { return (1u << match.peers.size()) - 1; }

	// Until everybody still there has stopped, or `ms`.
	void Until(unsigned ms, bool chosen)
	{
		for (unsigned t = 0; t < ms; t += 50) {
			CHECK(match.Run(50));
			bool all = true;
			for (unsigned i = 0; i < match.peers.size(); ++i) {
				if (!match.Alive(i) || (match.closed & (1u << i))) continue;
				const auto &s = match.peers[i].session;
				all = all && s.SplitTick() && (!chosen || s.Chosen().round);
			}
			if (all) return;
		}
		Check(false, "not everybody stopped");
	}

	void Agreed(unsigned group, unsigned donor, unsigned round = 1, unsigned tick = 60)
	{
		CHECK_EQ(match.divergedAborts, 0u);
		CHECK_EQ(match.closed, 0u);
		for (unsigned i = 0; i < match.peers.size(); ++i) {
			if (!match.Alive(i)) continue;
			const auto &s = match.peers[i].session;
			CHECK(s.Error().empty() && !s.Removed() && !s.Alone() && !s.Diverged());
			CHECK_EQ(s.SplitTick(), tick);
			CHECK(s.Halted());
			CHECK_EQ(s.Chosen().round, round);
			CHECK_EQ(s.Chosen().group, group);
			CHECK_EQ(s.Chosen().donor, donor);
			CHECK_EQ(s.Mask(), All());
			const auto silent = s.Silent();
			CHECK(silent == decltype(silent){});
		}
	}

	void Closed()
	{
		for (unsigned i = 0; i < match.peers.size(); ++i) {
			if (match.Alive(i)) CHECK(match.peers[i].session.Diverged() && !match.peers[i].session.Error().empty());
		}
	}
};

void OneCopyForAll()
{
	const auto agree = [](const char *games, unsigned group, unsigned donor, bool league = false) {
		const unsigned count = static_cast<unsigned>(std::string(games).size());
		for (unsigned slow = 0; slow < count; ++slow) {
			Parted p(games, slow, league);
			p.Until(8000, true);
			CHECK(p.match.Run(20000));
			p.Agreed(group, donor);
			// All of them ran the turn of the difference; whoever noticed it late, some more.
			for (const auto &peer : p.match.peers) CHECK(peer.next > 60 && peer.next < 75);
			CHECK_EQ(p.match.aborts, 0u);
		}
	};
	agree("aaba", 11, 0);
	agree("baaa", 14, 1);
	agree("abbcccda", 0x38, 3);
	agree("ab", 1, 0);
	agree("aabb", 3, 0);
	agree("cbbaa", 6, 1);
	agree("abaaaaaa", 0xfd, 0);
	agree("aaba", 11, 0, true);
	agree("baaa", 14, 1, true);
	agree("aab", 3, 0, true);
	const auto close = [](const char *games, bool league, unsigned repairs = 0, uint32_t at = 0) {
		Parted p(games, 1, league, repairs, at);
		CHECK(p.match.Run(12000));
		p.Closed();
		// Everybody knows of which turn to keep what their computer did.
		for (const auto &peer : p.match.peers) CHECK_EQ(peer.session.SplitTick(), 60u);
	};
	close("ab", true);
	close("aabb", true);
	close("aabc", true);
	// The turn of the difference is at 7.2 s of the game's clock.
	close("aab", false, 1, 0);
	close("aab", false, 3, 0);
	// Loading it again fails on one of them: it is over for all.
	Parted p("aab");
	p.Until(8000, true);
	p.match.peers[1].session.GiveUp("no room on the disk");
	CHECK(p.match.Run(2000));
	p.Closed();
}

// With the same game everywhere, where it can be repaired and where it cannot are the same match.
void NothingToRepair()
{
	Match plain(1, 4), able(1, 4);
	for (auto &peer : able.peers) {
		peer.room.repair = true;
		CHECK(peer.session.Start(peer.room, kFirst, 0));
	}
	CHECK(plain.Play(12000) && able.Play(12000));
	for (unsigned i = 0; i < 4; ++i) {
		CHECK(able.peers[i].next > kFirst + 60);
		CHECK_EQ(able.peers[i].next, plain.peers[i].next);
		CHECK_EQ(able.peers[i].session.Checked(), plain.peers[i].session.Checked());
		CHECK_EQ(able.peers[i].session.SplitTick(), 0u);
		CHECK(!able.peers[i].session.Halted());
	}
}

// Neither the second one too soon nor the fourth, but the ones between them.
void Again()
{
	for (unsigned repairs = 1; repairs <= 3; ++repairs) {
		Parted p("aab", 0, false, repairs, 1200, 520);
		p.match.Run(70000);
		if (repairs == 3) p.Closed();
		else p.Agreed(3, 0, 1, 520);
	}
}

// Without a room where it can be done, as always.
void NoRepair()
{
	Parted p("aaba");
	for (auto &peer : p.match.peers) {
		peer.room.repair = false;
		CHECK(peer.session.Start(peer.room, kFirst, 0));
	}
	CHECK(p.match.Run(12000));
	p.Closed();
	CHECK(p.match.divergedAborts > 0);
	for (const auto &peer : p.match.peers) CHECK_EQ(peer.session.SplitTick(), 0u);
}

void SomebodyLeavesMeanwhile()
{
	// Who gives the copy, once decided: the next one with it, and when none is left it closes.
	Parted p("aaba");
	p.Until(8000, true);
	p.match.Drop(0, 1);
	CHECK(p.match.Run(9000));
	p.Agreed(11, 1, 2);
	p.match.Drop(1, 2);
	CHECK(p.match.Run(9000));
	p.Agreed(11, 3, 3);
	p.match.Drop(3, 2);
	CHECK(p.match.Run(9000));
	CHECK(p.match.peers[2].session.Alone() && p.match.peers[2].session.Error().empty());
	{
		Parted q("aabbb");
		q.Until(8000, true);
		q.Agreed(28, 2);
		for (unsigned seat : {2u, 3u, 4u}) {
			q.match.Drop(seat, 0);
			CHECK(q.match.Run(5000));
		}
		q.Closed();
	}
	// It fails, without leaving.
	{
		Parted q("aaba", 2);
		q.Until(8000, true);
		q.match.peers[0].session.Unable();
		CHECK(q.match.Run(3000));
		q.Agreed(11, 1, 2);
		q.match.peers[1].session.Unable();
		q.match.peers[3].session.Unable();
		CHECK(q.match.Run(3000));
		q.Closed();
	}
	// While it is decided: whoever decides, and somebody who has not said anything.
	for (unsigned seat = 0; seat < 4; ++seat) {
		for (unsigned ms : {0u, 50u, 200u}) {
			Parted q("aaab", 2);
			q.Until(8000, false);
			CHECK(q.match.Run(ms + 5));
			q.match.Drop(seat, seat == 0 ? 1 : 0);
			CHECK(q.match.Run(25000));
			const auto &copy = q.match.peers[seat == 1 ? 2 : 1].session.Chosen();
			CHECK(copy.round && copy.donor < kSeats && copy.donor != seat);
			q.Agreed(copy.group, copy.donor, copy.round);
		}
	}
	// By their own will.
	{
		Parted q("aaba", 2);
		q.Until(8000, true);
		q.match.peers[0].session.Abort("left the match");
		CHECK(q.match.Run(3000));
		CHECK_EQ(q.match.divergedAborts, 0u);
		q.match.current.mask &= ~1u;
		q.match.closed = 0;
		for (unsigned i : {1u, 2u, 3u}) CHECK_EQ(q.match.peers[i].session.Chosen().donor, 1u);
	}
	// The other side leaves: a normal match goes on with whoever stays, and one of the league is nobody's.
	for (bool league : {false, true}) {
		Parted q("aab", 0, league);
		q.Until(8000, true);
		q.match.Drop(0, 1);
		CHECK(q.match.Run(300));
		q.match.Drop(1, 2);
		CHECK(q.match.Run(9000));
		CHECK_EQ(q.match.peers[2].session.Alone(), !league);
		CHECK_EQ(q.match.peers[2].session.Diverged(), league);
	}
}

void NoticedLateOrNotAtAll()
{
	// Two guests who cannot reach each other: what one has to know comes through the others.
	{
		Parted p("aaba", 0);
		p.match.cut = (1u << 2) | (1u << 3);
		p.Until(20000, true);
		p.Agreed(11, 0);
	}
	// A computer some turns behind runs the turn of the difference before it stops, and its word counts.
	{
		Parted p("abab", 0, true);
		p.match.peers[1].odd = 0;
		p.match.turnMs[2] = 170;
		p.Until(20000, true);
		p.Agreed(15 & ~8u, 0);
		CHECK_EQ(p.match.peers[2].next, 61u);
	}
	// One that does not answer: the others decide without it, and it knows when it wakes up.
	{
		Parted p("aaab", 0);
		CHECK(p.match.Run(4600));
		p.match.hungUntil[2] = p.match.now + 10001;
		CHECK(p.match.Run(9000));
		CHECK_EQ(p.match.peers[0].session.Chosen().round, 1u);
		CHECK_EQ(p.match.peers[0].session.Chosen().group, 3u);
		CHECK_EQ(p.match.peers[2].session.Chosen().round, 0u);
		CHECK(p.match.Run(4000));
		p.Agreed(3, 0);
	}
	// The one who decides does not answer: the next one does it.
	{
		Parted p("aaab", 3);
		// Everybody has the turn of the difference, and the one who decides nothing yet of how it was for the others.
		for (unsigned t = 0; t < 8000 && p.match.peers[0].next <= 60; t += 5) CHECK(p.match.Run(5));
		p.match.hungUntil[0] = p.match.now + 20001;
		CHECK(p.match.Run(12000));
		for (unsigned i : {1u, 2u, 3u}) CHECK_EQ(p.match.peers[i].session.Chosen().decider, 1u);
		CHECK(p.match.Run(12000));
		p.Agreed(p.match.peers[1].session.Chosen().group, p.match.peers[1].session.Chosen().donor);
	}
}

// The match that everybody loaded: whoever left while it was stopped is told as dropped on its first published turn.
void LeftWhileStopped()
{
	Match match(1, 3);
	for (auto &peer : match.peers) {
		peer.room.run = 5;
		peer.room.out = 0x28;
		CHECK(peer.session.Start(peer.room, kFirst, 0));
	}
	if (!match.Play(6000)) return;
	for (const auto &peer : match.peers) {
		CHECK_EQ(peer.session.Mask(), 7u);
		CHECK_EQ(peer.session.Untold(), 0u);
		CHECK_EQ(peer.out, 0x28u);
		CHECK_EQ(peer.drops[0], 0u);
		CHECK_EQ(peer.drops[1], 0x28u);
	}
}

// Any games, any moment, and players who crash meanwhile: whoever stays agrees on one copy, or it closes for all of them.
void AnyDifference(unsigned seed)
{
	std::mt19937 rng(seed);
	const auto pick = [&](unsigned n) { return static_cast<unsigned>(rng() % n); };
	const unsigned count = 2 + pick(7);
	std::string games;
	for (unsigned i = 0; i < count; ++i) games += static_cast<char>('a' + (pick(3) ? 0 : 1 + pick(2)));
	if (games.find_first_not_of(games[0]) == std::string::npos) games[pick(count)] ^= 3;
	Parted p(games, pick(count), pick(3) == 0, 0, 0, 25 + pick(60));
	auto &match = p.match;
	CHECK(match.Run(1000 + pick(1600) * 5));
	for (unsigned leavers = pick(count); leavers--;) {
		const unsigned seat = pick(count), rest = match.current.mask & ~(1u << seat);
		if (!match.Alive(seat) || !rest) continue;
		unsigned owner = 0;
		while (!(rest & (1u << owner))) ++owner;
		std::array<uint64_t, kSeats> cut;
		for (auto &at : cut) at = match.now + pick(60) * 5;
		for (auto it = match.transit.begin(); it != match.transit.end();) {
			if (it->second.from == seat && it->first >= cut[it->second.to]) it = match.transit.erase(it);
			else ++it;
		}
		match.Drop(seat, owner);
		CHECK(match.Run(5 * pick(600)));
	}
	CHECK(match.Run(60000));
	unsigned left = 0, closed = 0, donor = kSeats, round = 0, lone = 0;
	bool same = true;
	for (unsigned i = 0; i < count; ++i) {
		const auto &s = match.peers[i].session;
		if (!match.Alive(i) || s.Removed()) continue;
		left |= 1u << i;
		if (!s.Error().empty()) {
			Check(s.Diverged(), "seed " + std::to_string(seed) + ": " + s.Error());
			closed |= 1u << i;
			continue;
		}
		if (s.Alone()) {
			lone |= 1u << i;
			continue;
		}
		same = same && (!round || (s.Chosen().round == round && s.Chosen().donor == donor));
		round = s.Chosen().round;
		donor = s.Chosen().donor;
	}
	CHECK(same);
	CHECK(!closed || closed == left);
	CHECK(!lone || lone == left);
	if (round) CHECK(match.Alive(donor));
}

// Team assignments are game data. Both teams share the same eight-seat
// turn stream, while viewers belong to an independent Steam lobby.
void EightWithSpectators(unsigned slow, unsigned initial, unsigned leaving, unsigned owner, unsigned expected)
{
	Match match(slow, kSeats, 77);
	Packet viewer;
	viewer.lobby = match.peers[0].room.lobby;
	viewer.match = match.peers[0].room.match;
	viewer.mask = match.current.mask;
	const auto fromViewer = [&](Kind kind) {
		viewer.kind = kind;
		const auto wire = Encode(viewer);
		CHECK(!wire.empty());
		for (auto &p : match.peers) CHECK(p.session.Receive(Id(kSeats), wire, match.now));
	};
	fromViewer(Kind::Ready);
	if (!match.Play(2600)) return;
	match.Verify(initial);
	CHECK_EQ(match.opens, kSeats);
	std::array<unsigned, kSeats> next{};
	for (unsigned i = 0; i < kSeats; ++i) next[i] = match.peers[i].next;
	match.viewers = 5;
	fromViewer(Kind::Abort);
	if (!match.Play(1200)) return;
	match.specLobby = 78;
	match.viewers = 2;
	if (!match.Play(1200)) return;
	for (unsigned i = 0; i < kSeats; ++i) CHECK_EQ(match.peers[i].next, next[i] + 2400 / kStepMs);
	CHECK_EQ(match.freezes, 0u);
	match.Verify(initial);

	if (initial == leaving) match.CutAll(leaving);
	match.Drop(leaving, owner);
	if (leaving == 0) {
		match.specLobby = 0;
		match.viewers = 0;
	}
	if (!match.Play(7500)) return;
	match.Verify(expected);
	// Only losing the coordinator stops the turns.
	const unsigned stopped = initial == leaving ? kSeats - 1 : 0;
	CHECK_EQ(match.freezes, stopped);
	if (initial == leaving) CHECK(match.replays > 0);
	if (leaving == 1) {
		match.Drop(0, 7);
		match.specLobby = 0;
		match.viewers = 0;
		if (!match.Play(7500)) return;
		match.Verify(expected);
		CHECK_EQ(match.freezes, stopped);
	}
	match.Drain();
}

void NetCommandsMismatch()
{
	Match match(5, 6, 77);
	match.viewers = 1;
	match.fault = Fault::NetCommands;
	CHECK(!match.Run(3000));
	CHECK(match.fault == Fault::None);
	CHECK(match.error.find("state mismatch on tick 21 in netcmds") != std::string::npos);
	CHECK(match.error.find("(seats ") != std::string::npos);
	CHECK(match.error.find(", netcmds ") != std::string::npos);
}

// The coordinator, still in the room, stops answering. The others go on without it, and it is out when it wakes up.
void CoordinatorHangs()
{
	Match match(3);
	if (!match.Play(5000)) return;
	match.hungUntil[0] = match.now + 40000;
	if (!match.Play(30000)) return;
	for (unsigned i = 1; i < kPlayers; ++i) {
		CHECK_EQ(match.peers[i].session.Mask(), 14u);
		CHECK(!match.peers[i].session.Migrating());
		CHECK_EQ(match.peers[i].session.Coordinator(), 1u);
	}
	const unsigned next = match.peers[1].next;
	if (!match.Play(20000)) return;
	CHECK(match.peers[0].session.Removed());
	CHECK(match.peers[1].next > next + 100);
}

// A computer that needs more than a turn's time for each turn slows the others down instead of being left out.
void SlowComputerStays()
{
	Match match(3);
	match.turnMs[2] = 150;
	if (!match.Play(90000)) return;
	match.Verify(0);
	CHECK(match.peers[0].next - match.peers[2].next < 40);
}

// The order to leave runs on the same turn for everyone: no wait for the room.
void LeavesByOrder()
{
	Match match(3);
	if (!match.Play(5000)) return;
	unsigned turn = 0;
	for (const auto &p : match.peers) turn = p.next > turn ? p.next : turn;
	if (!match.Play(3000, turn)) return;
	for (unsigned i = 1; i < kPlayers; ++i) match.peers[i].session.Retire(0);
	match.previous = match.current;
	match.current.mask = 14;
	match.current.owner = 3;
	if (!match.Play(1200)) return;
	for (unsigned i = 1; i < kPlayers; ++i) {
		CHECK_EQ(match.peers[i].session.Mask(), 14u);
		CHECK(match.peers[i].next > turn);
	}
}

// Eight players are 28 connections. Two guests who cannot reach each other still play, as long as both reach the coordinator.
void BrokenLink()
{
	Match match(3, 8);
	if (!match.Play(5000)) return;
	match.cut = (1u << 5) | (1u << 6);
	if (!match.Play(40000)) return;
	for (unsigned i = 0; i < 8; ++i) {
		CHECK_EQ(match.peers[i].session.Mask(), 255u);
		CHECK(match.peers[i].next > 250);
	}
	CHECK(match.peers[5].history == match.peers[6].history || match.peers[5].next != match.peers[6].next);
}

// Somebody's connection goes while the room still has everybody in it: the others go on without them, and it is told in time whom the match
// waits for.
void Isolated(unsigned count, unsigned seat)
{
	Match match(count - 1, count);
	if (!match.Play(5000)) return;
	const unsigned coordinator = match.peers[0].session.Coordinator();
	const auto others = [&](auto check) {
		for (unsigned i = 0; i < count; ++i) {
			if (i != seat) check(match.peers[i].session, i);
		}
	};
	for (const auto &peer : match.peers) {
		for (const unsigned ms : peer.session.Silent()) CHECK(ms < 1500);
	}
	match.isolated = seat;
	const unsigned before = match.peers[seat ? 0 : 1].next;
	if (!match.Play(7000)) return;
	others([&](const Session &s, unsigned) {
		const auto silent = s.Silent();
		for (unsigned j = 0; j < count; ++j) CHECK(j == seat ? silent[j] > 5500 && silent[j] < 7500 : silent[j] < 1500);
	});
	// Only without the coordinator does the match stand still.
	CHECK((match.peers[seat ? 0 : 1].next > before + 40) == (seat != coordinator));
	if (!match.Play(30000)) return;
	const auto &alone = match.peers[seat].session;
	if (count == 2) {
		// Neither can know who it was: both go on.
		for (const auto &peer : match.peers) CHECK(peer.session.Alone() && !peer.session.Removed());
		return;
	}
	CHECK(alone.Removed() && alone.LostTouch() && !alone.Alone());
	others([&](const Session &s, unsigned i) {
		CHECK(s.Error().empty() && !s.Removed() && !s.Alone());
		CHECK_EQ(s.Mask(), match.current.mask & ~(1u << seat));
		CHECK_EQ(s.Untold(), 0u);
		CHECK(match.peers[i].next > before + 100);
		for (const unsigned ms : s.Silent()) CHECK(ms < 1500);
	});
}

// Between two, a computer that stops for a long while and wakes up is out: the other one goes on, and they do not play two matches.
void WakesUp(unsigned seat)
{
	Match match(1, 2);
	if (!match.Play(5000)) return;
	match.hungUntil[seat] = match.now + 25001;
	if (!match.Play(30000)) return;
	const auto &woke = match.peers[seat].session, &other = match.peers[1 - seat].session;
	CHECK(woke.Removed() && !woke.Alone() && woke.Error().empty());
	CHECK(other.Alone() && !other.Removed());
}

// Somebody fell silent long ago and the match went on: the last player left is not the one cut off for it.
void SilentLongAgo()
{
	Match match(2, 3);
	if (!match.Play(5000)) return;
	const unsigned first = match.peers[0].session.Coordinator();
	match.isolated = first;
	if (!match.Play(35000)) return;
	match.current.mask &= ~(1u << first);
	const unsigned last = first == 2 ? 1 : 2, other = 3 - first - last;
	match.current.owner = last;
	match.previous = match.current;
	for (auto &peer : match.peers) peer.view = match.current;
	match.isolated = other;
	if (!match.Play(35000)) return;
	CHECK(match.peers[last].session.Alone() && !match.peers[last].session.Removed());
}

// The match loaded again is another one, though the room and its start are the same.
void LoadedAgain()
{
	Match before(1, 2), again(1, 2);
	for (auto &peer : again.peers) {
		peer.room.run = 77;
		CHECK(peer.session.Start(peer.room, kFirst, 0));
	}
	std::vector<std::string> late;
	for (const auto &wire : before.peers[1].session.TakeOutput()) late.push_back(wire);
	CHECK(!late.empty());
	for (const auto &wire : late) CHECK(again.peers[0].session.Receive(Id(1), wire, 0));
	if (!again.Play(6000)) return;
	for (const auto &peer : again.peers) CHECK(peer.next > kFirst + 30 && peer.session.Error().empty());
}

// Players crash at any moment, also together, in the middle of a message to some of the others, and during the agreement after another left.
// Whoever is left has to go on, all with the same turns.
void AnyDepartures(unsigned seed)
{
	std::mt19937 rng(seed);
	const auto pick = [&](unsigned n) { return static_cast<unsigned>(rng() % n); };
	const unsigned count = 3 + pick(6);
	Match match(pick(count), count);
	if (!match.Play(2500 + pick(600) * 5)) return;
	unsigned leavers = 1 + pick(count - 1);
	while (leavers--) {
		unsigned seat = pick(count), owner = pick(count);
		while (!match.Alive(seat)) seat = pick(count);
		const unsigned rest = match.current.mask & ~(1u << seat);
		while (!(rest & (1u << owner))) owner = pick(count);
		// Each connection loses what was sent after some moment.
		std::array<uint64_t, kSeats> cut;
		for (auto &at : cut) at = match.now + pick(60) * 5;
		for (auto it = match.transit.begin(); it != match.transit.end();) {
			if (it->second.from == seat && it->first >= cut[it->second.to]) it = match.transit.erase(it);
			else ++it;
		}
		match.Drop(seat, owner);
		static const unsigned gaps[] = {0, 100, 600, 1100, 1300, 1600, 2500, 6000};
		if (!match.Play(gaps[pick(8)] + 5 * pick(40))) return;
	}
	if (!match.Play(30000)) return;
	if (!(match.current.mask & (match.current.mask - 1))) {
		const auto &last = match.peers[match.current.owner];
		CHECK(last.session.Alone());
		// The game's own turns take it from here, and whoever was not told yet with them.
		CHECK_EQ(last.out | last.session.Untold() | (last.session.Mask() & ~match.current.mask), ((1u << count) - 1) & ~match.current.mask);
		return;
	}
	for (unsigned i = 0; i < count; ++i) {
		if (match.Alive(i)) CHECK_EQ(match.peers[i].session.Mask(), match.current.mask);
	}
	match.Drain();
}

// What is left once whoever was left out goes to the menu and leaves the room: one match, the same for everybody in it, or a single player.
void OneMatch(Match &match, bool together)
{
	const unsigned count = static_cast<unsigned>(match.peers.size());
	for (unsigned rest = 0; rest < 5; ++rest) {
		if (!match.Play(9000)) return;
		for (unsigned i = 0; i < count; ++i) {
			const unsigned others = match.current.mask & ~(1u << i);
			if (!match.Alive(i) || !match.peers[i].session.Removed() || !others) continue;
			unsigned owner = 0;
			while (!(others & (1u << owner))) ++owner;
			match.Drop(i, owner);
		}
	}
	unsigned left = 0, alone = 0;
	for (unsigned i = 0; i < count; ++i) {
		const auto &s = match.peers[i].session;
		if (!match.Alive(i) || s.Removed()) continue;
		left |= 1u << i;
		if (s.Alone()) ++alone;
	}
	CHECK(left != 0);
	if (!(left & (left - 1))) {
		CHECK_EQ(alone, 1u);
		return;
	}
	CHECK_EQ(alone, 0u);
	for (unsigned i = 0; i < count; ++i) {
		if (!(left & (1u << i))) continue;
		CHECK_EQ(match.peers[i].session.Mask(), left);
		CHECK(match.peers[i].next > kFirst + 50);
	}
	if (together) CHECK_EQ(left, match.current.mask);
	match.Drain();
}

// Somebody crashes while the match opens, in the middle of a message to some of the others: before they are heard, while it is decided who
// plays, or with the first turns.
void CrashAtTheStart(unsigned seed)
{
	std::mt19937 rng(seed);
	const auto pick = [&](unsigned n) { return static_cast<unsigned>(rng() % n); };
	const unsigned count = 2 + pick(7);
	Match match(pick(count), count);
	for (unsigned i = 0; i < count; ++i) {
		// Each computer gets there at its own moment.
		if (pick(2)) match.hungUntil[i] = 1 + 5 * pick(200);
	}
	unsigned leavers = 1 + pick(count > 2 ? 2 : 1);
	while (leavers--) {
		if (!match.Play(5 + 5 * pick(260))) return;
		unsigned seat = pick(count);
		while (!match.Alive(seat)) seat = pick(count);
		const unsigned rest = match.current.mask & ~(1u << seat);
		if (!rest) break;
		unsigned owner = pick(count);
		while (!(rest & (1u << owner))) owner = pick(count);
		std::array<uint64_t, kSeats> cut;
		for (auto &at : cut) at = match.now + pick(60) * 5;
		for (auto it = match.transit.begin(); it != match.transit.end();) {
			if (it->second.from == seat && it->first >= cut[it->second.to]) it = match.transit.erase(it);
			else ++it;
		}
		match.Drop(seat, owner);
	}
	OneMatch(match, false);
}

// Somebody never answers, though the room has them in it: after a while the rest play without them.
void SilentAtTheStart(unsigned count, unsigned seat)
{
	Match match(count - 1, count);
	match.isolated = seat;
	if (!match.Play(7000)) return;
	for (unsigned i = 0; i < count; ++i) {
		const auto silent = match.peers[i].session.Silent();
		CHECK(!match.peers[i].session.Running());
		for (unsigned j = 0; j < count; ++j) CHECK((silent[j] > 6500) == (j != i && (j == seat || i == seat)));
	}
	if (!match.Play(20000)) return;
	if (count == 2) {
		for (const auto &peer : match.peers) CHECK(peer.session.Alone() && !peer.session.Removed());
		return;
	}
	CHECK(match.peers[seat].session.Removed() && match.peers[seat].session.LostTouch());
	for (unsigned i = 0; i < count; ++i) {
		if (i == seat) continue;
		CHECK_EQ(match.peers[i].session.Mask(), match.current.mask & ~(1u << seat));
		CHECK_EQ(match.peers[i].out, 1u << seat);
		CHECK_EQ(match.peers[i].drops[0], 0u);
		CHECK_EQ(match.peers[i].drops[1], 1u << seat);
	}
	OneMatch(match, false);
}

// Two guests who cannot reach each other from the start still play, with what the others pass on.
void BrokenLinkAtTheStart()
{
	Match match(3, 8);
	match.cut = (1u << 5) | (1u << 6);
	if (!match.Play(40000)) return;
	for (unsigned i = 0; i < 8; ++i) {
		CHECK_EQ(match.peers[i].session.Mask(), 255u);
		CHECK(match.peers[i].next > 150);
	}
}

// Nobody knows whose seat is whose, or got two of them wrong: each player says theirs.
void NobodyKnown(bool swapped)
{
	constexpr unsigned count = 5;
	Match match(3, count);
	for (unsigned i = 0; i < count; ++i) {
		auto room = match.peers[i].room;
		for (unsigned j = 0; j < count; ++j) {
			if (j != i && !swapped) room.roster[j] = Session::Unknown(j);
		}
		room.owner = Id(0);
		if (!swapped && i) room.host = kSeats;
		if (swapped && i != 1 && i != 2) std::swap(room.roster[1], room.roster[2]);
		CHECK(match.peers[i].session.Start(room, kFirst, 0));
	}
	if (!match.Play(6000)) return;
	for (const auto &peer : match.peers) {
		CHECK(peer.session.Roster() == peer.room.roster);
		CHECK_EQ(peer.session.Mask(), 31u);
	}
	match.Drain();
}

// Full rooms on bad links: computers that stop for a while, that cannot keep up, and players who leave. Whoever is left in has to have
// played the same match, and nobody may stop for a reason of the protocol.
void BadWeather(unsigned seed)
{
	std::mt19937 rng(seed);
	const auto pick = [&](unsigned n) { return static_cast<unsigned>(rng() % n); };
	const unsigned count = pick(3) ? kSeats : 2 + pick(7);
	Match match(pick(count), count);
	match.uneven = true;
	match.weather.seed(seed + 1);
	std::array<unsigned, kSeats> reach{};
	for (unsigned i = 0; i < count; ++i) reach[i] = pick(4) ? 5 + pick(60) : 80 + pick(200);
	for (unsigned i = 0; i < count; ++i) {
		for (unsigned j = 0; j < count; ++j) {
			match.usual[i][j] = reach[i] + reach[j];
			match.varies[i][j] = pick(4) ? pick(40) : pick(400);
		}
	}
	const auto hang = [&](unsigned seat, unsigned steps) {
		const uint64_t before = match.hungUntil[seat], until = match.now + 1 + 5 * steps;
		if (until <= before) return;
		match.hungUntil[seat] = until;
		// What already waited for it goes on waiting, ahead of what comes later.
		std::vector<Delivery> waiting;
		for (auto it = match.transit.lower_bound(before); it != match.transit.end() && it->first == before;) {
			if (it->second.to != seat) {
				++it;
				continue;
			}
			waiting.push_back(it->second);
			it = match.transit.erase(it);
		}
		for (const auto &d : waiting) match.transit.emplace(until, d);
	};
	if (!match.Play(6000)) return;
	if (!pick(3)) match.turnMs[pick(count)] = 60 + pick(150);
	for (unsigned round = 0; round < 14; ++round) {
		const unsigned what = pick(6);
		const unsigned seat = pick(count);
		if (what == 0) hang(seat, pick(500));
		if (what == 1 && !pick(3)) hang(seat, 2000 + pick(4000));
		if (what == 2) match.turnMs[seat] = pick(2) ? 0 : pick(200);
		if (what == 3 && !pick(2) && (match.current.mask & ~(1u << seat)) && match.Alive(seat)) {
			unsigned owner = 0;
			while (!((match.current.mask & ~(1u << seat)) & (1u << owner))) ++owner;
			match.Drop(seat, owner);
		}
		if (!match.Play(200 + 5 * pick(700))) return;
		// Whoever was left out goes to the menu, and leaves the room.
		for (unsigned i = 0; i < count; ++i) {
			if (!match.Alive(i) || !match.peers[i].session.Removed() || !(match.current.mask & ~(1u << i))) continue;
			unsigned owner = 0;
			while (!((match.current.mask & ~(1u << i)) & (1u << owner))) ++owner;
			match.Drop(i, owner);
			if (!match.Play(2500)) return;
		}
	}
	match.turnMs = {};
	for (unsigned rest = 0; rest < 4; ++rest) {
		if (!match.Play(20000)) return;
		for (unsigned i = 0; i < count; ++i) {
			if (!match.Alive(i) || !match.peers[i].session.Removed() || !(match.current.mask & ~(1u << i))) continue;
			unsigned owner = 0;
			while (!((match.current.mask & ~(1u << i)) & (1u << owner))) ++owner;
			match.Drop(i, owner);
		}
	}
	unsigned left = 0;
	for (unsigned i = 0; i < count; ++i) {
		if (match.Alive(i) && !match.peers[i].session.Removed()) left |= 1u << i;
	}
	CHECK(left != 0);
	if (!(left & (left - 1))) return;
	for (unsigned i = 0; i < count; ++i) {
		if (left & (1u << i)) CHECK_EQ(match.peers[i].session.Mask(), left);
	}
	match.Drain();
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
				if (left == start) expected = left == 0 && lag != 1 ? 1 : 2;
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
	if (argc == 3 && (std::string(argv[1]) == "--any" || std::string(argv[1]) == "--weather" || std::string(argv[1]) == "--start" || std::string(argv[1]) == "--split")) {
		const bool split = std::string(argv[1]) == "--split";
		const bool weather = std::string(argv[1]) == "--weather", start = std::string(argv[1]) == "--start";
		const unsigned from = static_cast<unsigned>(std::stoul(argv[2]));
		unsigned bad = 0;
		for (unsigned seed = from; seed < from + (weather ? 40 : 150); ++seed) {
			const int before = test::g_failed;
			if (split) AnyDifference(seed);
			else if (weather) BadWeather(seed);
			else if (start) CrashAtTheStart(seed);
			else AnyDepartures(seed);
			if (test::g_failed != before && ++bad <= 5) std::printf("seed %u\n", seed);
		}
		std::printf("%u of them with failures\n", bad);
		return test::Summary("turnmigration --any");
	}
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
	for (const unsigned count : {2u, 3u, 4u, 8u}) {
		for (unsigned seat = 0; seat < count; ++seat) Isolated(count, seat);
	}
	WakesUp(0);
	WakesUp(1);
	SilentLongAgo();
	LoadedAgain();
	TwoDepartures();
	BriefAbsence();
	Disagreement(true);
	Disagreement(false);
	DifferentHistory();
	DivergenceAfterHandoff();
	EightWithSpectators(0, 1, 1, 0, 2); // Coordinator, then owner.
	EightWithSpectators(0, 1, 0, 7, 1); // Owner alone.
	EightWithSpectators(7, 0, 0, 4, 1); // Owner and coordinator together.
	EightWithSpectators(7, 0, 6, 0, 0); // Ordinary guest.
	NetCommandsMismatch();
	OneCopyForAll();
	Again();
	NoRepair();
	NothingToRepair();
	SomebodyLeavesMeanwhile();
	NoticedLateOrNotAtAll();
	LeftWhileStopped();
	for (unsigned seed = 1; seed <= 20; ++seed) AnyDifference(seed);
	CoordinatorHangs();
	SlowComputerStays();
	LeavesByOrder();
	BrokenLink();
	for (const unsigned count : {2u, 3u, 8u}) {
		for (unsigned seat = 0; seat < count; ++seat) SilentAtTheStart(count, seat);
	}
	BrokenLinkAtTheStart();
	NobodyKnown(false);
	NobodyKnown(true);
	for (unsigned seed = 1; seed <= 60; ++seed) CrashAtTheStart(seed);
	// The last two: somebody leaves having said the agreement was done to some, and the others agree again.
	for (unsigned seed = 1; seed <= 20; ++seed) AnyDepartures(seed);
	for (unsigned seed : {11062u, 12106u}) AnyDepartures(seed);
	for (unsigned seed : {3u, 1013u}) BadWeather(seed);
	return test::Summary("turnmigration");
}
