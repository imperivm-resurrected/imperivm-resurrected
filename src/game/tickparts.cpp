// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/tickparts.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>

#include "addr/net.h"
#include "core/log.h"
#include "game/matchtick.h"
#include "game/orderstats.h"
#include "game/pathsearch.h"

namespace {
// The most the ticks run at once, and how often what they took is logged.
const double kPartMs = 8;
// A tick this long is logged.
const double kLongMs = 20;
const DWORD kReportMs = 30000;

// CVXGameTimer: how far the turn is (+0x14) and when it ends (+0x1c), in ms of its own clock; the last tick run (+0x20).
const size_t kTurnNow = 0x14, kTurnEnd = 0x1c, kTick = 0x20;

unsigned &At(void *timer, size_t offset) { return *reinterpret_cast<unsigned *>(static_cast<char *>(timer) + offset); }

struct Times {
	DWORD since = 0;
	unsigned ticks = 0, left = 0, held = 0, slow = 0;
	double all = 0, worst = 0, worstTick = 0;
};
Times g_times;

double Ms()
{
	static LARGE_INTEGER hz = [] {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f;
	}();
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return t.QuadPart * 1000.0 / hz.QuadPart;
}

void Report()
{
	const DWORD now = GetTickCount();
	if (!g_times.since) g_times.since = now;
	if (now - g_times.since < kReportMs) return;
	LogD("game", "ticks: in %.0f s, %u took %.0f ms, %.1f ms at once at most; %u times the rest was left for the next update and %u the turn waited "
		"for them; the longest one took %.1f ms and %u over %.0f ms",
		(now - g_times.since) / 1000.0, g_times.ticks, g_times.all, g_times.worst, g_times.left, g_times.held, g_times.worstTick, g_times.slow, kPartMs);
	g_times = Times();
	g_times.since = now;
}
}

void RunTicksInParts(void(__fastcall *run)(void *timer, void *edx, unsigned target), void *timer, unsigned target)
{
	unsigned &tick = At(timer, kTick);
	const double start = Ms();
	double last = start;
	while (tick < target) {
		const unsigned searches = PathSearches();
		const double searchMs = PathSearchMs(), wholeMs = PathWholeMs();
		RunMatchTick(run, timer);
		const double now = Ms();
		g_times.ticks++;
		g_times.worstTick = std::max(g_times.worstTick, now - last);
		if (now - last > kPartMs) g_times.slow++;
		if (now - last > kLongMs) LogD("game", "ticks: %u took %.1f ms; %u paths in it, %.1f ms searching and %.1f ms in all", tick, now - last, PathSearches() - searches, PathSearchMs() - searchMs,
			PathWholeMs() - wholeMs);
		last = now;
		if (now - start < kPartMs || tick >= target) continue;
		// Once the turn is over its orders are taken, after all its ticks. Alone, the turn waits for them; with others it must not.
		unsigned &turn = At(timer, kTurnNow);
		const unsigned end = At(timer, kTurnEnd);
		if (turn >= end) {
			if (*reinterpret_cast<void *const *>(addr::kTransport)) continue;
			turn = end - 1;
			g_times.held++;
		}
		g_times.left++;
		break;
	}
	OrderStatsAt(tick);
	g_times.all += last - start;
	g_times.worst = std::max(g_times.worst, last - start);
	Report();
}
