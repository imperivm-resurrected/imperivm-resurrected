// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/spectatorbatch.h"

int main()
{
	std::vector<SpectatorRecord> records = {{0, 128, 0, 12000, {}}, {128, 128, 12100, 25000, {}}};
	// The delay falls inside a record. Advancing to 18000 would miss its first orders.
	const auto snapshot = PlanSpectatorBatch(records, 0, 18000, SpectatorBatchKind::Snapshot);
	CHECK_EQ(snapshot.end, 1u);
	CHECK_EQ(snapshot.clock, 12099u);
	const auto heartbeat = PlanSpectatorBatch(records, snapshot.end, 20000, SpectatorBatchKind::Ticks);
	CHECK_EQ(heartbeat.end, snapshot.end);
	CHECK_EQ(heartbeat.clock, snapshot.clock);

	// The host is still copying the replay after a late join. The next native bucket starts at 25100.
	const uint32_t captured = SpectatorClockBefore(600000, 25100);
	const auto caughtUp = PlanSpectatorBatch(records, heartbeat.end, captured, SpectatorBatchKind::Ticks);
	CHECK_EQ(caughtUp.end, 2u);
	CHECK_EQ(caughtUp.clock, 25099u);
	CHECK_EQ(SpectatorClockBefore(600000, 0), 0u);

	records[0].bytes.resize(180 * 1024);
	records[1].bytes.resize(20 * 1024);
	for (auto kind : {SpectatorBatchKind::Ticks, SpectatorBatchKind::FinalTicks}) {
		const auto first = PlanSpectatorBatch(records, 0, 30000, kind);
		CHECK_EQ(first.end, 1u);
		CHECK_EQ(first.clock, 12099u);
		const auto second = PlanSpectatorBatch(records, first.end, 30000, kind);
		CHECK_EQ(second.end, 2u);
		CHECK_EQ(second.clock, 30000u);
	}
	CHECK_EQ(PlanSpectatorBatch(records, 0, 30000, SpectatorBatchKind::Snapshot).end, 2u);
	// One instant can span multiple records. Deliver all of them before the viewer plays it.
	records.assign(201, {0, 1, 6000, 6000, {}});
	const auto limited = PlanSpectatorBatch(records, 0, 10000, SpectatorBatchKind::Ticks);
	CHECK_EQ(limited.end, 200u);
	CHECK_EQ(limited.clock, 5999u);
	CHECK_EQ(PlanSpectatorBatch(records, limited.end, 10000, SpectatorBatchKind::Ticks).clock, 10000u);
	return test::Summary("spectatorbatch");
}
