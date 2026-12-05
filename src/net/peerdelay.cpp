// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/peerdelay.h"

#include <algorithm>

namespace {
constexpr uint64_t kWindowMs = 30000, kFreshMs = 8000, kPingFreshMs = 2500;
constexpr unsigned kLateMs = 250;
constexpr size_t kMaxEvidenceTicks = 16;
}

NetTurnInterval NetTurnClock::Advance(double enteredMs, double finishedMs, uint32_t tick, unsigned budget)
{
	if (started_ && tick == tick_) {
		if (!budget) budget_ = 0;
		return {true};
	}
	const bool sequential = started_ && tick == tick_ + 1;
	auto elapsed = [&](double end) -> unsigned {
		const double ms = end - at_;
		return sequential && ms >= 0 && ms < UINT32_MAX ? static_cast<unsigned>(ms + 0.5) : 0;
	};
	NetTurnInterval result{false, sequential, elapsed(finishedMs), elapsed(enteredMs), budget_};
	started_ = true;
	at_ = finishedMs;
	tick_ = tick;
	budget_ = budget;
	return result;
}

void PeerDelayWindow::History::Expire(uint64_t now)
{
	while (!peaks.empty() && now - peaks.front().at >= kWindowMs) peaks.pop_front();
	while (!late.empty() && now - late.front().at >= kWindowMs) {
		over250 -= late.front().value;
		late.pop_front();
	}
}

void PeerDelayWindow::History::Add(uint64_t now, uint32_t tick, unsigned delay)
{
	Expire(now);
	const bool repeat = !peaks.empty() && lastTick == tick;
	if (!peaks.empty() && (tick < lastTick || (repeat && delay <= lastDelay))) return;
	if (!repeat) lastAt = now;
	// A later higher value outlives earlier lower ones; the front is always the rolling maximum.
	if (peaks.empty() || peaks.back().at != lastAt || delay > peaks.back().value) {
		while (!peaks.empty() && peaks.back().value <= delay) peaks.pop_back();
		peaks.push_back({lastAt, delay});
	}
	if (delay > kLateMs && (!repeat || lastDelay <= kLateMs)) {
		if (!late.empty() && late.back().at == lastAt) late.back().value++;
		else late.push_back({lastAt, 1});
		over250++;
	}
	lastDelay = delay;
	lastTick = tick;
}

void PeerDelayWindow::Note(uint64_t now, uint32_t tick, unsigned a, unsigned b, unsigned c, unsigned d, unsigned delayMs)
{
	if (tick != tick_) {
		tick_ = tick;
		seen_ = 0;
		ambiguous_ = false;
	}
	// Only VNet's 127.77.x.y belongs to Steam's room numbering. A LAN address can have the same low bytes.
	if (a != 127 || b != 77 || c > 255 || d > 255 || !(c || d) || delayMs > 100000) {
		ambiguous_ = true;
		return;
	}
	const int number = static_cast<int>(c * 256 + d);
	players_[number].Add(now, tick, delayMs);
	for (int i = 0; i < seen_; i++) {
		if (seenPlayers_[i].number == number) {
			seenPlayers_[i].delay = std::max(seenPlayers_[i].delay, delayMs);
			return;
		}
	}
	if (seen_ < kSlots) seenPlayers_[seen_++] = {number, delayMs};
	else ambiguous_ = true;
}

void PeerDelayWindow::SamplePings(uint64_t now, uint64_t match, std::vector<NetPeerPing> peers)
{
	std::sort(peers.begin(), peers.end(), [](const auto &a, const auto &b) { return a.number < b.number; });
	std::array<int, kSlots> roster{};
	std::array<uint64_t, kSlots> ids{};
	int high = 0;
	bool complete = match && peers.size() >= 2 && peers.size() <= kSlots;
	for (size_t i = 0; complete && i < peers.size(); i++) {
		const NetPeerPing &p = peers[i];
		if (p.number <= 0 || !p.id || (i && roster[i - 1] == p.number) || std::find(ids.begin(), ids.end(), p.id) != ids.end()) {
			complete = false;
			break;
		}
		roster[i] = p.number;
		ids[i] = p.id;
		if (p.ms > kLagVotePingMs) high = high ? -1 : p.number;
	}
	if (match != match_ || roster != roster_ || ids != ids_) stalls_.clear();
	match_ = match;
	roster_ = roster;
	ids_ = ids;
	pingAt_ = now;
	pingSource_ = complete && std::all_of(peers.begin(), peers.end(), [](const auto &p) { return p.ms >= 0; }) ? high : 0;
}

