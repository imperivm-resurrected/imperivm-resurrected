// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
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
