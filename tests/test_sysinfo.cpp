// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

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
}

}

int main()
{
	LargestFreeBlock();
	return test::Summary("sysinfo");
}
