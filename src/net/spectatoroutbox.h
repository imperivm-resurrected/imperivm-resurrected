// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <utility>

// What the host sends its spectators. A copy of the match is about a megabyte, and sent at once it filled the upload the players' turns need:
// the large things go out little by little, and the small ones at once unless something for that spectator waits before them.
class SpectatorOutbox {
public:
	static constexpr double kBytesPerMs = 256;
	static constexpr size_t kSmall = 8 * 1024;

	template <class Send>
	void Add(uint64_t peer, uint8_t type, std::string data, Send send)
	{
		const auto it = peers_.find(peer);
		if (data.size() <= kSmall && (it == peers_.end() || it->second.first.empty())) {
			room_ -= static_cast<double>(data.size());
			send(peer, type, data);
			return;
		}
		peers_[peer].first.push_back({type, std::move(data)});
	}

	// Goes after everything else for that spectator.
	void AddLast(uint64_t peer, uint8_t type, std::string data) { peers_[peer].last.push_back({type, std::move(data)}); }
	void DropLast(uint64_t peer)
	{
		const auto it = peers_.find(peer);
		if (it != peers_.end()) it->second.last.clear();
	}
	void Drop(uint64_t peer) { peers_.erase(peer); }

	// One message for each spectator in turn while there is room.
	template <class Send>
	void Pump(double now, Send send)
	{
		if (at_ > 0 && now > at_) room_ = (std::min)(kMostRoom, room_ + (now - at_) * kBytesPerMs);
		at_ = now;
		while (room_ > 0 && !peers_.empty()) {
			auto it = peers_.upper_bound(turn_);
			if (it == peers_.end()) it = peers_.begin();
			turn_ = it->first;
			std::deque<Message> &from = it->second.first.empty() ? it->second.last : it->second.first;
			if (from.empty()) {
				peers_.erase(it);
				continue;
			}
			room_ -= static_cast<double>(from.front().data.size());
			send(it->first, from.front().type, from.front().data);
			from.pop_front();
		}
	}

	// With the match over there are no turns to hold up.
	template <class Send>
	void Flush(Send send)
	{
		for (const auto &kv : peers_) {
			for (const Message &m : kv.second.first) send(kv.first, m.type, m.data);
		}
		peers_.clear();
	}

private:
	static constexpr double kMostRoom = 48 * 1024;
	struct Message {
		uint8_t type;
		std::string data;
	};
	struct Peer {
		std::deque<Message> first, last;
	};
	std::map<uint64_t, Peer> peers_;
	uint64_t turn_ = 0;
	double at_ = 0, room_ = kMostRoom;
};
