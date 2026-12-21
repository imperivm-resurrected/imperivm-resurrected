// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <map>
#include <random>

#include "core/cellbits.h"
#include "core/flattable.h"

namespace {
struct Good {
	uint32_t operator()(uint32_t k) const { return MixBits(k); }
};
// Every key in one of four places: long runs, also across the end of the table.
struct Bad {
	uint32_t operator()(uint32_t k) const { return 0u - (k & 3); }
};

template <class Hash> void Compare(unsigned seed, unsigned keys, int steps)
{
	std::mt19937 rnd(seed);
	FlatTable<uint32_t, int, Hash> table;
	std::map<uint32_t, int> model;
	bool same = true;
	for (int i = 0; i < steps && same; i++) {
		const uint32_t key = rnd() % keys * 16;
		switch (rnd() % 4) {
		case 0:
		case 1: table.Insert(key) = i; model[key] = i; break;
		case 2: same = table.Erase(key) == (model.erase(key) != 0); break;
		default: {
			const int *v = table.Find(key);
			const auto it = model.find(key);
			same = it == model.end() ? !v : v && *v == it->second;
		}
		}
		same = same && table.Size() == model.size();
		if (i % 997 == 0) {
			table.Filter([](uint32_t k, int) { return k % 48 != 0; });
			for (auto it = model.begin(); it != model.end();) it = it->first % 48 != 0 ? std::next(it) : model.erase(it);
		}
	}
	for (const auto &m : model) {
		const int *v = table.Find(m.first);
		same = same && v && *v == m.second;
	}
	CHECK(same);
	table.Clear();
	CHECK_EQ(table.Size(), size_t(0));
	CHECK(!table.Find(16));
}
}

int main()
{
	FlatTable<uint32_t, int, Good> empty;
	CHECK(!empty.Find(1));
	CHECK(!empty.Erase(1));
	CHECK_EQ(empty.Insert(1), 0);
	for (unsigned seed = 1; seed <= 4; seed++) {
		Compare<Good>(seed, 3000, 60000);
		Compare<Bad>(seed, 60, 20000);
	}

	std::mt19937 rnd(7);
	CellBits bits;
	bits.Reset(1000);
	CHECK_EQ(bits.Cells(), size_t(1000));
	CHECK_EQ(bits.Next(0, 1000), size_t(1000));
	std::vector<bool> model(1000);
	bool same = true;
	for (int i = 0; i < 20000; i++) {
		const size_t at = rnd() % 1000;
		const bool on = rnd() % 8 == 0;
		if (on) bits.Set(at);
		else bits.Clear(at);
		model[at] = on;
		const size_t from = rnd() % 1001, end = rnd() % 1001;
		size_t want = from;
		while (want < end && !model[want]) want++;
		same = same && bits.Next(from, end) == (from < end ? want : end) && bits.Get(at) == on;
	}
	CHECK(same);
	return test::Summary("flattable");
}
