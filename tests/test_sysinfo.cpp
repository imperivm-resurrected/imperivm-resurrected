// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/addrbudget.h"
#include "core/sysinfo.h"

namespace {

void LargestFreeBlock()
{
	const unsigned before = LargestFreeBlockMb();
	CHECK(before > 0);
	// Taking 64 MB out of the largest hole cannot leave a larger one.
	void *taken = VirtualAlloc(nullptr, 64u << 20, MEM_RESERVE, PAGE_NOACCESS);
	CHECK(taken != nullptr);
	CHECK(LargestFreeBlockMb() <= before);
	VirtualFree(taken, 0, MEM_RELEASE);
	CHECK(DescribeMemoryNow().find("largest block") != std::string::npos);
	// The game holds what it has committed, counted from its addresses (Wine's PrivateUsage is 0).
	const AddressRoom room = AddressRoomNow();
	CHECK(room.committed > 0);
	CHECK(room.free > 0 && room.largest <= room.free);
	CHECK(DescribeMemoryNow().find("the game holds") != std::string::npos);
}

void Budget()
{
	const uint64_t mb = 1u << 20, want = 512 * mb, least = 32 * mb;
	AddressRoom room;
	// A fresh process: everything wanted.
	room.free = 3453 * mb;
	CHECK(AddressBudget(want, least, room) == want);
	// What the game keeps (1024 MB) is never counted, and the mod takes half of the rest: 2101 -> 538 MB.
	room.free = 2101 * mb;
	CHECK(AddressBudget(want, least, room) == want);
	room.free = 1840 * mb;
	CHECK(AddressBudget(want, least, room) == 408 * mb);
	room.free = 1200 * mb;
	CHECK(AddressBudget(want, least, room) == 88 * mb);
	// Without room the least, never 0 and never more than wanted.
	room.free = 1024 * mb;
	CHECK(AddressBudget(want, least, room) == least);
	room.free = 100 * mb;
	CHECK(AddressBudget(want, least, room) == least);
	room.free = 0;
	CHECK(AddressBudget(want, 0, room) == 0);
	CHECK(AddressBudget(16 * mb, least, room) == 16 * mb);
	// Two takes of 128 MB one after another stop where the game's keep would be touched: free 1400 leaves 188 MB for the mod.
	room.free = 1400 * mb;
	CHECK(AddressRoomFor(room) == 188 * mb);
	room.free -= 128 * mb;
	CHECK(AddressRoomFor(room) == 124 * mb);
	room.free -= 128 * mb;
	CHECK(AddressRoomFor(room) < 128 * mb);
}

}

int main()
{
	LargestFreeBlock();
	Budget();
	return test::Summary("sysinfo");
}
