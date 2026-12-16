// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "net/steamnet.h"
#include "net/turnelection.h"
#include "net/turnscope.h"
#include "net/turnsession.h"

#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace turns {
// Steam member order and native player seats can differ. Keep samples keyed by
// identity while the lobby exists, and only translate to seats at handoff.
class LobbySamples {
public:
	void Observe(const OnlineRoom &lobby, uint32_t generation, const std::vector<NetPeerStat> &stats, uint64_t now)
	{
		if (!EligibleRoom(lobby) || !lobby.transfer.key.empty() || lobby.members.size() < 2 || lobby.members.size() > kSeats) {
			*this = {};
			return;
		}
		if (lobby.info.playing) return;
		uint64_t me = 0;
		std::map<uint64_t, LinkHistory> next;
		for (const auto &m : lobby.members) {
			if (!m.id || (m.me && me) || !next.emplace(m.id, LinkHistory{}).second) {
				*this = {};
				return;
			}
			if (m.me) me = m.id;
		}
		if (!me || !next.count(lobby.info.owner)) {
			*this = {};
			return;
		}
		if (lobby.id == lobby_ && generation == generation_ && me == me_ && owner_ == lobby.info.owner &&
			now >= last_ && now - last_ <= 3000 && SameMembers(next)) {
			if (now - last_ < 1000) return;
		} else {
			lobby_ = lobby.id;
			generation_ = generation;
			me_ = me;
			owner_ = lobby.info.owner;
			links_.swap(next);
		}
		last_ = now;
		for (auto &entry : links_) {
			if (entry.first == me_) continue;
			const auto *stat = Find(stats, entry.first);
			entry.second.Add(stat ? stat->ping : -1, stat ? stat->quality : -1.0f);
		}
	}

	bool Matches(const Room &room, uint32_t generation, uint64_t now) const
	{
		if (!lobby_ || room.lobby != lobby_ || generation != generation_ || room.local >= kSeats || room.host >= kSeats ||
			me_ != room.roster[room.local] || owner_ != room.roster[room.host] || now < last_ || now - last_ > 30000) return false;
		unsigned count = 0;
		for (const auto id : room.roster) {
			if (!id) continue;
			if (!links_.count(id)) return false;
			++count;
		}
		return count == links_.size();
	}

	LinkCosts Read(const Room &room, uint32_t generation, const std::vector<NetPeerStat> &stats, uint64_t now) const
	{
		const bool cached = Matches(room, generation, now);
		LinkCosts costs{};
		for (unsigned i = 0; i < kSeats; ++i) {
			const uint64_t id = room.roster[i];
			if (!id || i == room.local) continue;
			const auto *stat = Find(stats, id);
			if (!stat) continue;
			LinkHistory history;
			if (cached) history = links_.at(id);
			// A quick start may have no pre-game measurements. Use the same
			// snapshot as the existing Steam overlay, never start a new session.
			if (!cached || now - last_ >= 1000 || !history.Cost()) history.Add(stat->ping, stat->quality);
			costs[i] = history.Cost();
		}
		return costs;
	}

private:
	static const NetPeerStat *Find(const std::vector<NetPeerStat> &stats, uint64_t id)
	{
		for (const auto &s : stats) {
			if (s.id == id && s.connected) return &s;
		}
		return nullptr;
	}

	bool SameMembers(const std::map<uint64_t, LinkHistory> &next) const
	{
		if (next.size() != links_.size()) return false;
		for (const auto &item : next) {
			if (!links_.count(item.first)) return false;
		}
		return true;
	}

	uint64_t lobby_ = 0, me_ = 0, owner_ = 0, last_ = 0;
	uint32_t generation_ = 0;
	std::map<uint64_t, LinkHistory> links_;
};
}