void PeerDelayWindow::CompleteTurn(uint64_t now, uint32_t tick, unsigned intervalMs, unsigned plannedMs, const NetTurnPackets &packets)
{
	while (!stalls_.empty() && now - stalls_.front().at >= kWindowMs) stalls_.pop_front();
	if (plannedMs >= intervalMs || intervalMs >= kWindowMs) return;
	const unsigned excess = intervalMs - plannedMs;
	if (excess <= kLateMs || (!stalls_.empty() && tick <= stalls_.back().tick)) return;
	stalls_.push_back({now, tick});
	Stall &stall = stalls_.back();
	if (!pingSource_ || now - pingAt_ >= kPingFreshMs) return;
	if (pingSource_ < 0) {
		stall.shared = true;
		return;
	}

	unsigned peak = 0, runnerUp = 0;
	std::array<int, kSlots> logged{};
	if (tick_ == tick) {
		if (ambiguous_) return;
		for (int i = 0; i < seen_; i++) {
			const auto &sample = seenPlayers_[i];
			logged[i] = sample.number;
			if (sample.number == pingSource_) peak = sample.delay;
			else runnerUp = std::max(runnerUp, sample.delay);
		}
		std::sort(logged.begin(), logged.begin() + seen_);
		if (runnerUp > kLateMs || (peak > kLateMs && peak <= runnerUp + kLateMs)) {
			stall.shared = true;
			return;
		}
	}

	if (packets.count) {
		if (packets.count < 2 || packets.count > kSlots) return;
		std::array<int, kSlots> arrived{};
		unsigned targetAge = UINT32_MAX, otherAge = UINT32_MAX;
		for (unsigned i = 0; i < packets.count; i++) {
			const auto &packet = packets.peers[i];
			arrived[i] = packet.number;
			if (packet.number == pingSource_) targetAge = packet.ageMs;
			else otherAge = std::min(otherAge, packet.ageMs);
		}
		const auto end = arrived.begin() + packets.count;
		std::sort(arrived.begin(), end);
		const auto rosterEnd = std::find(roster_.begin(), roster_.end(), 0);
		if (arrived.front() <= 0 || std::adjacent_find(arrived.begin(), end) != end ||
			!std::includes(arrived.begin(), end, roster_.begin(), rosterEnd)) return;
		if (otherAge <= kLateMs && (targetAge >= otherAge || otherAge - targetAge <= kLateMs)) {
			stall.shared = true;
			return;
		}
		// The last player's data must have arrived near the advance, by itself, late enough to explain the missed budget.
		if (targetAge <= kLateMs && excess > targetAge + kLateMs && otherAge > targetAge + kLateMs && excess <= otherAge - targetAge + kLateMs)
			stall.number = pingSource_;
	}
	else if (logged == roster_ && peak > kLateMs && excess <= peak + kLateMs && peak <= excess + kLateMs) {
		stall.number = pingSource_;
	}
}

std::vector<NetPeerDelay> PeerDelayWindow::Stats(uint64_t now)
{
	std::vector<NetPeerDelay> out;
	for (auto it = players_.begin(); it != players_.end();) {
		History &p = it->second;
		p.Expire(now);
		if (p.peaks.empty()) it = players_.erase(it);
		else {
			out.push_back({it->first, static_cast<int>(p.peaks.front().value), p.over250});
			++it;
		}
	}
	return out;
}

std::vector<NetLagEvidence> PeerDelayWindow::Evidence(uint64_t now, bool *ambiguous)
{
	if (ambiguous) *ambiguous = false;
	if (!pingSource_ || now - pingAt_ >= kPingFreshMs) return {};
	NetLagEvidence result;
	bool unaccounted = false;
	for (auto it = stalls_.rbegin(); it != stalls_.rend() && now - it->at < kWindowMs; ++it) {
		if (!it->number) {
			if (now - it->at < kFreshMs) {
				unaccounted = true;
				if (it->shared) {
					if (ambiguous) *ambiguous = true;
					return {};
				}
			}
			continue;
		}
		if (now - it->at < kFreshMs) {
			if (result.number && result.number != it->number) {
				if (ambiguous) *ambiguous = true;
				return {};
			}
			result.number = it->number;
			result.firstRecentTick = it->tick;
		}
		if (result.number == it->number && result.ticks.size() < kMaxEvidenceTicks) result.ticks.push_back(it->tick);
	}
	if (unaccounted || result.number != pingSource_ || result.ticks.size() < 2) return {};
	std::reverse(result.ticks.begin(), result.ticks.end());
	result.firstRecentTick = std::max(result.firstRecentTick, result.ticks.front());
	return {result};
}
