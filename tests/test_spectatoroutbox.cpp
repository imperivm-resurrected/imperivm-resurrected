// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/spectatoroutbox.h"

#include <algorithm>
#include <vector>

namespace {
struct Sent {
	uint64_t peer;
	int type;
	size_t size;
};
std::vector<Sent> g_sent;
const auto kSend = [](uint64_t peer, uint8_t type, const std::string &data) { g_sent.push_back({peer, type, data.size()}); };
const size_t kPart = 48 * 1024;

size_t Bytes()
{
	size_t n = 0;
	for (const Sent &s : g_sent) n += s.size;
	return n;
}
}

int main()
{
	{
		// The orders of the match do not wait when nothing goes before them.
		SpectatorOutbox out;
		out.Add(1, 5, std::string(100, 'x'), kSend);
		CHECK_EQ(g_sent.size(), 1u);
	}
	{
		// A megabyte takes about four seconds, never more than a part ahead, and what comes after it keeps its place.
		g_sent.clear();
		SpectatorOutbox out;
		for (int i = 0; i < 21; i++) out.Add(1, 2, std::string(kPart, 'x'), kSend);
		out.Add(1, 5, "orders", kSend);
		CHECK(g_sent.empty());
		double now = 1000, done = 0;
		size_t most = 0;
		for (; now < 20000; now += 16) {
			const size_t before = Bytes();
			out.Pump(now, kSend);
			most = (std::max)(most, Bytes() - before);
			if (!done && g_sent.size() == 22) done = now;
		}
		CHECK(most <= 2 * kPart);
		CHECK(done > 1000 + 3000 && done < 1000 + 5000);
		CHECK_EQ(g_sent.back().type, 5);
	}
	{
		// Another spectator's orders do not wait for that copy, and two copies share the time.
		g_sent.clear();
		SpectatorOutbox out;
		for (int i = 0; i < 4; i++) out.Add(1, 2, std::string(kPart, 'x'), kSend);
		for (int i = 0; i < 4; i++) out.Add(2, 2, std::string(kPart, 'x'), kSend);
		out.Add(3, 5, "orders", kSend);
		CHECK(g_sent.size() == 1 && g_sent[0].peer == 3);
		for (double now = 1000; now < 9000; now += 16) out.Pump(now, kSend);
		CHECK_EQ(g_sent.size(), 9u);
		for (size_t i = 1; i + 1 < g_sent.size(); i++) CHECK(g_sent[i].peer != g_sent[i + 1].peer);
	}
	{
		// The orders go ahead of the copy of an earlier moment, and asking for another one leaves the first.
		g_sent.clear();
		SpectatorOutbox out;
		for (int i = 0; i < 6; i++) out.AddLast(1, 7, std::string(kPart, 'x'));
		out.Pump(1000, kSend);
		out.Add(1, 5, "orders", kSend);
		CHECK_EQ(g_sent.back().type, 5);
		const size_t parts = g_sent.size() - 1;
		out.DropLast(1);
		out.AddLast(1, 7, "none");
		for (double now = 1016; now < 9000; now += 16) out.Pump(now, kSend);
		CHECK(parts < 6 && g_sent.size() == parts + 2 && g_sent.back().size == 4);
	}
	{
		// Whoever leaves gets nothing more; at the end of the match the rest goes, but not the copies.
		g_sent.clear();
		SpectatorOutbox out;
		for (int i = 0; i < 6; i++) out.Add(1, 2, std::string(kPart, 'x'), kSend);
		for (int i = 0; i < 6; i++) out.Add(2, 2, std::string(kPart, 'x'), kSend);
		out.AddLast(2, 7, std::string(kPart, 'x'));
		out.Drop(1);
		out.Flush(kSend);
		CHECK_EQ(g_sent.size(), 6u);
		for (const Sent &s : g_sent) CHECK(s.peer == 2 && s.type == 2);
		out.Pump(5000, kSend);
		CHECK_EQ(g_sent.size(), 6u);
	}
	return test::Summary("spectatoroutbox");
}
