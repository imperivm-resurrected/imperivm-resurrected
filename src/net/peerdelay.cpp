// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/peerdelay.h"

#include <algorithm>

namespace {
constexpr uint64_t kWindowMs = 30000, kFreshMs = 8000;
constexpr unsigned kLateMs = 250;
constexpr size_t kMaxEvidenceTicks = 16;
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

void PeerDelayWindow::CompleteTurn(uint64_t now, uint32_t tick, unsigned intervalMs, unsigned plannedMs)
{
	while (!stalls_.empty() && now - stalls_.front().at >= kWindowMs) stalls_.pop_front();
	if (plannedMs >= intervalMs || intervalMs >= kWindowMs) return;
	const unsigned excess = intervalMs - plannedMs;
	if (excess <= kLateMs || (!stalls_.empty() && tick <= stalls_.back().tick)) return;
	// Keep a real stall even when its source cannot be distinguished. It invalidates earlier attributions.
	stalls_.push_back({now, tick});
	Stall &stall = stalls_.back();
	if (tick != tick_ || seen_ < 2 || ambiguous_) return;
	unsigned peak = 0, runnerUp = 0;
	int source = 0;
	for (int i = 0; i < seen_; i++) {
		const Observation &sample = seenPlayers_[i];
		stall.roster[i] = sample.number;
		if (sample.delay > peak) {
			runnerUp = peak;
			peak = sample.delay;
			source = sample.number;
		}
		else runnerUp = std::max(runnerUp, sample.delay);
	}
	// The arrival and the missed turn must account for one another within the lateness threshold.
	std::sort(stall.roster.begin(), stall.roster.begin() + seen_);
	stall.shared = runnerUp > kLateMs || (peak > kLateMs && peak <= runnerUp + kLateMs);
	if (!stall.shared && peak > kLateMs && excess <= peak + kLateMs && peak <= excess + kLateMs) stall.number = source;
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

std::vector<NetLagEvidence> PeerDelayWindow::Evidence(uint64_t now, const std::vector<int> &remotePlayers, bool *ambiguous)
{
	if (ambiguous) *ambiguous = false;
	if (remotePlayers.size() < 2 || remotePlayers.size() > kSlots) return {};
	std::array<int, kSlots> roster{};
	const auto end = std::copy(remotePlayers.begin(), remotePlayers.end(), roster.begin());
	std::sort(roster.begin(), end);
	if (roster.front() <= 0 || std::adjacent_find(roster.begin(), end) != end) return {};

	NetLagEvidence result;
	bool unaccounted = false;
	for (auto it = stalls_.rbegin(); it != stalls_.rend() && now - it->at < kWindowMs; ++it) {
		if (!it->number || it->roster != roster) {
			if (now - it->at < kFreshMs) {
				unaccounted = true;
				if (it->shared && it->roster == roster) {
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
	if (unaccounted || result.ticks.size() < 2) return {};
	std::reverse(result.ticks.begin(), result.ticks.end());
	result.firstRecentTick = std::max(result.firstRecentTick, result.ticks.front());
	return {result};
}
