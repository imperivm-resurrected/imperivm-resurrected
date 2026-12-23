// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Liga Steam contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <cstdint>
#include <cstring>
#include <vector>
#include "net/transportstart.h"

using namespace transportstart;

namespace {

int32_t At(const std::vector<char> &t, size_t at)
{
	int32_t v;
	memcpy(&v, t.data() + at, sizeof(v));
	return v;
}

// What the native turn does with the request: it goes in the packet, and is spent.
std::vector<int32_t> g_sent;
void *Advance(void *transport)
{
	g_sent.push_back(Request(transport).toggle);
	SetRequest(transport, {0, Request(transport).notice});
	return transport;
}

void OnlyTheRequestIsCleared()
{
	std::vector<char> t(0x404, '\x5a');
	SetRequest(t.data(), {});
	for (size_t i = 0; i < t.size(); i++) CHECK_EQ(static_cast<int>(t[i]), i >= 0x3f8 && i < 0x400 ? 0 : 0x5a);
}

void ARequestWaitsForTheSecondPacket()
{
	for (const int32_t toggle : {0, 1}) {
		for (const int32_t notice : {0, 1}) {
			std::vector<char> t(0x404);
			g_sent.clear();
			SetRequest(t.data(), {toggle, notice});
			CHECK(AdvanceFirst(t.data(), &Advance) == t.data());
			CHECK_EQ(At(t, 0x3f8), toggle);
			CHECK_EQ(At(t, 0x3fc), toggle ? notice : 0);
			Advance(t.data());
			CHECK_EQ(g_sent.size(), 2u);
			CHECK_EQ(g_sent[0], 0);
			CHECK_EQ(g_sent[1], toggle);
			CHECK_EQ(At(t, 0x3f8), 0);
		}
	}
}

// One asked for by the turn itself is not lost.
void ARequestDuringTheTurnStays()
{
	std::vector<char> t(0x404);
	AdvanceFirst(t.data(), [](void *transport) {
		SetRequest(transport, {1, 1});
		return transport;
	});
	CHECK_EQ(At(t, 0x3f8), 1);
	CHECK_EQ(At(t, 0x3fc), 1);
}

}

int main()
{
	OnlyTheRequestIsCleared();
	ARequestWaitsForTheSecondPacket();
	ARequestDuringTheTurnStays();
	return test::Summary("transportstart");
}
