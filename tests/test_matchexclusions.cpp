// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/matchexclusions.h"

namespace {
constexpr uint64_t kLobby = 765, kMatch = 1234, kHost = 11, kTarget = 22, kOther = 33;

void SlowPeer()
{
	MatchExclusions host, other, target;
	for (auto *client : {&host, &other, &target}) client->Enter(kLobby, kMatch, kHost);
	const std::string published = "1234;22;";
	host.Observe(kTarget, published, true, 100);
	other.Observe(kTarget, published, false, 100);
	target.Observe(kTarget, published, false, 100);
	other.Observe(kTarget, published, true, 700);
	CHECK(host.TakeDue(4099).empty());
	CHECK_EQ(host.TakeDue(4100).size(), size_t(1));
	CHECK(!other.Blocks(kLobby, kTarget));
	CHECK(!target.Blocks(kLobby, kTarget));
	CHECK_EQ(other.TakeDue(4700).size(), size_t(1));
	// The target stayed connected and missed the ballots. Both surviving endpoints refuse its packets and rejoin.
	CHECK(host.Blocks(kLobby, kTarget));
	CHECK(other.Blocks(kLobby, kTarget));
	CHECK(!host.Blocks(kLobby, kOther));
	CHECK(!other.Blocks(kLobby, kHost));
	// The slower client finally sees the authenticated ballots and receives just one local exit.
	target.Observe(kTarget, published, true, 5400);
	target.Observe(kTarget, published, true, 5500);
	CHECK_EQ(target.TakeDue(9400).size(), size_t(1));
	target.Observe(kTarget, published, true, 10000);
	CHECK(target.TakeDue(15000).empty());
}

void WrongScopeAndOwner()
{
	MatchExclusions net;
	net.Enter(kLobby, kMatch, kHost);
	net.Observe(kTarget, "1234;222;", true, 0);
	net.Observe(kTarget, "12345;22;", true, 0);
	net.Observe(kTarget, "1234;22;", false, 0);
	net.Observe(kHost, "1234;11;", true, 0);
	CHECK(net.TakeDue(5000).empty());
	net.Observe(kTarget, "1234;22;", true, 6000);
	net.CancelPending();
	CHECK(net.TakeDue(12000).empty());
	net.Observe(kTarget, "1234;22;", true, 14000);
	net.Enter(kLobby, kMatch, kOther);
	CHECK(net.TakeDue(20000).empty());
	net.Observe(kTarget, "1234;22;", true, 21000);
	CHECK_EQ(net.TakeDue(26000).size(), size_t(1));
	CHECK(!net.Blocks(kLobby + 1, kTarget));
	net.Enter(kLobby, kMatch + 1, kOther);
	CHECK(!net.Blocks(kLobby, kTarget));
	net.Observe(kTarget, "1234;22;", true, 31000);
	CHECK(net.TakeDue(36000).empty());
}
}

int main()
{
	SlowPeer();
	WrongScopeAndOwner();
	return test::Summary("matchexclusions");
}
