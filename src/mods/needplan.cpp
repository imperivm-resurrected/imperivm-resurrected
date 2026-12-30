// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/needplan.h"

#include <algorithm>
#include <cctype>

namespace {
bool Same(const std::string &a, const std::string &b)
{
	return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return tolower(static_cast<unsigned char>(x)) == tolower(static_cast<unsigned char>(y)); });
}

bool EndsWith(const std::string &s, const char *suffix)
{
	const std::string x = suffix;
	return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}

// What LoadGameData lists and reads one by one: the classes. Their scripts are compiled when a class asks for them, so a class that is not read costs none; the
// items, the commands and the other scripts are not about a civilization and stay.
bool LoadedWithTheClasses(const std::string &path)
{
	return path.compare(0, 13, "data/classes/") == 0 && EndsWith(path, ".sc.xml");
}
}

std::vector<NeedVerdict> NeedPlan(const std::vector<NeedPack> &packs, const std::vector<int> &played)
{
	std::vector<NeedVerdict> out(packs.size());
	for (size_t i = 0; i < packs.size(); i++) {
		const NeedPack &p = packs[i];
		if (!p.keepWhy.empty()) out[i].why = p.keepWhy;
		else if (p.civs.empty()) out[i].why = "no civilizations";
		else if (const auto it = std::find_first_of(p.civs.begin(), p.civs.end(), played.begin(), played.end()); it != p.civs.end()) {
			out[i].why = "plays civilization " + std::to_string(*it);
		}
		else out[i].load = false;
	}
	// What a kept pack requires is kept (and what that requires, until nothing changes).
	for (bool changed = true; changed;) {
		changed = false;
		for (size_t i = 0; i < packs.size(); i++) {
			if (!out[i].load) continue;
			for (const std::string &need : packs[i].requires) {
				for (size_t j = 0; j < packs.size(); j++) {
					if (out[j].load || !Same(packs[j].folder, need)) continue;
					out[j].load = true;
					out[j].why = "required by " + packs[i].folder;
					changed = true;
				}
			}
		}
	}
	return out;
}

std::set<std::string> NeedHidden(const std::vector<const std::vector<std::string> *> &left, const std::vector<const std::vector<std::string> *> &kept,
	const std::function<bool(const std::string &)> &gameHas)
{
	std::set<std::string> others;
	for (const std::vector<std::string> *files : kept) others.insert(files->begin(), files->end());
	std::set<std::string> out;
	for (const std::vector<std::string> *files : left) {
		for (const std::string &p : *files) {
			if (LoadedWithTheClasses(p) && !others.count(p) && !gameHas(p)) out.insert(p);
		}
	}
	return out;
}

NeedChange NeedReloadFor(const NeedHeld &held, const std::set<std::string> &wanted)
{
	NeedChange out;
	if (held.state == NeedHeld::kNothing) return out;
	if (held.state == NeedHeld::kUnknown) {
		out.reload = true;
		return out;
	}
	for (const std::string &p : held.hidden) out.missing += wanted.count(p) ? 0u : 1u;
	for (const std::string &p : wanted) out.extra += held.hidden.count(p) ? 0u : 1u;
	out.reload = out.missing || out.extra;
	return out;
}

NeedHeld NeedHeldAfter(const std::set<std::string> &hidden, bool ok)
{
	NeedHeld out;
	out.state = ok ? NeedHeld::kSet : NeedHeld::kUnknown;
	if (ok) out.hidden = hidden;
	return out;
}

int NeedRandom::Range(int lo, int hi)
{
	if (hi <= lo) return lo;
	state = state * 0x19660du + 0x3c6ef35fu;
	return static_cast<int>((static_cast<uint64_t>(static_cast<uint32_t>(hi - lo) + 1u) * state) >> 32) + lo;
}
