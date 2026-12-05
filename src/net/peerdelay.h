// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <vector>

struct NetPeerDelay {
	int number = 0;
	int maxMs = 0;
	unsigned over250 = 0;
};

constexpr int kLagVotePingMs = 250;

struct NetPeerPing {
	int number;
	uint64_t id;
	int ms;
};

struct NetTurnPackets {
	struct Packet { int number; uint32_t ageMs; };
	std::array<Packet, 8> peers{};
	unsigned count = 0;
};

struct NetLagEvidence {
	int number = 0;
	std::vector<uint32_t> ticks;
	uint32_t firstRecentTick = 0;
};

struct NetTurnInterval {
	bool repeated = false, sequential = false;
	unsigned elapsed = 0, beforeAdvance = 0, budget = 0;
};

class NetTurnClock {
public:
	NetTurnInterval Advance(double enteredMs, double finishedMs, uint32_t tick, unsigned budget);
private:
	bool started_ = false;
	uint32_t tick_ = 0;
	double at_ = 0;
	unsigned budget_ = 0;
};

class PeerDelayWindow {
public:
	void Note(uint64_t now, uint32_t tick, unsigned a, unsigned b, unsigned c, unsigned d, unsigned delayMs);
	void SamplePings(uint64_t now, uint64_t match, std::vector<NetPeerPing> peers);
	void CompleteTurn(uint64_t now, uint32_t tick, unsigned intervalMs, unsigned plannedMs, const NetTurnPackets &packets = {});
	std::vector<NetPeerDelay> Stats(uint64_t now);
	std::vector<NetLagEvidence> Evidence(uint64_t now, bool *ambiguous = nullptr);

private:
	struct Stamp {
		uint64_t at;
		unsigned value;
	};
	struct History {
		std::deque<Stamp> peaks, late;
		unsigned over250 = 0, lastDelay = 0;
		uint32_t lastTick = 0;
		uint64_t lastAt = 0;
		void Expire(uint64_t now);
		void Add(uint64_t now, uint32_t tick, unsigned delay);
	};
	static constexpr int kSlots = 8;
	struct Observation {
		int number = 0;
		unsigned delay = 0;
	};
	struct Stall {
		uint64_t at = 0;
		uint32_t tick = 0;
		int number = 0;
		bool shared = false;
	};
	std::array<int, kSlots> roster_{};
	std::array<uint64_t, kSlots> ids_{};
	uint64_t match_ = 0, pingAt_ = 0;
	int pingSource_ = 0;
	std::map<int, History> players_;
	std::deque<Stall> stalls_;
	uint32_t tick_ = 0;
	int seen_ = 0;
	bool ambiguous_ = false;
	std::array<Observation, kSlots> seenPlayers_{};
};
