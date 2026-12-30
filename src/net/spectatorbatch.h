// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

struct SpectatorRecord {
	uint32_t first = 0, count = 0, firstTick = 0, lastTick = 0;
	std::string bytes;
};

enum class SpectatorBatchKind { Snapshot, Ticks, FinalTicks };

struct SpectatorBatch {
	size_t end;
	uint32_t clock;
};

// A command is replayed at its tick. Once the viewer runs past it, appending the command is too late.
inline uint32_t SpectatorClockBefore(uint32_t clock, uint32_t nextTick)
{
	return nextTick ? (std::min)(clock, nextTick - 1) : 0;
}

inline SpectatorBatch PlanSpectatorBatch(const std::vector<SpectatorRecord> &records, size_t start, uint32_t visible, SpectatorBatchKind kind)
{
	size_t end = start, bytes = 0;
	while (end < records.size()) {
		const SpectatorRecord &record = records[end];
		if (kind != SpectatorBatchKind::FinalTicks && record.lastTick > visible) break;
		if (kind != SpectatorBatchKind::Snapshot && end > start && (end - start >= 200 || bytes + record.bytes.size() > 192 * 1024)) break;
		bytes += record.bytes.size();
		++end;
	}
	return {end, end < records.size() ? SpectatorClockBefore(visible, records[end].firstTick) : visible};
}

inline bool ReadSpectatorWord(const std::string &data, size_t &pos, uint32_t &value)
{
	if (pos > data.size() || data.size() - pos < sizeof(value)) return false;
	std::memcpy(&value, data.data() + pos, sizeof(value));
	pos += sizeof(value);
	return true;
}

// When the host may copy another record: a slow disk only takes a small share of the time, and never so little that the match gets ahead.
class SpectatorPace {
public:
	static constexpr double kRest = 9, kMostRestMs = 100;

	bool Ready(double now) const { return now >= next_; }
	void Spent(double from, double to) { next_ = to + (std::min)(kMostRestMs, kRest * (std::max)(0.0, to - from)); }

private:
	double next_ = 0;
};

// Which record begins at that bucket, or the place after the last one when it ends there; -1 when no record does.
inline int SpectatorRecordFrom(const std::vector<SpectatorRecord> &records, uint32_t bucket)
{
	for (size_t i = 0; i < records.size(); i++) {
		if (records[i].first == bucket) return static_cast<int>(i);
	}
	return !records.empty() && records.back().first + records.back().count == bucket ? static_cast<int>(records.size()) : -1;
}

// Whether a match loaded again brings the orders already copied, so that whoever watches goes on with what comes next.
template<class TickAt>
bool SpectatorHistoryGoesOn(const std::vector<SpectatorRecord> &records, size_t captured, size_t buckets, TickAt tickAt)
{
	return captured <= buckets && (records.empty() || (records.back().first + records.back().count == captured && tickAt(captured - 1) == records.back().lastTick));
}

struct SpectatorSnapshotHeader {
	uint32_t bytes = 0, buckets = 0, visible = 0;
	std::optional<bool> freeAttachment;
	// A copy of the match (game/matchshelf.h) and not its replay from the start.
	bool copy = false;
};

inline std::string SpectatorSnapshotBegin(uint32_t bytes, uint32_t buckets, uint32_t visible, uint32_t clock, bool freeAttachment, bool copy = false)
{
	const uint32_t words[] = {bytes, buckets, visible, clock, freeAttachment ? 1u : 0u, copy ? 1u : 0u};
	return std::string(reinterpret_cast<const char *>(words), sizeof(words));
}

