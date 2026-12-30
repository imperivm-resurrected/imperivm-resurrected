// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <winsock2.h>

#include "check.h"
#include "net/lanlink.h"
#include "net/turnwire.h"

#include <array>
#include <random>
#include <string>

namespace {
using namespace turns;
constexpr uint16_t kPort = 47310;

using Links = std::array<LanLink, 4>;

std::array<LanLink::Peer, kSeats> Peers()
{
	std::array<LanLink::Peer, kSeats> peers{};
	for (unsigned i = 0; i < 4; ++i) peers[i] = {htonl(INADDR_LOOPBACK), static_cast<uint16_t>(kPort + i)};
	return peers;
}

template <class Done> bool Until(Links &links, Done done)
{
	for (unsigned n = 0; n < 1000; ++n) {
		for (auto &l : links) l.Poll(GetTickCount64());
		if (done()) return true;
		Sleep(5);
	}
	return false;
}

void Together()
{
	Links links;
	const auto peers = Peers();
	// The highest seat opens its game last: the others call again.
	for (unsigned i = 0; i < 3; ++i) CHECK(links[i].Start(i, 15, peers, peers[i].port, 77));
	CHECK(Until(links, [&] { return links[0].Connected() == 6 && links[1].Connected() == 5 && links[2].Connected() == 3; }));
	CHECK(links[3].Start(3, 15, peers, peers[3].port, 77));
	CHECK(Until(links, [&] {
		for (unsigned i = 0; i < 4; ++i) {
			if (links[i].Connected() != (15u & ~(1u << i))) return false;
		}
		return true;
	}));

	// All to all, the largest message among small ones: whole, once and in order.
	constexpr unsigned kMessages = 200;
	const auto text = [](unsigned from, unsigned n) {
		return n == 50 ? std::string(kMaxWire, static_cast<char>('a' + from)) : std::to_string(from) + ":" + std::to_string(n);
	};
	std::array<std::array<unsigned, 4>, 4> got{};
	unsigned total = 0;
	for (unsigned n = 0; n < kMessages; ++n) {
		for (unsigned i = 0; i < 4; ++i) {
			for (unsigned j = 0; j < 4; ++j) {
				if (i != j) links[i].Send(j, text(i, n));
			}
		}
	}
	CHECK(Until(links, [&] {
		for (unsigned i = 0; i < 4; ++i) {
			for (const auto &m : links[i].Take()) {
				CHECK(m.second == text(m.first, got[i][m.first]++));
				++total;
			}
		}
		return total == 12 * kMessages;
	}));

	// The last words of who leaves arrive, and they are out for good, though they call again.
	links[1].Send(3, "bye");
	links[1].Close();
	CHECK(!links[1].Active());
	std::string last;
	CHECK(Until(links, [&] {
		for (const auto &m : links[3].Take()) last = m.second;
		return !(links[0].Connected() & 2) && !(links[2].Connected() & 2) && !(links[3].Connected() & 2);
	}));
	CHECK_EQ(last, std::string("bye"));
	CHECK(links[1].Start(1, 15, peers, peers[1].port, 77));
	for (unsigned n = 0; n < 100; ++n) {
		for (auto &l : links) l.Poll(GetTickCount64());
		Sleep(5);
	}
	CHECK_EQ(links[1].Connected(), 0u);
	CHECK_EQ(links[0].Connected(), 12u);
}

// Another build, or somebody who is not in the match.
void Strangers()
{
	Links links;
	auto peers = Peers();
	CHECK(links[0].Start(0, 7, peers, peers[0].port, 1));
	CHECK(links[1].Start(1, 7, peers, peers[1].port, 2));
	CHECK(links[3].Start(3, 15, peers, peers[1].port, 2 + 1));
	CHECK(links[1].Listening() && !links[3].Listening());
	links[3].Close();
	CHECK(!links[3].Active());
	auto other = peers;
	other[0].ip = htonl(0x0a000001);
	CHECK(links[2].Start(2, 7, other, peers[2].port, 1));
	for (unsigned n = 0; n < 200; ++n) {
		for (auto &l : links) l.Poll(GetTickCount64());
		Sleep(5);
	}
	for (auto &l : links) CHECK_EQ(l.Connected(), 0u);
}

// Nobody can call one of them, the higher seat or the lower one: that one calls, and what was said before gets there.
void OneWay(unsigned closed)
{
	Links links;
	const auto peers = Peers();
	const unsigned other = 1 - closed;
	// Its port is somebody else's.
	CHECK(links[2].Start(2, 4, peers, peers[closed].port, 5));
	CHECK(links[closed].Start(closed, 3, peers, peers[closed].port, 77));
	CHECK(!links[closed].Listening());
	CHECK(links[other].Start(other, 3, peers, peers[other].port, 77));
	for (unsigned i : {0u, 1u}) {
		links[i].Send(1 - i, "a");
		links[i].Send(1 - i, "b");
	}
	std::string got[2];
	CHECK(Until(links, [&] {
		for (unsigned i : {0u, 1u}) {
			for (const auto &m : links[i].Take()) got[i] += m.second;
		}
		return got[0] == "ab" && got[1] == "ab";
	}));
	CHECK(!links[0].Lost() && !links[1].Lost());
}

// Both call at the same moment, again and again: one line is left, whole.
void CrossedCalls()
{
	const auto peers = Peers();
	for (unsigned round = 0; round < 12; ++round) {
		Links links;
		for (unsigned i : {0u, 1u}) {
			CHECK(links[i].Start(i, 3, peers, peers[i].port, 100 + round));
			links[i].Send(1 - i, "x");
		}
		// The higher seat has waited long enough to call as well.
		links[1].Poll(GetTickCount64() - 1500 + round);
		std::string got[2];
		for (unsigned n = 0; n < 60; ++n) {
			for (unsigned i : {round & 1, 1 - (round & 1)}) {
				links[i].Poll(GetTickCount64());
				for (const auto &m : links[i].Take()) got[i] += m.second;
			}
			if (n == 40) links[0].Send(1, "y");
			Sleep(5);
		}
		CHECK_EQ(got[0], std::string("x"));
		CHECK_EQ(got[1], std::string("xy"));
		CHECK(!links[0].Lost() && !links[1].Lost());
	}
}

// Computers that stop for up to three seconds at any moment of the calls, as when the match has just loaded: nobody is lost, and what was
// said gets there once and in order.
void Stalls()
{
	const auto peers = Peers();
	unsigned good = 0;
	constexpr unsigned kRounds = 1500;
	for (unsigned round = 0; round < kRounds; ++round) {
		std::mt19937 random(round);
		Links links;
		for (unsigned i : {0u, 1u}) {
			links[i].Start(i, 3, peers, peers[i].port, 100 + round);
			links[i].Send(1 - i, "a");
			links[i].Send(1 - i, "b");
		}
		std::string got[2];
		uint64_t now = 1000000;
		for (unsigned n = 0; n < 1500 && (got[0] != "ab" || got[1] != "ab"); ++n) {
			now += random() % 100 < 2 ? random() % 3000 : 1 + random() % 16;
			for (unsigned i : {0u, 1u}) {
				if (random() % 8) links[i].Poll(now);
				for (const auto &m : links[i].Take()) got[i] += m.second;
			}
			if (n % 4 == 0) Sleep(0);
		}
		if (got[0] == "ab" && got[1] == "ab" && !links[0].Lost() && !links[1].Lost()) ++good;
	}
	CHECK_EQ(good, kRounds);
}
}

int main()
{
	OneWay(0);
	OneWay(1);
	CrossedCalls();
	Stalls();
	Together();
	Strangers();
	return test::Summary("lanlink");
}
