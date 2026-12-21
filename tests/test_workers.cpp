// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <vector>

#include "core/workers.h"

namespace {
// Each part once, and all of them done when it comes back.
void EachOnce()
{
	Workers workers(3);
	int wrong = 0;
	for (int round = 0; round < 20000; round++) {
		const int parts = round % 23;
		int done[23] = {};
		workers.Run(parts, [&](int i) { done[i]++; });
		for (int i = 0; i < 23; i++) wrong += done[i] != (i < parts ? 1 : 0);
	}
	CHECK_EQ(wrong, 0);
}

void Alone()
{
	Workers none(0);
	int sum = 0;
	none.Run(5, [&](int i) { sum += i; });
	CHECK_EQ(sum, 10);
	// Never asked: no thread made, and nothing to wait for.
	Workers unused(3);
}

void Cost()
{
	Workers workers(3);
	std::atomic<int> sum{0};
	const auto start = std::chrono::steady_clock::now();
	for (int i = 0; i < 5000; i++) workers.Run(8, [&](int k) { sum += k; });
	const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / 5000;
	printf("workers: %.1f us for eight empty parts\n", us);
	CHECK_EQ(sum.load(), 5000 * 28);
}
}

int main()
{
	EachOnce();
	Alone();
	Cost();
	return test::Summary("workers");
}
