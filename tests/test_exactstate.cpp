// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include "core/exactstate.h"

namespace {
ExactState Sample()
{
	ExactState s;
	s.tick = 1500000;
	s.played = 2074;
	for (uint32_t i = 0; i < 8; i++) s.hashes[i] = 0x1000 + i;
	s.squares = {{3253, {3363, 1156}}, {16383, {7}}};
	s.timers = {{2999, {0xffff00000001ull, 0x1200000002ull}}};
	s.queries = {{2512, {}}, {2514, {579, 26055}}};
	s.formations = {{36721, {0}}, {964, {1}}};
	s.sites = {{3, {}}, {7, {15913, 13561, 4990}}};
	s.targets = {{35777, {226}}};
	s.squads = {{49, {0xffff}}, {65, {579, 26055, 7}}};
	return s;
}

void TestPack()
{
	const ExactState s = Sample();
	const std::string packed = exactstate::Pack(s);
	ExactState back;
	CHECK(exactstate::Unpack(packed, back));
	CHECK(back.tick == s.tick && back.played == s.played);
	CHECK(std::memcmp(back.hashes, s.hashes, sizeof(s.hashes)) == 0);
	CHECK(back.squares == s.squares);
	CHECK(back.timers == s.timers);
	CHECK(back.queries == s.queries);
	CHECK(back.formations == s.formations);
	CHECK(back.sites == s.sites);
	CHECK(back.squads == s.squads);
	CHECK(back.targets == s.targets);
}

void TestDamaged()
{
	const std::string packed = exactstate::Pack(Sample());
	ExactState back;
	for (size_t n = 0; n < packed.size(); n++) CHECK(!exactstate::Unpack(packed.substr(0, n), back));
	CHECK(!exactstate::Unpack(packed + '\0', back));
	std::string other = packed;
	other[0] = 9;
	CHECK(!exactstate::Unpack(other, back));
	// A list that says it is longer than what is left.
	std::string longer = packed;
	const uint32_t huge = 0xffffffff;
	std::memcpy(&longer[4 * 11 + 8], &huge, 4);
	CHECK(!exactstate::Unpack(longer, back));
}

void TestTail()
{
	const std::string packed = exactstate::Pack(Sample()), file = "save" + exactstate::Tail(packed);
	uint32_t size = 0;
	for (size_t n = 0; n < 5; n++) CHECK_EQ(exactstate::Tail(std::string(n, 1)).size() % 4, static_cast<size_t>(0));
	CHECK(exactstate::TailSize(file.substr(file.size() - exactstate::kTailEnd), size));
	CHECK_EQ(size, static_cast<uint32_t>(packed.size()));
	CHECK(file.substr(file.size() - exactstate::kTailEnd - size, size) == packed);
	CHECK(!exactstate::TailSize("notatail", size));
	CHECK(!exactstate::TailSize("", size));
}

void TestOrder()
{
	const auto self = [](int v) { return v; };
	const std::vector<int> items = {5, 9, 1, 4};
	CHECK((exactstate::InOrder(items, std::vector<int>{4, 5, 1, 9}, self) == std::vector<int>{4, 5, 1, 9}));
	// 9 is new and 7 is gone.
	CHECK((exactstate::InOrder(items, std::vector<int>{4, 7, 5, 1}, self) == std::vector<int>{4, 5, 1, 9}));
	CHECK((exactstate::InOrder(items, std::vector<int>{}, self) == items));
	// Two with the same key keep their order.
	const std::vector<std::pair<int, int>> twins = {{1, 0}, {2, 1}, {1, 2}};
	const auto first = [](const std::pair<int, int> &p) { return p.first; };
	CHECK((exactstate::InOrder(twins, std::vector<int>{2, 1, 1}, first) == std::vector<std::pair<int, int>>{{2, 1}, {1, 0}, {1, 2}}));
}
}

int main()
{
	TestPack();
	TestDamaged();
	TestTail();
	TestOrder();
	return test::Summary("exactstate");
}