inline bool ReadSpectatorSnapshotBegin(const std::string &data, SpectatorSnapshotHeader &header)
{
	size_t pos = 0;
	SpectatorSnapshotHeader next;
	if (!ReadSpectatorWord(data, pos, next.bytes) || !next.bytes || !ReadSpectatorWord(data, pos, next.buckets) ||
		!ReadSpectatorWord(data, pos, next.visible)) return false;
	// Older snapshots end after the visible tick or the host's clock. Neither specifies attachment rules.
	uint32_t clock = 0, attachmentFlag = 0, copyFlag = 0;
	if (pos < data.size() && !ReadSpectatorWord(data, pos, clock)) return false;
	if (pos < data.size()) {
		if (!ReadSpectatorWord(data, pos, attachmentFlag) || attachmentFlag > 1) return false;
		next.freeAttachment = attachmentFlag != 0;
	}
	if (pos < data.size()) {
		if (!ReadSpectatorWord(data, pos, copyFlag) || copyFlag > 1) return false;
		next.copy = copyFlag != 0;
	}
	header = next;
	return true;
}

// A copy of an earlier moment of the match, for a spectator who goes back to before they came in: every part says which one and where it goes.
// With no bytes, the host has none.
struct SpectatorCopy {
	uint32_t tick = 0, buckets = 0, bytes = 0;
	std::string data;

	bool Whole() const { return data.size() == bytes; }

	static std::string Part(uint32_t tick, uint32_t buckets, const std::string &packed, size_t at, size_t size)
	{
		const uint32_t words[] = {tick, buckets, static_cast<uint32_t>(packed.size()), static_cast<uint32_t>(at)};
		std::string out(reinterpret_cast<const char *>(words), sizeof(words));
		return at < packed.size() ? out + packed.substr(at, size) : out;
	}

	static bool Starts(const std::string &part)
	{
		size_t pos = 3 * sizeof(uint32_t);
		uint32_t at = 0;
		return ReadSpectatorWord(part, pos, at) && !at;
	}

	bool Add(const std::string &part)
	{
		size_t pos = 0;
		uint32_t t = 0, b = 0, total = 0, at = 0;
		if (!ReadSpectatorWord(part, pos, t) || !ReadSpectatorWord(part, pos, b) || !ReadSpectatorWord(part, pos, total) || !ReadSpectatorWord(part, pos, at)) return false;
		if (!at) {
			*this = SpectatorCopy();
			tick = t;
			buckets = b;
			bytes = total;
		}
		if (t != tick || b != buckets || total != bytes || at != data.size() || part.size() - pos > bytes - data.size()) return false;
		data.append(part, pos, std::string::npos);
		return true;
	}
};

enum class SpectatorReceive { Applied, Duplicate, Retry, Failed };

// A failed native append can leave some buckets in the game, so only retry at a known record boundary.
template<class Append>
SpectatorReceive ApplySpectatorBatch(const std::string &data, size_t pos, uint32_t first, uint32_t count, uint32_t clock,
	size_t &buckets, uint32_t &limit, Append append)
{
	if (first < buckets) return SpectatorReceive::Duplicate;
	if (first > buckets) return SpectatorReceive::Retry;
	for (uint32_t i = 0; i < count; ++i) {
		uint32_t len = 0;
		if (!ReadSpectatorWord(data, pos, len) || !len || len > data.size() - pos) return SpectatorReceive::Retry;
		const int n = append(data.substr(pos, len));
		if (n < 0) return SpectatorReceive::Failed;
		if (n == 0) return SpectatorReceive::Retry;
		buckets += static_cast<size_t>(n);
		pos += len;
	}
	limit = (std::max)(limit, clock);
	return SpectatorReceive::Applied;
}

inline bool ApplySpectatorEnd(const std::string &data, size_t buckets, bool awaitingResend, uint32_t &limit)
{
	size_t pos = 0;
	uint32_t clock = 0, expected = 0;
	if (!ReadSpectatorWord(data, pos, clock)) return false;
	// Older hosts send only the clock. Their last ticks packet must already cover it.
	if (pos == data.size()) return !awaitingResend && clock <= limit;
	if (!ReadSpectatorWord(data, pos, expected) || expected != buckets || pos != data.size()) return false;
	limit = (std::max)(limit, clock);
	return true;
}
