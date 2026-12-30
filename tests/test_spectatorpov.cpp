// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/spectatorpov.h"
#include "net/sharemsg.h"

using namespace spectatorpov;

static bool Decode(const std::string &wire, PlayerPovFrame &f)
{
	size_t p = 0;
	return ReadFrame(wire, p, f) && p == wire.size();
}

int main()
{
	CHECK(SpectatorSenderAllowed(kSpPov, false, true));
	CHECK(!SpectatorSenderAllowed(kSpPov, true, false));
	CHECK(SpectatorSenderAllowed(kSpHello, true, false));
	CHECK(!SpectatorSenderAllowed(kSpResend, false, true));
	CHECK(SpectatorSenderAllowed(kSpAskCopy, true, false) && !SpectatorSenderAllowed(kSpAskCopy, false, true));
	CHECK(SpectatorSenderAllowed(kSpCopy, false, true) && !SpectatorSenderAllowed(kSpCopy, true, false));
	struct Camera { uint32_t clock; };
	std::vector<Camera> cams(604, {80});
	cams[302].clock = 101;
	size_t camNext = 0;
	std::vector<uint32_t> sent;
	auto record = [&](const Camera &cam) { sent.push_back(cam.clock); };
	CHECK(CameraBatch(cams, camNext, 100, false, 300, record) == 300 && camNext == 300);
	CHECK(CameraBatch(cams, camNext, 100, false, 300, record) == 2 && camNext == 302);
	CHECK(CameraBatch(cams, camNext, 100, true, 300, record) == 300 && camNext == 603);
	CHECK(CameraBatch(cams, camNext, 100, true, 300, record) == 1 && camNext == 604);
	CHECK(sent.size() == 603 && std::find(sent.begin(), sent.end(), 101u) == sent.end());
	PlayerPovFrame f;
	f.clock = 100;
	f.cursor = {PovSpace::Bar, 8192, 65535, 42};
	f.dragStart = {PovSpace::Map, -140, 240};
	f.click = PovClick::Left;
	f.strategicMap = true;
	f.hasSelection = true;
	f.selection = {45, 37, 66};
	std::string wire;
	WriteFrame(wire, f);
	PlayerPovFrame decoded;
	CHECK(Decode(wire, decoded));
	CHECK(decoded.clock == 100 && decoded.cursor.command == 42 && decoded.click == PovClick::Left && decoded.strategicMap);
	CHECK(decoded.dragStart.x == -140 && decoded.selection == f.selection);
	for (size_t i = 0; i < wire.size(); ++i) CHECK(!Decode(wire.substr(0, i), decoded));
	CHECK(!Decode(wire + "x", decoded));
	auto bad = wire;
	bad[4] = 20;
	CHECK(!Decode(bad, decoded));
	bad = wire;
	bad[bad.size() - 2] = bad.back() = static_cast<char>(0xff);
	CHECK(!Decode(bad, decoded));
	auto tooMany = f;
	tooMany.selection.resize(kPovMaxSelection + 1);
	bad.clear();
	WriteFrame(bad, tooMany);
	CHECK(!Decode(bad, decoded));

	Timeline source, other;
	source.Add(f);
	f.clock = 120;
	f.cursor = {PovSpace::Map, 1000, 500};
	f.hasSelection = false;
	f.selection.clear();
	f.click = PovClick::Right;
	source.Add(f);
	f.click = PovClick::None;
	f.strategicMap = false;
	f.clock = 180;
	f.hasSelection = true;
	source.Add(f);
	other.Add(f);
	PlayerPovView view;
	CHECK(!source.View(99, view));
	CHECK(source.View(125, view) && view.clicks.size() == 2 && view.clicks.back().point.x == 1000 && view.selection.size() == 3);
	CHECK(source.View(100, view) && view.clicks.size() == 1 && view.cursor.command == 42 && view.selection.size() == 3 && view.strategicMap);
	CHECK(source.View(180, view) && view.clicks.empty() && !view.strategicMap);
	CHECK(other.View(180, view) && view.selection.empty() && view.clicks.empty());
	CHECK(source.View(720, view) && view.selection.empty() && view.clicks.empty());
	CHECK(!source.View(6000, view));

	size_t next = 0;
	CHECK(Batch(source, 3, next, 99).empty() && next == 0);
	std::string batch = Batch(source, 3, next, 119);
	std::vector<PlayerPovFrame> frames;
	unsigned player = 10;
	CHECK(ReadBatch(batch, player, frames));
	CHECK(player == 3 && frames.size() == 1 && frames[0].cursor.command == 42);
	CHECK(next == 1 && Batch(source, 3, next, 119).empty());
	CHECK(VisibleClock(180, true, false, 119) == 119 && VisibleClock(180, true, true, 119) == 180);
	CHECK(VisibleClock(60, true, false, 119) == 60 && VisibleClock(119, false, true, 200) == 119);
	batch = Batch(source, 3, next, VisibleClock(180, true, false, 179));
	CHECK(next == 2);
	frames.clear();
	CHECK(ReadBatch(batch, player, frames) && frames.size() == 1 && frames[0].clock == 120);
	batch = Batch(source, 3, next, 180);
	CHECK(next == 3 && !batch.empty());
	frames.clear();
	CHECK(!ReadBatch(batch + "X", player, frames));
	batch[0] = static_cast<char>(kPlayers);
	frames.clear();
	CHECK(!ReadBatch(batch, player, frames));

	f.clock = 30200;
	f.hasSelection = false;
	source.Add(f);
	CHECK(source.StartAt(90000) == 2);
	for (uint32_t i = 0; i < 65537; ++i) {
		f.clock = 50000 + i;
		source.Add(f);
	}
	CHECK(source.First() > 0 && source.End() - source.First() == 65536);
	next = 0;
	batch = Batch(source, 0, next, 90000);
	CHECK(batch.size() <= kBatchBytes && next > source.First());
	source = {};
	CHECK(source.First() == 0 && source.End() == 0 && !source.View(200, view));
	f.clock = 15;
	f.hasSelection = true;
	f.selection = {108};
	source.Add(f);
	CHECK(source.View(15, view) && view.selection == f.selection && view.clicks.empty());

	// A classic player seen with the camera: their strategic map is the whole map, and closing it gives the spectator's own zoom back.
	FollowZoom z;
	CHECK(z.Camera(false, 0, 800) == 0);
	CHECK(z.Camera(true, 0, 800) == 1);
	CHECK(z.Camera(true, 0, 156) == 1);
	CHECK(z.Camera(false, 0, 156) == 800);
	CHECK(z.Camera(false, 0, 800) == 0);
	// A player with the camera: always their zoom.
	CHECK(z.Camera(false, 300, 800) == 300);
	// Seen without the camera: the strategic map while they are far out, without coming and going near the limit.
	CHECK(!z.WholeMap(false, 0) && !z.WholeMap(false, 1000) && !z.WholeMap(false, 500));
	CHECK(z.WholeMap(false, 400) && z.WholeMap(false, 500) && !z.WholeMap(false, 600));
	CHECK(z.WholeMap(true, 0) && !z.WholeMap(false, 0));
	return test::Summary("spectatorpov");
}
