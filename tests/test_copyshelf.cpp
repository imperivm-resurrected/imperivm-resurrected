// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/copyshelf.h"
#include "core/squeeze.h"

namespace {
struct Copy {
	uint32_t tick;
};

void TestNewest()
{
	const std::vector<Copy> copies = {{100}, {200}, {300}};
	CHECK(copyshelf::Newest(copies, 99) == copyshelf::kNone);
	CHECK_EQ(copyshelf::Newest(copies, 100), size_t(0));
	CHECK_EQ(copyshelf::Newest(copies, 299), size_t(1));
	CHECK_EQ(copyshelf::Newest(copies, 9999), size_t(2));
}

void TestDue()
{
	CHECK(!copyshelf::Due(std::vector<Copy>{}, 59, 60));
	CHECK(copyshelf::Due(std::vector<Copy>{}, 60, 60));
	const std::vector<Copy> copies = {{100}, {200}};
	CHECK(!copyshelf::Due(copies, 159, 60));
	CHECK(copyshelf::Due(copies, 160, 60));
	CHECK(!copyshelf::Due(copies, 200, 60));
}

void TestInsert()
{
	std::vector<Copy> copies;
	for (uint32_t tick : {300u, 100u, 200u, 200u}) copyshelf::Insert(copies, Copy{tick}, 9);
	CHECK_EQ(copies.size(), size_t(3));
	CHECK(copies[0].tick == 100 && copies[1].tick == 200 && copies[2].tick == 300);
	for (uint32_t tick = 400; tick <= 2000; tick += 100) copyshelf::Insert(copies, Copy{tick}, 8);
	CHECK_EQ(copies.size(), size_t(8));
	CHECK(copies.front().tick == 100 && copies.back().tick == 2000);
}

void TestSqueeze()
{
	std::string data, back;
	for (int i = 0; i < 50000; i++) data += static_cast<char>(i * i >> 5);
	data += std::string(50000, 'x');
	const std::string squeezed = Squeeze(data);
	CHECK(!squeezed.empty() && squeezed.size() < data.size());
	CHECK(Unsqueeze(squeezed, back) && back == data);
	CHECK(!Unsqueeze(squeezed.substr(0, squeezed.size() / 2), back));
	CHECK(!Unsqueeze("", back));
	std::string huge = squeezed;
	huge[3] = '\x7f';
	CHECK(!Unsqueeze(huge, back));
}
}

int main()
{
	TestNewest();
	TestDue();
	TestInsert();
	TestSqueeze();
	return test::Summary("copyshelf");
}
