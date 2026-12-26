// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// Copies of a match in the order of its clock (`tick`), to go back to the one before any moment.
namespace copyshelf {
const size_t kNone = static_cast<size_t>(-1);

// The newest copy at or before the tick.
template <class T>
size_t Newest(const std::vector<T> &copies, uint32_t tick)
{
	const auto after = std::upper_bound(copies.begin(), copies.end(), tick, [](uint32_t t, const T &c) { return t < c.tick; });
	return after == copies.begin() ? kNone : static_cast<size_t>(after - copies.begin()) - 1;
}

// Whether the match has gone `every` ms with no copy, from its start if there is none.
template <class T>
bool Due(const std::vector<T> &copies, uint32_t tick, uint32_t every)
{
	const size_t last = Newest(copies, tick);
	return tick - (last == kNone ? 0 : copies[last].tick) >= every;
}

// With more than `most`, the ones that leave the shortest gap go; the first and the last stay.
template <class T>
void Insert(std::vector<T> &copies, T copy, size_t most)
{
	const size_t before = Newest(copies, copy.tick);
	if (before != kNone && copies[before].tick == copy.tick) return;
	copies.insert(copies.begin() + (before == kNone ? 0 : before + 1), std::move(copy));
	while (copies.size() > most && copies.size() > 2) {
		size_t least = 1;
		for (size_t i = 1; i + 1 < copies.size(); i++) {
			if (copies[i + 1].tick - copies[i - 1].tick < copies[least + 1].tick - copies[least - 1].tick) least = i;
		}
		copies.erase(copies.begin() + least);
	}
}
}
