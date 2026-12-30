// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/replaymap.h"

#include <cstdint>
#include <cstring>

namespace {
const uint32_t kReplayMagic = 0x76787367, kReplayGameType = 4;
const size_t kGameTypeAt = 8, kNameLengthAt = 14, kNameAt = 18, kLongestName = 260;

uint32_t U32(const std::vector<char> &data, size_t at)
{
	uint32_t value = 0;
	memcpy(&value, data.data() + at, sizeof(value));
	return value;
}
}

std::string ReplayMapOf(const std::vector<char> &replay)
{
	if (replay.size() < kNameAt || U32(replay, 0) != kReplayMagic || U32(replay, kGameTypeAt) != kReplayGameType) return std::string();
	const uint32_t length = U32(replay, kNameLengthAt);
	if (length > kLongestName || length > replay.size() - kNameAt) return std::string();
	return std::string(replay.data() + kNameAt, length);
}
