// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/matchshelf.h"

#include <windows.h>

#include <chrono>

#include "core/copyshelf.h"
#include "core/log.h"
#include "core/squeeze.h"

namespace {
// How far a match is from its last copy at most, in ms of its clock: what a jump has to run. Longer where a copy could be noticed.
const uint32_t kEvery = 60000, kEverySlow = 180000;
const uint32_t kSlowMs = 32;
const size_t kMost = 45;
}

bool MatchShelf::Tick(uint32_t tick, bool now)
{
	if (!now && !copyshelf::Due(copies_, tick, lastMs_ > kSlowMs ? kEverySlow : kEvery)) return false;
	if (failedAt_ && tick - failedAt_ < kEvery) return false;
	const DWORD start = GetTickCount();
	try {
		MatchCopy copy;
		if (!MatchCopyTake(copy)) {
			failedAt_ = tick;
			return false;
		}
		lastMs_ = GetTickCount() - start;
		failedAt_ = 0;
		Copy kept = {copy.tick, copy.buckets, {}};
		kept.packed = std::async(std::launch::async, [copy = std::move(copy)] {
			try {
				return Squeeze(MatchCopyPack(copy));
			}
			catch (...) {
				return std::string();
			}
		}).share();
		copyshelf::Insert(copies_, std::move(kept), kMost);
	}
	catch (...) {
		LogW("game", "copy of the match: not enough memory for it");
		failedAt_ = tick;
		return false;
	}
	return true;
}

bool MatchShelf::Newest(uint32_t tick, uint32_t &at, uint32_t &buckets, bool &ready) const
{
	const size_t i = copyshelf::Newest(copies_, tick);
	if (i == copyshelf::kNone) return false;
	at = copies_[i].tick;
	buckets = copies_[i].buckets;
	ready = copies_[i].packed.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
	return true;
}

std::string MatchShelf::Packed(uint32_t at) const
{
	const size_t i = copyshelf::Newest(copies_, at);
	return i == copyshelf::kNone || copies_[i].tick != at ? std::string() : copies_[i].packed.get();
}

void MatchShelf::Add(uint32_t tick, uint32_t buckets, std::string packed)
{
	std::promise<std::string> done;
	done.set_value(std::move(packed));
	copyshelf::Insert(copies_, Copy{tick, buckets, done.get_future().share()}, kMost);
}

uint32_t MatchShelf::Boundary(uint32_t buckets) const
{
	for (const Copy &copy : copies_) {
		if (copy.buckets > buckets) return copy.buckets;
	}
	return 0;
}

void MatchShelf::Clear()
{
	copies_.clear();
	failedAt_ = lastMs_ = 0;
}

bool MatchShelfOpen(const std::string &packed, MatchCopy &copy)
{
	std::string data;
	return Unsqueeze(packed, data) && MatchCopyUnpack(data, copy);
}
