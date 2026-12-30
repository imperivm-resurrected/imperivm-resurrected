// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/turnelection.h"

#include <climits>
#include <cstdint>
#include <limits>
#include <string>

namespace {
using namespace turns;

unsigned ChooseCoordinator(unsigned mask, unsigned owner, const CostTable &costs)
{
	return Elect(mask, owner, costs).seat;
}

void History()
{
	LinkHistory history;
	CHECK_EQ(history.Cost(), 0);
	history.Add(-1, 0);
	CHECK_EQ(history.Cost(), 0);
	history.Add(30, -1);
	CHECK_EQ(history.Cost(), 30);
	history.Add(30, std::numeric_limits<float>::quiet_NaN());
	CHECK_EQ(history.Cost(), 30);
	history.Add(30, 0.9f);
	CHECK_EQ(history.Cost(), 47);
	for (int i = 0; i < 10; ++i) history.Add(40, 1);
	CHECK_EQ(history.Cost(), 40);
	for (int i = 0; i < 10; ++i) history.Add(i % 2 ? 60 : 20, 1);
	CHECK_EQ(history.Cost(), 80);
	for (int i = 0; i < 10; ++i) history.Add(10 + i, 1);
	CHECK_EQ(history.Cost(), 16);
	for (int i = 0; i < 10; ++i) history.Add(-1, -1);
	CHECK_EQ(history.Cost(), 0);
	history.Add(0, 1);
	CHECK_EQ(history.Cost(), 1);
	history.Add(INT_MAX, 0);
	CHECK_EQ(history.Cost(), UINT16_MAX);
}

void SetLink(CostTable &table, unsigned a, unsigned b, uint16_t cost)
{
	table[a][b] = table[b][a] = cost;
}

CostTable Network(unsigned slow = kSeats)
{
	CostTable table{};
	for (unsigned i = 0; i < kSeats; ++i) {
		for (unsigned j = 0; j < i; ++j) SetLink(table, i, j, i == slow || j == slow ? 500 : 30);
	}
	return table;
}

void Selection()
{
	CHECK_EQ(std::string(Elect(3, 0, {}).reason), "fewer than three players");
	CHECK_EQ(std::string(Elect(15, 0, {}).reason), "missing link data");
	CHECK_EQ(std::string(Elect(15, 0, Network(0)).reason), "better connections");
	CHECK_EQ(std::string(Elect(15, 0, Network()).reason), "owner has best or equal score");
	CHECK_EQ(ChooseCoordinator(0, 0, {}), kSeats);
	CHECK_EQ(ChooseCoordinator(15, 5, {}), kSeats);
	CHECK_EQ(ChooseCoordinator(255, UINT_MAX, {}), kSeats);
	CHECK_EQ(ChooseCoordinator(257, 0, {}), kSeats);
	CHECK_EQ(ChooseCoordinator(1, 0, {}), 0u);
	CHECK_EQ(ChooseCoordinator(0x81, 7, Network(7)), 7u);
	CHECK_EQ(ChooseCoordinator(15, 2, {}), 2u);
	CHECK_EQ(ChooseCoordinator(15, 2, Network()), 2u);
	CHECK_EQ(ChooseCoordinator(15, 0, Network(0)), 1u);
	CHECK_EQ(ChooseCoordinator(15, 0, Network(3)), 0u);
	CHECK_EQ(ChooseCoordinator(15, 2, Network(3)), 2u);
	CHECK_EQ(ChooseCoordinator(0x94, 7, Network(7)), 2u);
	CHECK_EQ(ChooseCoordinator(0x94, 7, Network(0)), 7u);
	CHECK_EQ(ChooseCoordinator(255, 7, Network(7)), 0u);
	CHECK_EQ(ChooseCoordinator(255, 7, Network(0)), 7u);
	auto table = Network();
	SetLink(table, 0, 3, 39);
	CHECK_EQ(std::string(Elect(15, 0, table).reason), "improvement below threshold");
	CHECK_EQ(ChooseCoordinator(15, 0, table), 0u);
	SetLink(table, 0, 3, 40);
	CHECK_EQ(ChooseCoordinator(15, 0, table), 1u);
	// The slow fourth player has the same 500 ms path to every candidate.
	table = Network(3);
	SetLink(table, 0, 1, 90);
	SetLink(table, 0, 2, 60);
	CHECK_EQ(ChooseCoordinator(15, 0, table), 2u);
	// The sum alone favours 0 (151 vs 170), but its worst link costs 100 vs 60.
	SetLink(table, 0, 1, 50);
	SetLink(table, 0, 2, 1);
	SetLink(table, 0, 3, 100);
	SetLink(table, 1, 2, 60);
	SetLink(table, 1, 3, 60);
	CHECK_EQ(ChooseCoordinator(15, 0, table), 1u);
}

void Incomplete()
{
	auto table = Network(0);
	for (unsigned i = 0; i < kSeats; ++i) table[i][i] = i == 1 ? UINT16_MAX : 1;
	CHECK_EQ(ChooseCoordinator(15, 0, table), 1u);
	table[1].fill(0);
	CHECK_EQ(ChooseCoordinator(15, 0, table), 1u);
	table[0][1] = 0;
	CHECK_EQ(ChooseCoordinator(15, 0, table), 0u);
	table = Network(0);
	SetLink(table, 1, 2, 0);
	CHECK_EQ(ChooseCoordinator(15, 0, table), 0u);
	table = Network();
	table[0][3] = 500;
	CHECK_EQ(ChooseCoordinator(15, 0, table), 1u);
	CHECK_EQ(ChooseCoordinator(15, 3, table), 1u);
	for (auto &row : table) row.fill(UINT16_MAX);
	CHECK_EQ(ChooseCoordinator(255, 4, table), 4u);
	for (unsigned i = 0; i < kSeats; ++i) SetLink(table, i, 6, 10000);
	CHECK_EQ(ChooseCoordinator(255, 4, table), 6u);
}
}

int main()
{
	History();
	Selection();
	Incomplete();
	return test::Summary("turnelection");
}
