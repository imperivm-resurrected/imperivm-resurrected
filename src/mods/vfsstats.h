// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>

// Where the time of a load goes in the VFS, in one line per phase (the boot, each match load): VfsLogPhase in vfs.cpp takes the counters and logs the line.
// The counters are written by the threads that open files and read by whoever logs the line.
namespace vfsstats {

struct Phase {
	unsigned long long opens = 0, openUs = 0;
	// The loose layers of the packs: asked = indexed + disk. indexed were answered "not here" by the index, disk went to the file system (hits found the file).
	unsigned long long layerIndexed = 0, layerDisk = 0, layerHits = 0, layerDiskUs = 0;
	// The check for a file replaced by imperivm-resurrected\ (one per open).
	unsigned long long overrideChecks = 0, overrideUs = 0;
	// The patches of a file applied (read the game's file, apply, write the copy).
	unsigned long long patches = 0, patchUs = 0;
};

long long NowUs();

void Open(long long us);
// Milliseconds since the last open finished (a very large number if none has).
long long IdleMs();
void LayerIndexed();
void LayerDisk(bool hit, long long us);
void OverrideCheck(long long us);
void Patch(long long us);

// The counters since the last Take, which start again from zero.
Phase Take();

// "boot: 9823 opens in 12266 ms; ..." : what says where the phase (wallMs long) went.
std::string Line(const char *what, const Phase &p, long long wallMs);

}
