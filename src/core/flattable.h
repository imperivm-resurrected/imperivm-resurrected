// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// A hash table in one block of memory (open addressing, linear probing, no tombstones), for tables the simulation asks thousands of
// times a second. Pointers to its values hold until the next Insert or Erase.
template <class K, class V, class Hash> class FlatTable {
public:
	size_t Size() const { return size_; }

	V *Find(const K &key)
	{
		if (!size_) return nullptr;
		for (size_t i = Home(key);; i = Next(i)) {
			if (!slots_[i].used) return nullptr;
			if (slots_[i].key == key) return &slots_[i].value;
		}
	}

	// The value of the key, a new one when it was not there.
	V &Insert(const K &key)
	{
		if ((size_ + 1) * 2 > slots_.size()) Grow();
		for (size_t i = Home(key);; i = Next(i)) {
			Slot &s = slots_[i];
			if (s.used && !(s.key == key)) continue;
			if (!s.used) {
				s.used = true;
				s.key = key;
				s.value = V();
				size_++;
			}
			return s.value;
		}
	}

	bool Erase(const K &key)
	{
		if (!size_) return false;
		size_t hole = Home(key);
		while (slots_[hole].used && !(slots_[hole].key == key)) hole = Next(hole);
		if (!slots_[hole].used) return false;
		// Each later key of the run goes back to the hole unless its own place is after it.
		for (size_t i = Next(hole); slots_[i].used; i = Next(i)) {
			const size_t home = Home(slots_[i].key), mask = slots_.size() - 1;
			if (((i - home) & mask) < ((i - hole) & mask)) continue;
			slots_[hole] = slots_[i];
			hole = i;
		}
		slots_[hole].used = false;
		size_--;
		return true;
	}

	void Clear()
	{
		for (Slot &s : slots_) s.used = false;
		size_ = 0;
	}

	// Keeps only the entries `keep(key, value)` says.
	template <class Keep> void Filter(Keep keep)
	{
		std::vector<Slot> old;
		old.swap(slots_);
		slots_.resize(old.size());
		size_ = 0;
		for (const Slot &s : old)
			if (s.used && keep(s.key, s.value)) Insert(s.key) = s.value;
	}

private:
	struct Slot {
		K key{};
		V value{};
		bool used = false;
	};

	size_t Home(const K &key) const { return Hash()(key) & (slots_.size() - 1); }
	size_t Next(size_t i) const { return (i + 1) & (slots_.size() - 1); }

	void Grow()
	{
		std::vector<Slot> old;
		old.swap(slots_);
		slots_.resize(old.empty() ? 64 : old.size() * 2);
		size_ = 0;
		for (const Slot &s : old)
			if (s.used) Insert(s.key) = s.value;
	}

	std::vector<Slot> slots_;
	size_t size_ = 0;
};

inline uint32_t MixBits(uint32_t x)
{
	x ^= x >> 16;
	x *= 0x85ebca6b;
	x ^= x >> 13;
	x *= 0xc2b2ae35;
	return x ^ x >> 16;
}
