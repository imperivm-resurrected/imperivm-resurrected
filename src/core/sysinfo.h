// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "core/addrbudget.h"

std::string DescribeWindows();

std::string DescribeCpu();

std::string DescribeMemory();
// What the game holds now and what is left: of the memory, of what Windows can give (with its page file) and of the game's 4 GB.
std::string DescribeMemoryNow();
// The game's 4 GB now: free, the largest run of it and what is committed (no allocation: it runs while the heap may be out). A heap grows by
// one piece, so the largest run says more than the sum of the free addresses.
AddressRoom AddressRoomNow();
// The largest run of free addresses, in MB.
unsigned LargestFreeBlockMb();

std::string DescribeLanguage();

std::vector<std::string> DescribeMonitors();

unsigned BuildStamp();

std::string BuildStampText(unsigned stamp);
