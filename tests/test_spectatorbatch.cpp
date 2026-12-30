// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/spectatorbatch.h"

static std::string Word(uint32_t n)
{
	return std::string(reinterpret_cast<const char *>(&n), sizeof(n));
}

int main()
{
	const std::string legacy = Word(2000) + Word(2) + Word(900);
	SpectatorSnapshotHeader header;
	for (bool freeAttachment : {false, true}) {
		const std::string wire = SpectatorSnapshotBegin(2000, 2, 900, 1200, freeAttachment);
		CHECK_EQ(wire.substr(0, 16), legacy + Word(1200));
		CHECK(ReadSpectatorSnapshotBegin(wire, header));
		CHECK(!header.copy);
		CHECK_EQ(header.bytes, 2000u);
		CHECK_EQ(header.buckets, 2u);
		CHECK_EQ(header.visible, 900u);
		CHECK(header.freeAttachment.has_value() && *header.freeAttachment == freeAttachment);
	}
	CHECK(ReadSpectatorSnapshotBegin(legacy + Word(1200), header));
	CHECK(!header.freeAttachment.has_value());
	CHECK(ReadSpectatorSnapshotBegin(legacy, header));
	CHECK(!header.freeAttachment.has_value());
	CHECK(!ReadSpectatorSnapshotBegin(legacy + "x", header));
	CHECK(!ReadSpectatorSnapshotBegin(legacy + Word(1200) + "x", header));
	CHECK(!ReadSpectatorSnapshotBegin(legacy + Word(1200) + Word(2), header));
	CHECK(!ReadSpectatorSnapshotBegin(SpectatorSnapshotBegin(0, 0, 0, 0, false), header));

	CHECK(ReadSpectatorSnapshotBegin(SpectatorSnapshotBegin(2000, 2, 900, 1200, false, true), header));
	CHECK(header.copy);
	CHECK(!ReadSpectatorSnapshotBegin(legacy + Word(1200) + Word(0) + Word(2), header));

	SpectatorCopy copy;
	const std::string packed = "0123456789";
	CHECK(copy.Add(SpectatorCopy::Part(600, 7, packed, 0, 4)) && !copy.Whole());
	CHECK(!copy.Add(SpectatorCopy::Part(600, 7, packed, 8, 4)));
	CHECK(!copy.Add(SpectatorCopy::Part(601, 7, packed, 4, 4)));
	CHECK(copy.Add(SpectatorCopy::Part(600, 7, packed, 4, 4)));
	CHECK(copy.Add(SpectatorCopy::Part(600, 7, packed, 8, 4)) && copy.Whole());
	CHECK(copy.data == packed && copy.tick == 600 && copy.buckets == 7);
	CHECK(!copy.Add(SpectatorCopy::Part(600, 7, packed, 0, 4) + "too much more"));
	CHECK(copy.Add(SpectatorCopy::Part(0, 0, "", 0, 4)) && copy.Whole() && !copy.bytes);
	CHECK(!copy.Add("short"));
	CHECK(SpectatorCopy::Starts(SpectatorCopy::Part(600, 7, packed, 0, 4)) && SpectatorCopy::Starts(SpectatorCopy::Part(0, 0, "", 0, 4)));
	CHECK(!SpectatorCopy::Starts(SpectatorCopy::Part(600, 7, packed, 4, 4)) && !SpectatorCopy::Starts("short"));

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

	// Copying five minutes of orders takes a tenth of the time of the thread, and on a very slow disk it still goes faster than the match.
	for (double cost : {0.5, 7.0, 60.0}) {
		SpectatorPace pace;
		double now = 1000, busy = 0;
		int copied = 0;
		CHECK(pace.Ready(now));
		for (; now < 61000; now += 4) {
			if (!pace.Ready(now)) continue;
			pace.Spent(now, now + cost);
			now += cost;
			busy += cost;
			++copied;
			CHECK(!pace.Ready(now));
		}
		CHECK(copied >= 60 * 1000 / 250);
		if (cost < 10) CHECK(busy <= 60000 * 0.11);
	}

	size_t buckets = 5;
	uint32_t limit = 100;
	int calls = 0;
	auto append = [&](const std::string &record) {
		++calls;
		return record == "a" ? 3 : 2;
	};
	const std::string a = Word(1) + "a", b = Word(1) + "b";
	CHECK(ApplySpectatorBatch(a + Word(2) + "x", 0, 5, 2, 200, buckets, limit, append) == SpectatorReceive::Retry);
	CHECK_EQ(buckets, 8u);
	CHECK_EQ(limit, 100u);
	CHECK(ApplySpectatorBatch(b, 0, 10, 1, 300, buckets, limit, append) == SpectatorReceive::Retry);
	CHECK(ApplySpectatorBatch(a, 0, 5, 1, 200, buckets, limit, append) == SpectatorReceive::Duplicate);
	CHECK_EQ(calls, 1);
	// A local write failure can retry the same record. A native append failure can have already modified the replay.
	CHECK(ApplySpectatorBatch(b, 0, 8, 1, 200, buckets, limit, [](const std::string &) { return 0; }) == SpectatorReceive::Retry);
	CHECK(ApplySpectatorBatch(b, 0, 8, 1, 200, buckets, limit, [](const std::string &) { return -1; }) == SpectatorReceive::Failed);
	CHECK_EQ(buckets, 8u);
	CHECK_EQ(limit, 100u);
	CHECK(!ApplySpectatorEnd(Word(100) + Word(10), buckets, false, limit));
	CHECK(!ApplySpectatorEnd(Word(200), buckets, false, limit));
	CHECK(!ApplySpectatorEnd(Word(100), buckets, true, limit));
	CHECK(ApplySpectatorBatch(b, 0, 8, 1, 200, buckets, limit, append) == SpectatorReceive::Applied);
	CHECK_EQ(buckets, 10u);
	CHECK_EQ(limit, 200u);
	CHECK_EQ(calls, 2);
	CHECK(ApplySpectatorEnd(Word(200), buckets, false, limit));
	CHECK(!ApplySpectatorEnd(Word(200) + "x", buckets, false, limit));
	CHECK(ApplySpectatorEnd(Word(220) + Word(10), buckets, true, limit));
	CHECK_EQ(limit, 220u);

	// Whoever was cut off goes on where a record begins, also after the last one.
	const std::vector<SpectatorRecord> kept = {{40, 10, 1000, 1900, {}}, {50, 5, 2000, 2400, {}}};
	CHECK_EQ(SpectatorRecordFrom(kept, 40), 0);
	CHECK_EQ(SpectatorRecordFrom(kept, 50), 1);
	CHECK_EQ(SpectatorRecordFrom(kept, 55), 2);
	CHECK_EQ(SpectatorRecordFrom(kept, 45), -1);
	CHECK_EQ(SpectatorRecordFrom(kept, 56), -1);
	CHECK_EQ(SpectatorRecordFrom({}, 0), -1);

	// The match loaded again: the same orders and maybe one more, fewer of them, or others.
	const auto ticks = [](size_t i) { return i == 54 ? 2400u : 0u; };
	CHECK(SpectatorHistoryGoesOn(kept, 55, 56, ticks));
	CHECK(SpectatorHistoryGoesOn(kept, 55, 55, ticks));
	CHECK(!SpectatorHistoryGoesOn(kept, 55, 54, ticks));
	CHECK(!SpectatorHistoryGoesOn(kept, 55, 60, [](size_t) { return 2500u; }));
	CHECK(SpectatorHistoryGoesOn({}, 0, 15445, ticks));
	CHECK(SpectatorHistoryGoesOn({}, 40, 60, ticks));
	CHECK(!SpectatorHistoryGoesOn({}, 40, 30, ticks));
	return test::Summary("spectatorbatch");
}
