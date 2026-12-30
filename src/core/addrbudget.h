// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>

// The game's 4 GB now, in bytes (sysinfo.h's AddressRoomNow): what is free, the largest run of it, what is committed.
struct AddressRoom {
	uint64_t free = 0, largest = 0, committed = 0;
};

// The mod's textures and pictures live in the game's 32-bit process, whose heaps grow by whole pieces: a `new` dies when no piece is left, and 13
// mods load 1.2 to 1.4 GB in ten seconds. The mod never takes the last of this.
const uint64_t kAddressKeepForGame = static_cast<uint64_t>(1024) << 20;

// What the mod may take of the game's addresses in one go: half of what is left over what the game keeps, so what it takes one after another
// (the land, then each array of pictures) cannot add up to more than that.
inline uint64_t AddressRoomFor(const AddressRoom &room)
{
	return (room.free > kAddressKeepForGame ? room.free - kAddressKeepForGame : 0) / 2;
}

// How many of `want` bytes it may take for something that works smaller: never above `want` (with room, `want` as it is) and never below `least`
// (what it needs to work at all, at most `want`).
inline uint64_t AddressBudget(uint64_t want, uint64_t least, const AddressRoom &room)
{
	const uint64_t fits = AddressRoomFor(room);
	if (least > want) least = want;
	return fits >= want ? want : fits > least ? fits : least;
}
