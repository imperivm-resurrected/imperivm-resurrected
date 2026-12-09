// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "check.h"

#include <cmath>
#include <limits>
#include <vector>
#include <string>

#include "core/scroll.h"
#include "mods/themes.h"

using namespace scroll;

namespace {

const double kInf = std::numeric_limits<double>::infinity(), kNan = std::numeric_limits<double>::quiet_NaN();

// The AsvrMod VII strip: 8192x768 at Speed 30, on the 1920x1080 menu.
const int64_t kW = ScaledWidth(8192, 768, 1080);

void TheOriginalsNumbers()
{
	// At the design height the strip is 1:1 and moves Speed pixels a second, as the game's Draw does (006c0070: t * Speed / 1000).
	CHECK_EQ(ScaledWidth(8192, 768, 768), int64_t(8192));
	CHECK_EQ(Column(1000, 30, 768, 0, 8192), int64_t(30));
	CHECK_EQ(Column(0, 30, 768, 0, 8192), int64_t(0));
	CHECK_EQ(Column(10000, 30, 768, 0, 8192), int64_t(300));
	// It scales with the window: the same share of the screen at any size (1080 / 768 = 1.40625).
	CHECK_EQ(kW, int64_t(11520));
	CHECK_EQ(Column(1000, 30, 1080, 0, kW), int64_t(42));
	CHECK_EQ(Column(1000, 30, 2160, 0, ScaledWidth(8192, 768, 2160)), int64_t(84));
	// Where it started counts: a quarter of the strip.
	CHECK_EQ(Column(0, 30, 768, 0.25, 8192), int64_t(2048));
	CHECK_EQ(Column(0, 30, 768, 1.25, 8192), int64_t(2048));
	CHECK_EQ(Column(0, 30, 768, -0.75, 8192), int64_t(2048));
}

void ItWrapsAtTheWidth()
{
	// The picture is drawn twice side by side: after one whole width it is where it started.
	CHECK_EQ(Column(8192.0 / 30 * 1000, 30, 768, 0, 8192), int64_t(0));
	CHECK_EQ(Column(8192.0 / 30 * 1000 + 1000, 30, 768, 0, 8192), int64_t(30));
	for (double t = 0; t < 600000; t += 997) {
		const int64_t c = Column(t, 30, 1080, 0.3, kW);
		CHECK(c >= 0 && c < kW);
	}
	// Moving left to right: the column grows with time (the picture goes left), and a negative speed goes the other way, wrapping below 0.
	CHECK(Column(2000, 30, 768, 0, 8192) > Column(1000, 30, 768, 0, 8192));
	CHECK_EQ(Column(1000, -30, 768, 0, 8192), int64_t(8192 - 30));
	CHECK_EQ(Column(1000, 0, 768, 0.5, 8192), int64_t(4096));
}

void HostileNumbers()
{
	CHECK_EQ(Column(kNan, 30, 768, 0, 8192), int64_t(0));
	CHECK_EQ(Column(-5000, 30, 768, 0, 8192), int64_t(0));
	CHECK_EQ(Column(-kInf, 30, 768, 0, 8192), int64_t(0));
	CHECK_EQ(Column(1000, kNan, 768, 0, 8192), int64_t(0));
	CHECK_EQ(Column(1000, kInf, 768, 0, 8192), int64_t(0));
	CHECK_EQ(Column(1000, -kInf, 768, 0, 8192), int64_t(0));
	CHECK_EQ(Column(1000, 1e300, 768, 0, 8192), Column(1000, kMaxSpeed, 768, 0, 8192));
	CHECK_EQ(Column(0, 30, 768, kNan, 8192), int64_t(0));
	CHECK_EQ(Column(0, 30, 768, kInf, 8192), int64_t(0));
	// A time of centuries: a column of the strip, whatever it is, and the same one at the cut-off.
	const int64_t huge = Column(1e30, 30, 1080, 0, kW), cut = Column(kMaxElapsedMs, 30, 1080, 0, kW);
	CHECK(huge >= 0 && huge < kW);
	CHECK_EQ(huge, cut);
	CHECK_EQ(Column(kInf, 30, 1080, 0, kW), int64_t(0));
	// No strip, no window.
	CHECK_EQ(Column(1000, 30, 768, 0, 0), int64_t(0));
	CHECK_EQ(Column(1000, 30, 768, 0, -5), int64_t(0));
	CHECK_EQ(Column(1000, 30, 0, 0, 8192), int64_t(0));
	CHECK_EQ(Column(1000, 30, -768, 0, 8192), int64_t(0));
	CHECK_EQ(ScaledWidth(0, 768, 1080), int64_t(0));
	CHECK_EQ(ScaledWidth(8192, 0, 1080), int64_t(0));
	CHECK_EQ(ScaledWidth(8192, 768, 0), int64_t(0));
	// A strip that would be less than a pixel wide is one: the ring never has a zero width to take a remainder by.
	CHECK_EQ(ScaledWidth(1, 4096, 1), int64_t(1));
	CHECK_EQ(SafeSpeed(kNan), kDefaultSpeed);
	CHECK_EQ(SafeSpeed(kInf), kDefaultSpeed);
	CHECK_EQ(SafeSpeed(5000), kMaxSpeed);
	CHECK_EQ(SafeSpeed(-5000), -kMaxSpeed);
	CHECK_EQ(SafeSpeed(-12.5), -12.5);
	CHECK_EQ(SafeSpeed(0), 0.0);
	CHECK_EQ(FloorMod(-1, 10), int64_t(9));
	CHECK_EQ(FloorMod(-20, 10), int64_t(0));
	CHECK_EQ(FloorMod(7, 0), int64_t(0));
}

void TheClockNeverRunsAway()
{
	CHECK_EQ(Step(100, 1050, 1000, true), 150.0);
	// Stopped (another screen on top, minimised): no time passes.
	CHECK_EQ(Step(100, 1050, 1000, false), 100.0);
	// A clock that went back, stood still, or is not a number: nothing.
	CHECK_EQ(Step(100, 900, 1000, true), 100.0);
	CHECK_EQ(Step(100, 1000, 1000, true), 100.0);
	CHECK_EQ(Step(100, kNan, 1000, true), 100.0);
	CHECK_EQ(Step(100, kInf, 1000, true), 100.0);
	// A jump (sleep, a debugger, a stalled game): a step of at most kMaxStepMs, not the whole time.
	CHECK_EQ(Step(100, 1e9, 1000, true), 100.0 + kMaxStepMs);
}

void TheRingFillsOnlyWhatCameIn()
{
	// Nothing in it yet, or a jump of a window or more: all of it.
	CHECK_EQ(RingFill(0, 5, 100, false).count, int64_t(100));
	CHECK_EQ(RingFill(0, 5, 100, false).first, int64_t(5));
	CHECK_EQ(RingFill(10, 110, 100, true).count, int64_t(100));
	CHECK_EQ(RingFill(110, 10, 100, true).first, int64_t(10));
	// Moving right by 2: the two columns on the right edge; left by 3: the three on the left edge; standing: none.
	CHECK_EQ(RingFill(10, 12, 100, true).first, int64_t(110));
	CHECK_EQ(RingFill(10, 12, 100, true).count, int64_t(2));
	CHECK_EQ(RingFill(10, 7, 100, true).first, int64_t(7));
	CHECK_EQ(RingFill(10, 7, 100, true).count, int64_t(3));
	CHECK_EQ(RingFill(10, 10, 100, true).count, int64_t(0));
	CHECK_EQ(RingFill(10, 109, 100, true).count, int64_t(99));
	// Walked a frame at a time, both ways, past the wrap, at speeds from a crawl to a rush: after every move the ring holds, in the slot of each column in view,
	// that very column (the strip's wrapped one), so what is painted is what the strip shows.
	const int64_t w = 64, strip = 500;
	for (double speed : {30.0, -30.0, 0.0, 5.0, 900.0, -900.0}) {
		std::vector<int64_t> ring(w, -1);
		int64_t u = 0;
		bool valid = false;
		for (int frame = 0; frame < 3000; frame++) {
			const int64_t col = Column(frame * 33.0, speed, 768, 0.9, strip);
			const int64_t next = valid ? u + ShortestDelta(FloorMod(u, strip), col, strip) : col;
			const RingRange fill = RingFill(u, next, w, valid);
			CHECK(fill.count >= 0 && fill.count <= w);
			for (int64_t a = fill.first; a < fill.first + fill.count; a++) ring[static_cast<size_t>(FloorMod(a, w))] = FloorMod(a, strip);
			u = next;
			valid = true;
			bool whole = true;
			for (int64_t a = u; a < u + w; a++) whole = whole && ring[static_cast<size_t>(FloorMod(a, w))] == FloorMod(a, strip);
			CHECK(whole);
			CHECK_EQ(FloorMod(u, strip), col);
		}
	}
	// The delta takes the short way round the wrap.
	CHECK_EQ(ShortestDelta(499, 1, 500), int64_t(2));
	CHECK_EQ(ShortestDelta(1, 499, 500), int64_t(-2));
	CHECK_EQ(ShortestDelta(10, 12, 500), int64_t(2));
	CHECK_EQ(ShortestDelta(10, 10, 500), int64_t(0));
	CHECK_EQ(ShortestDelta(10, 10, 0), int64_t(0));
}

void TheStripRunsOnlyWhereItIsSeen()
{
	// The decision as the painter and the render loop take it: a strip that moves, the menu on top, the window up.
	CHECK(Advances(true, 30, true, false));
	CHECK(Advances(true, -30, true, false));
	CHECK(!Advances(false, 30, true, false));
	CHECK(!Advances(true, 0, true, false));
	CHECK(!Advances(true, 30, false, false));
	CHECK(!Advances(true, 30, true, true));
	CHECK(!Advances(false, 0, false, true));
}

void PicturesWithinTheLimits()
{
	CHECK(PictureFits(8192, 768));
	CHECK(PictureFits(16384, 1024));
	CHECK(PictureFits(1, 1));
	CHECK(!PictureFits(16385, 768));
	CHECK(!PictureFits(16384, 1025));
	CHECK(!PictureFits(8192, 4097));
	CHECK(!PictureFits(4097, 4097));
	CHECK(PictureFits(4096, 4096));
	CHECK(!PictureFits(0, 768));
	CHECK(!PictureFits(768, -1));
	CHECK(!PictureFits(kMaxPixels, kMaxPixels));
	// 16384 x 1024 is exactly the 16 Mpixel limit (64 MB decoded).
	CHECK_EQ(int64_t(16384) * 1024 * 4, int64_t(64) << 20);
}

void ThemeJsonSaysHowItScrolls()
{
	using mods_impl::ThemeParse;
	auto spec = ThemeParse("{\"scroll\": {\"speed\": 30}}");
	CHECK(spec.readable && spec.hasScroll);
	CHECK_EQ(spec.scrollSpeed, 30.0);
	CHECK_EQ(spec.warnings.size(), size_t(0));
	// The key with no speed: the original's default of the menus, with no complaint other than the log's.
	spec = ThemeParse("{\"scroll\": {}}");
	CHECK(spec.hasScroll);
	CHECK_EQ(spec.scrollSpeed, kDefaultSpeed);
	spec = ThemeParse("{\"scroll\": {\"speed\": -45.5}}");
	CHECK_EQ(spec.scrollSpeed, -45.5);
	spec = ThemeParse("{\"scroll\": {\"speed\": 0}}");
	CHECK(spec.hasScroll);
	CHECK_EQ(spec.scrollSpeed, 0.0);
	// Cut at the limit, either way, with a word.
	spec = ThemeParse("{\"scroll\": {\"speed\": 99999}}");
	CHECK_EQ(spec.scrollSpeed, kMaxSpeed);
	CHECK_EQ(spec.warnings.size(), size_t(1));
	spec = ThemeParse("{\"scroll\": {\"speed\": -99999}}");
	CHECK_EQ(spec.scrollSpeed, -kMaxSpeed);
	// 1e999 reads as infinity; text, a list, null, a flag: the default, with a word. Another key in it: a word.
	for (const char *bad : {"1e999", "-1e999", "\"fast\"", "[1]", "null", "true", "{}"}) {
		spec = ThemeParse(std::string("{\"scroll\": {\"speed\": ") + bad + "}}");
		CHECK(spec.hasScroll);
		CHECK_EQ(spec.scrollSpeed, kDefaultSpeed);
		CHECK_EQ(spec.warnings.size(), size_t(1));
	}
	spec = ThemeParse("{\"scroll\": {\"speed\": 30, \"image\": \"x.png\", \"axis\": \"y\"}}");
	CHECK_EQ(spec.scrollSpeed, 30.0);
	CHECK_EQ(spec.warnings.size(), size_t(2));
	// Not an object: no strip asked for, a word.
	for (const char *bad : {"30", "\"x\"", "[]", "null", "true"}) {
		spec = ThemeParse(std::string("{\"scroll\": ") + bad + "}");
		CHECK(!spec.hasScroll);
		CHECK_EQ(spec.warnings.size(), size_t(1));
	}
	// A theme without it is as it was, and the colours around it still read.
	spec = ThemeParse("{\"accent\": \"#d9b44a\"}");
	CHECK(!spec.hasScroll);
	CHECK_EQ(spec.warnings.size(), size_t(0));
	spec = ThemeParse("{\"scroll\": {\"speed\": 30}, \"accent\": \"#d9b44a\", \"colors\": {\"bg\": \"#180f07\"}}");
	CHECK(spec.hasScroll);
	CHECK(!spec.colors.empty());
	// The same file names as the validator's (sdk/tools/lib/themes.js).
	CHECK_EQ(std::string(mods_impl::kThemeScrolls[0]), std::string("scroll.jpg"));
	CHECK_EQ(std::string(mods_impl::kThemeScrolls[1]), std::string("scroll.png"));
}

}

int main()
{
	TheOriginalsNumbers();
	ItWrapsAtTheWidth();
	HostileNumbers();
	TheClockNeverRunsAway();
	TheRingFillsOnlyWhatCameIn();
	TheStripRunsOnlyWhereItIsSeen();
	PicturesWithinTheLimits();
	ThemeJsonSaysHowItScrolls();
	return test::Summary("scroll");
}
