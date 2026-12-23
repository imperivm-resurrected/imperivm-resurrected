// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <deque>
#include <map>
#include <utility>

namespace steamnet_impl {
// A reliable send can be backpressured for one peer while other players
// still need their next turn. Keep a FIFO only for peers with a backlog.
template <class Message>
class ShareQueue {
public:
	// Eight 64 KiB chunks already fill half a MiB. Give each other peer
	// a chance before continuing a large transfer on the next pump.
	static constexpr unsigned kBurst = 8;

	template <class Send>
	void Pump(std::deque<Message> &incoming, uint64_t now, Send send)
	{
		while (!incoming.empty()) {
			Message &m = incoming.front();
			auto it = waiting_.find(m.peer);
			if (it != waiting_.end()) {
				it->second.queue.push_back(std::move(m));
			} else if (!send(m)) {
				auto &lane = waiting_[m.peer];
				lane.retryAt = now + 1;
				lane.queue.push_back(std::move(m));
			}
			incoming.pop_front();
		}

		for (auto it = waiting_.begin(); it != waiting_.end();) {
			auto &lane = it->second;
			if (now >= lane.retryAt) {
				// SteamTick also pumps after each posted message. Don't retry a
				// saturated destination for every chunk in the same clock tick.
				lane.retryAt = now + 1;
				for (unsigned n = 0; n < kBurst && !lane.queue.empty(); ++n) {
					if (!send(lane.queue.front())) break;
					lane.queue.pop_front();
				}
			}
			if (lane.queue.empty()) it = waiting_.erase(it);
			else ++it;
		}
	}

	void Drop(uint64_t peer) { waiting_.erase(peer); }

private:
	struct Lane {
		std::deque<Message> queue;
		uint64_t retryAt = 0;
	};
	std::map<uint64_t, Lane> waiting_;
};
}
