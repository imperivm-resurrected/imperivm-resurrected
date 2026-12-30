// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/civroom.h"

#include <algorithm>

namespace {
const int kComboRace[9] = {1, 4, 0, 3, 2, 7, 6, 5, 8};
const int kFirstModItem = 10;
const int kRandomRace = 8;
const int kRandomItem = 8;
}

std::vector<int> CivRoomOrder(const std::vector<RoomCiv> &civs, int items, bool gameAllowed)
{
	std::vector<int> order;
	if (civs.empty() || items < kFirstModItem + static_cast<int>(civs.size())) {
		for (int i = 0; i < items; i++) order.push_back(i);
		return order;
	}
	std::vector<bool> placed(civs.size(), false);
	for (int item = 0; item < 9; item++) {
		bool replaced = false;
		for (size_t i = 0; i < civs.size(); i++) {
			if (!civs[i].allowed || !civs[i].replacesBase || civs[i].base != kComboRace[item]) continue;
			order.push_back(kFirstModItem + static_cast<int>(i));
			placed[i] = true;
			replaced = true;
		}
		// Random (the last of the nine) is not a civilization of the game: it is there whatever the room allows.
		if (!replaced && (gameAllowed || kComboRace[item] == kRandomRace)) order.push_back(item);
	}
	for (size_t i = 0; i < civs.size(); i++) {
		if (!placed[i] && civs[i].allowed) order.push_back(kFirstModItem + static_cast<int>(i));
	}
	if (std::all_of(order.begin(), order.end(), [](int item) { return item == kRandomItem; })) return CivRoomOrder(civs, items);
	return order;
}

int CivRoomReplacement(const std::vector<RoomCiv> &civs, int item, int items)
{
	if (item < 0 || item >= 9) return -1;
	const std::vector<int> order = CivRoomOrder(civs, items);
	if (std::find(order.begin(), order.end(), item) != order.end()) return -1;
	for (size_t i = 0; i < civs.size(); i++) {
		if (civs[i].allowed && civs[i].replacesBase && civs[i].base == kComboRace[item]) return kFirstModItem + static_cast<int>(i);
	}
	return -1;
}

int CivRoomBaseOfItem(int item)
{
	return item >= 0 && item < 9 ? kComboRace[item] : -1;
}

int CivRoomItemOfBase(int race)
{
	for (int item = 0; item < 9; item++) {
		if (kComboRace[item] == race) return item;
	}
	return -1;
}

int CivRoomRandomItem(int civs, int group)
{
	return kFirstModItem + civs + group;
}

int CivRoomGroupOfRandomItem(int item, int civs, int groups)
{
	const int group = item - kFirstModItem - civs;
	return civs >= 0 && group >= 0 && group < groups ? group : -1;
}

int CivRoomItemGroup(const std::vector<RoomCiv> &civs, int item, int groups)
{
	if (item >= 0 && item < kRandomItem) return kCivGroupGame;
	if (item < kFirstModItem) return -1;
	const size_t pos = static_cast<size_t>(item - kFirstModItem);
	if (pos < civs.size()) return civs[pos].group;
	return CivRoomGroupOfRandomItem(item, static_cast<int>(civs.size()), groups);
}

std::vector<int> CivRoomGroupItems(const std::vector<RoomCiv> &civs, bool gameAllowed, int group)
{
	std::vector<int> out;
	for (const int item : CivRoomOrder(civs, kFirstModItem + static_cast<int>(civs.size()), gameAllowed)) {
		if (item != kRandomItem && CivRoomItemGroup(civs, item, 0) == group) out.push_back(item);
	}
	return out;
}

std::vector<int> CivRoomGroups(const std::vector<RoomCiv> &civs, bool gameAllowed)
{
	std::vector<int> out;
	for (const int item : CivRoomOrder(civs, kFirstModItem + static_cast<int>(civs.size()), gameAllowed)) {
		if (item == kRandomItem) continue;
		const int group = CivRoomItemGroup(civs, item, 0);
		if (group >= 0 && std::find(out.begin(), out.end(), group) == out.end()) out.push_back(group);
	}
	std::sort(out.begin(), out.end());
	return out;
}

std::vector<std::string> CivShortNames(const std::vector<std::string> &names)
{
	std::vector<std::string> out;
	std::string suffix;
	for (size_t i = 0; i < names.size(); i++) {
		const std::string &n = names[i];
		const size_t open = n.rfind(" (");
		const std::string s = open != std::string::npos && open > 0 && n.back() == ')' ? n.substr(open) : std::string();
		if (s.empty() || (i && s != suffix)) return names;
		suffix = s;
		out.push_back(n.substr(0, open));
	}
	for (size_t i = 0; i < out.size(); i++) {
		if (std::count(out.begin(), out.end(), out[i]) > 1) return names;
	}
	return out;
}

std::vector<int> CivRandomPoolIn(const std::vector<RandomCiv> &civs, bool ai, bool gameAllowed, int group)
{
	std::vector<int> pool;
	if (group == kCivGroupGame) {
		for (const std::vector<int> &g : CivRandomGroups(civs, ai, gameAllowed)) {
			if (g[0] < kFirstModItem) pool.push_back(g[0]);
		}
		return pool;
	}
	for (const RandomCiv &c : civs) {
		if (c.group == group && c.allowed && c.random && (!ai || c.ai)) pool.push_back(c.index);
	}
	return pool;
}

std::vector<std::vector<int>> CivRandomGroups(const std::vector<RandomCiv> &civs, bool ai, bool gameAllowed)
{
	const auto drawn = [ai](const RandomCiv &c) { return c.allowed && c.random && (!ai || c.ai); };
	std::vector<std::vector<int>> groups;
	for (int base = 0; base < 8; base++) {
		std::vector<int> share;
		for (const RandomCiv &c : civs) {
			if (drawn(c) && c.replacesBase && c.base == base) share.push_back(c.index);
		}
		if (!share.empty()) groups.push_back(share);
		else if (gameAllowed) groups.push_back({base});
	}
	for (const RandomCiv &c : civs) {
		if (drawn(c) && !c.replacesBase) groups.push_back({c.index});
	}
	return groups;
}

bool CivRaceAllowed(const std::vector<RandomCiv> &civs, bool gameAllowed, int race)
{
	if (race == kRandomRace) return true;
	if (race >= kRandomInGroupRace) {
		const int group = race - kRandomInGroupRace;
		if (group == kCivGroupGame) return gameAllowed;
		return std::any_of(civs.begin(), civs.end(), [group](const RandomCiv &c) { return c.group == group && c.allowed; });
	}
	if (race >= kFirstModItem) {
		for (const RandomCiv &c : civs) {
			if (c.index == race) return c.allowed;
		}
		return true;
	}
	if (gameAllowed) return true;
	return std::any_of(civs.begin(), civs.end(), [race](const RandomCiv &c) { return c.replacesBase && c.base == race && c.allowed; });
}

std::vector<int> CivSlotsToReset(const std::vector<int> &races, const std::vector<RandomCiv> &civs, bool gameAllowed)
{
	std::vector<int> out;
	for (size_t i = 0; i < races.size(); i++) {
		if (races[i] >= 0 && !CivRaceAllowed(civs, gameAllowed, races[i])) out.push_back(static_cast<int>(i));
	}
	return out;
}
