// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <set>

namespace sendqueue {

enum class SendResult { kSent, kFull, kFailed };

// Steam's send buffer is per connection: a full one holds back only its own peer. Each peer keeps its order; the others go on.
// Returns how many peers are still full.
template <class Queue, class Send>
size_t PumpPerPeer(Queue &queue, Send send)
{
	std::set<uint64_t> full;
	for (auto it = queue.begin(); it != queue.end();) {
		if (full.count(it->peer)) {
			++it;
			continue;
		}
		if (send(*it) == SendResult::kFull) {
			full.insert(it->peer);
			++it;
			continue;
		}
		it = queue.erase(it);
	}
	return full.size();
}

template <class Queue>
void DropPeer(Queue &queue, uint64_t peer)
{
	for (auto it = queue.begin(); it != queue.end();) it = it->peer == peer ? queue.erase(it) : it + 1;
}

}
