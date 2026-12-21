// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstdint>
#include <deque>
#include <set>
#include <string>
#include <vector>

#include "net/sendqueue.h"

namespace {

struct Msg {
	uint64_t peer;
	std::string text;
};

using sendqueue::SendResult;

std::string Sent(const std::vector<Msg> &sent)
{
	std::string out;
	for (const Msg &m : sent) out += std::to_string(m.peer) + ":" + m.text + " ";
	return out;
}

void AFullPeerHoldsBackOnlyItself()
{
	// A slow spectator (9) with a big snapshot ahead of the rejoin go to three players.
	std::deque<Msg> q = {{9, "snap1"}, {9, "snap2"}, {2, "go"}, {3, "go"}, {9, "snap3"}, {4, "go"}};
	std::vector<Msg> sent;
	const std::set<uint64_t> fullPeers = {9};
	const size_t full = sendqueue::PumpPerPeer(q, [&](const Msg &m) {
		if (fullPeers.count(m.peer)) return SendResult::kFull;
		sent.push_back(m);
		return SendResult::kSent;
	});
	CHECK_EQ(full, size_t(1));
	CHECK_EQ(Sent(sent), std::string("2:go 3:go 4:go "));
	CHECK_EQ(q.size(), size_t(3));
	CHECK_EQ(q[0].text, std::string("snap1"));
	CHECK_EQ(q[2].text, std::string("snap3"));
}

void EachPeerKeepsItsOrder()
{
	// Peer 2 takes one message and is then full: its second must not overtake, and its third must wait behind it.
	std::deque<Msg> q = {{2, "a"}, {3, "x"}, {2, "b"}, {3, "y"}, {2, "c"}};
	std::vector<Msg> sent;
	int toPeer2 = 0;
	sendqueue::PumpPerPeer(q, [&](const Msg &m) {
		if (m.peer == 2 && ++toPeer2 > 1) return SendResult::kFull;
		sent.push_back(m);
		return SendResult::kSent;
	});
	CHECK_EQ(Sent(sent), std::string("2:a 3:x 3:y "));
	CHECK_EQ(q.size(), size_t(2));
	CHECK_EQ(q[0].text, std::string("b"));
	CHECK_EQ(q[1].text, std::string("c"));
}

void AFailedMessageIsDroppedNotRetried()
{
	std::deque<Msg> q = {{2, "bad"}, {2, "next"}};
	std::vector<Msg> sent;
	sendqueue::PumpPerPeer(q, [&](const Msg &m) {
		if (m.text == "bad") return SendResult::kFailed;
		sent.push_back(m);
		return SendResult::kSent;
	});
	CHECK_EQ(Sent(sent), std::string("2:next "));
	CHECK(q.empty());
}

void APeerWhoLeftLeavesNothingQueued()
{
	std::deque<Msg> q = {{9, "snap1"}, {2, "go"}, {9, "snap2"}, {3, "go"}, {9, "snap3"}};
	sendqueue::DropPeer(q, 9);
	CHECK_EQ(q.size(), size_t(2));
	CHECK_EQ(q[0].peer, uint64_t(2));
	CHECK_EQ(q[1].peer, uint64_t(3));
	sendqueue::DropPeer(q, 7);
	CHECK_EQ(q.size(), size_t(2));
}

void EightPlayersWithTwoSlowOnes()
{
	std::deque<Msg> q;
	for (int round = 0; round < 3; round++) {
		for (uint64_t p = 1; p <= 8; p++) q.push_back({p, "m" + std::to_string(round)});
	}
	std::vector<Msg> sent;
	const size_t full = sendqueue::PumpPerPeer(q, [&](const Msg &m) {
		if (m.peer == 3 || m.peer == 7) return SendResult::kFull;
		sent.push_back(m);
		return SendResult::kSent;
	});
	CHECK_EQ(full, size_t(2));
	CHECK_EQ(sent.size(), size_t(18));
	CHECK_EQ(q.size(), size_t(6));
	for (const Msg &m : q) CHECK(m.peer == 3 || m.peer == 7);
}

}

int main()
{
	AFullPeerHoldsBackOnlyItself();
	EachPeerKeepsItsOrder();
	AFailedMessageIsDroppedNotRetried();
	APeerWhoLeftLeavesNothingQueued();
	EightPlayersWithTwoSlowOnes();
	return test::Summary("sendqueue");
}
