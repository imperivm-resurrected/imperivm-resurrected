// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// What the game's saves leave out and its simulation depends on: a match loaded from a save goes its own way without it. Lists are of numbers
// the save keeps: objects by handle, timers by the handle of their owner and their own number.
struct ExactState {
	template <class T> using Lists = std::vector<std::pair<uint32_t, std::vector<T>>>;
	uint32_t tick = 0;
	// The orders of the match already carried out.
	uint32_t played = 0;
	uint32_t hashes[8] = {};
	// The objects of each square of the map, in the order the game goes over them.
	Lists<uint16_t> squares;
	// The timers due at each tick of the ring, in the order they run.
	Lists<uint64_t> timers;
	// What each query of the scripts answered the last time it looked.
	Lists<uint16_t> queries;
	// Of each formation, by its hero, whether its path goes on.
	Lists<uint32_t> formations;
	// The places for the catapults of a siege, by settlement, three numbers each: x, y and the building. The game works them out once, with
	// what stood in the way at that moment.
	Lists<uint32_t> sites;
	// Of each squad of the AIs, by its number: the last who attacked it and the friends it has around.
	Lists<uint16_t> squads;
	// Of each building with a target chosen by its player, who it is.
	Lists<uint16_t> targets;
};

namespace exactstate {
constexpr uint32_t kFormat = 1;
constexpr uint32_t kMostLists = 1u << 20;

template <class T> void Put(std::string &out, const T &v) { out.append(reinterpret_cast<const char *>(&v), sizeof(v)); }

template <class T> bool Get(const std::string &in, size_t &at, T &v)
{
	if (in.size() - at < sizeof(v)) return false;
	std::memcpy(&v, in.data() + at, sizeof(v));
	at += sizeof(v);
	return true;
}

template <class T> void PutLists(std::string &out, const ExactState::Lists<T> &lists)
{
	Put(out, static_cast<uint32_t>(lists.size()));
	for (const auto &l : lists) {
		Put(out, l.first);
		Put(out, static_cast<uint32_t>(l.second.size()));
		if (!l.second.empty()) out.append(reinterpret_cast<const char *>(l.second.data()), l.second.size() * sizeof(T));
	}
}

template <class T> bool GetLists(const std::string &in, size_t &at, ExactState::Lists<T> &lists)
{
	uint32_t count = 0;
	if (!Get(in, at, count) || count > kMostLists) return false;
	for (uint32_t i = 0; i < count; i++) {
		uint32_t key = 0, n = 0;
		if (!Get(in, at, key) || !Get(in, at, n) || n > (in.size() - at) / sizeof(T)) return false;
		std::vector<T> items(n);
		if (n) std::memcpy(items.data(), in.data() + at, n * sizeof(T));
		at += n * sizeof(T);
		lists.emplace_back(key, std::move(items));
	}
	return true;
}

inline std::string Pack(const ExactState &s)
{
	std::string out;
	Put(out, kFormat);
	Put(out, s.tick);
	Put(out, s.played);
	Put(out, s.hashes);
	PutLists(out, s.squares);
	PutLists(out, s.timers);
	PutLists(out, s.queries);
	PutLists(out, s.formations);
	PutLists(out, s.sites);
	PutLists(out, s.squads);
	PutLists(out, s.targets);
	return out;
}

inline bool Unpack(const std::string &in, ExactState &s)
{
	s = ExactState();
	size_t at = 0;
	uint32_t format = 0;
	return Get(in, at, format) && format == kFormat && Get(in, at, s.tick) && Get(in, at, s.played) && Get(in, at, s.hashes) &&
		GetLists(in, at, s.squares) && GetLists(in, at, s.timers) && GetLists(in, at, s.queries) && GetLists(in, at, s.formations) &&
		GetLists(in, at, s.sites) && GetLists(in, at, s.squads) && GetLists(in, at, s.targets) && at == in.size();
}

// At the end of a file: the state, its size and a mark.
constexpr uint32_t kTailMark = 0x54435845;
constexpr size_t kTailEnd = 8;
constexpr uint32_t kMostTail = 16u << 20;

inline std::string Tail(const std::string &packed)
{
	// In whole words, as the stream of a save takes it: what is left over goes in front.
	std::string out((4 - packed.size() % 4) % 4, 0);
	out += packed;
	Put(out, static_cast<uint32_t>(packed.size()));
	Put(out, kTailMark);
	return out;
}

// The size of the state from the last kTailEnd bytes of the file.
inline bool TailSize(const std::string &end, uint32_t &size)
{
	size_t at = 0;
	uint32_t mark = 0;
	return Get(end, at, size) && Get(end, at, mark) && at == end.size() && mark == kTailMark && size && size <= kMostTail;
}

// The items in the order of `keys`. Those that have no key there go last, as they were; a key without its item is passed over.
template <class T, class K, class KeyOf> std::vector<T> InOrder(const std::vector<T> &items, const std::vector<K> &keys, KeyOf keyOf)
{
	std::vector<T> out;
	out.reserve(items.size());
	std::vector<char> used(items.size(), 0);
	for (const K &key : keys) {
		for (size_t i = 0; i < items.size(); i++) {
			if (used[i] || !(keyOf(items[i]) == key)) continue;
			used[i] = 1;
			out.push_back(items[i]);
			break;
		}
	}
	for (size_t i = 0; i < items.size(); i++) {
		if (!used[i]) out.push_back(items[i]);
	}
	return out;
}
}
