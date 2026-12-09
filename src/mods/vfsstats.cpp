// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/vfsstats.h"

#include <atomic>
#include <chrono>
#include <cstdio>

namespace vfsstats {
namespace {
typedef std::atomic<unsigned long long> Counter;
std::atomic<long long> g_lastOpenUs{0};
Counter g_opens, g_openUs, g_indexed, g_disk, g_hits, g_diskUs, g_overrides, g_overrideUs, g_patches, g_patchUs;

unsigned long long Positive(long long us) { return us > 0 ? static_cast<unsigned long long>(us) : 0; }
}

long long NowUs()
{
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void Open(long long us)
{
	g_opens++;
	g_openUs += Positive(us);
	g_lastOpenUs = NowUs();
}

long long IdleMs()
{
	const long long last = g_lastOpenUs.load();
	return last ? (NowUs() - last) / 1000 : 1000000000LL;
}

void LayerIndexed() { g_indexed++; }

void LayerDisk(bool hit, long long us)
{
	g_disk++;
	if (hit) g_hits++;
	g_diskUs += Positive(us);
}

void OverrideCheck(long long us)
{
	g_overrides++;
	g_overrideUs += Positive(us);
}

void Patch(long long us)
{
	g_patches++;
	g_patchUs += Positive(us);
}

Phase Take()
{
	Phase p;
	p.opens = g_opens.exchange(0);
	p.openUs = g_openUs.exchange(0);
	p.layerIndexed = g_indexed.exchange(0);
	p.layerDisk = g_disk.exchange(0);
	p.layerHits = g_hits.exchange(0);
	p.layerDiskUs = g_diskUs.exchange(0);
	p.overrideChecks = g_overrides.exchange(0);
	p.overrideUs = g_overrideUs.exchange(0);
	p.patches = g_patches.exchange(0);
	p.patchUs = g_patchUs.exchange(0);
	return p;
}

std::string Line(const char *what, const Phase &p, long long wallMs)
{
	char text[512];
	std::snprintf(text, sizeof(text),
		"%s took %lld ms: %llu opens in %llu ms; loose layers of the packs: %llu asked, %llu answered by the index, %llu went to the disk in %llu ms (%llu had the file); "
		"check for replaced files: %llu in %llu ms; patches: %llu files in %llu ms",
		what, wallMs, p.opens, p.openUs / 1000, p.layerIndexed + p.layerDisk, p.layerIndexed, p.layerDisk, p.layerDiskUs / 1000, p.layerHits, p.overrideChecks,
		p.overrideUs / 1000, p.patches, p.patchUs / 1000);
	return text;
}

}
