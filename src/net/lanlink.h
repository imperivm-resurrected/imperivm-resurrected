// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "net/turnqueue.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Reliable messages straight between the computers of a match without a Steam room: one TCP connection for each two of them, since the
// game's own packets there are UDP and may be lost. The lower seat calls the higher one, and after a while the higher one calls too, in case
// something on the way lets calls through in one direction only. Never blocks. One thread only.
class LanLink {
public:
	struct Peer {
		// IPv4, network order, and port, host order.
		uint32_t ip = 0;
		uint16_t port = 0;
	};
	LanLink();
	~LanLink();
	// `key` is the same on every computer that may play together. Without its port this computer can still call the others.
	bool Start(unsigned local, unsigned mask, const std::array<Peer, turns::kSeats> &peers, uint16_t port, uint64_t key);
	bool Active() const;
	bool Listening() const;
	void Poll(uint64_t now);
	// The other seats this computer can talk to now. One that has spoken and stops being is out for good.
	unsigned Connected() const;
	unsigned Lost() const;
	// Before the two are connected it waits for them.
	void Send(unsigned seat, const std::string &data);
	std::vector<std::pair<unsigned, std::string>> Take();
	// What was sent still arrives.
	void Close();

private:
	struct State;
	std::unique_ptr<State> s_;
};
