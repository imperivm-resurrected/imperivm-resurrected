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

void NeedCollectNames(const std::string &text, bool script, NeedFacts &out)
{
	const size_t n = text.size(), kLongest = 120, kRunaway = 1u << 16;
	for (size_t i = 0; i < n; i++) {
		if (text[i] != '"') continue;
		// The whole string is walked even when it is too long to be a name, so that its closing quote is not taken for an opening one.
		std::string s;
		size_t j = i + 1;
		for (; j < n && text[j] != '"' && j - i < kRunaway; j++) {
			if (script && (text[j] == '\n' || text[j] == '\r')) break;
			if (text[j] == '\\' && j + 1 < n && text[j + 1] != '\n' && text[j + 1] != '\r') j++;
			if (s.size() <= kLongest) s += static_cast<char>(tolower(static_cast<unsigned char>(text[j])));
		}
		if (j >= n || text[j] != '"') {
			i = j;
			continue;
		}
		i = j;
		const size_t first = s.find_first_not_of(' '), last = s.find_last_not_of(' ');
		if (first == std::string::npos || s.size() > kLongest) continue;
		s = s.substr(first, last - first + 1);
		if (s.find_first_not_of("0123456789.-") == std::string::npos) continue;
		out.names.insert(s);
		size_t k = j + 1;
		while (k < n && isspace(static_cast<unsigned char>(text[k]))) k++;
		if (s.size() >= 3 && k < n && text[k] == '+') out.prefixes.insert(s);
	}
}

std::string NeedClassId(const std::string &xml)
{
	const size_t open = xml.find("<class");
	if (open == std::string::npos) return "";
	const size_t end = xml.find('>', open);
	const std::string tag = xml.substr(open, end == std::string::npos ? std::string::npos : end - open);
	for (size_t at = tag.find("id"); at != std::string::npos; at = tag.find("id", at + 1)) {
		if (at == 0 || !isspace(static_cast<unsigned char>(tag[at - 1]))) continue;
		size_t p = at + 2;
		while (p < tag.size() && isspace(static_cast<unsigned char>(tag[p]))) p++;
		if (p >= tag.size() || tag[p] != '=') continue;
		p++;
		while (p < tag.size() && isspace(static_cast<unsigned char>(tag[p]))) p++;
		if (p >= tag.size() || tag[p] != '"') continue;
		const size_t close = tag.find('"', p + 1);
		if (close == std::string::npos) return "";
		std::string id = tag.substr(p + 1, close - p - 1);
		std::transform(id.begin(), id.end(), id.begin(), [](unsigned char ch) { return static_cast<char>(tolower(ch)); });
		return id;
	}
	return "";
}

namespace {
// Why the map needs this pack, or empty; named: the class, if it is one the map names.
std::string WhatTheMapNames(const NeedPack &p, const NeedFacts &facts, std::string &named)
{
	for (const std::string &c : p.classes) {
		if (!facts.names.count(c)) continue;
		named = c;
		return "the map names its class \"" + c + "\"";
	}
	for (const std::string &prefix : facts.prefixes) {
		const auto it = p.classes.lower_bound(prefix);
		if (it != p.classes.end() && it->compare(0, prefix.size(), prefix) == 0) return "a script builds class names from \"" + prefix + "\"";
	}
	return "";
}
}

namespace {
// What a kept pack requires is kept (and what that requires, until nothing changes).
void KeepRequired(const std::vector<NeedPack> &packs, std::vector<NeedVerdict> &out)
{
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
}
}

std::vector<NeedVerdict> NeedPlan(const std::vector<NeedPack> &packs, const std::vector<int> &played, const NeedFacts *facts)
{
	std::vector<NeedVerdict> out(packs.size());
	for (size_t i = 0; i < packs.size(); i++) {
		const NeedPack &p = packs[i];
		if (!p.keepWhy.empty()) out[i].why = p.keepWhy;
		else if (p.civs.empty()) out[i].why = "no civilizations";
		else if (const auto it = std::find_first_of(p.civs.begin(), p.civs.end(), played.begin(), played.end()); it != p.civs.end()) {
			out[i].why = "plays civilization " + std::to_string(*it);
		}
		else if (const std::string why = facts ? WhatTheMapNames(p, *facts, out[i].namedClass) : std::string(); !why.empty()) out[i].why = why;
		else out[i].load = false;
	}
	KeepRequired(packs, out);
	return out;
}

std::vector<NeedVerdict> NeedPlanChecked(std::vector<NeedPack> packs, const std::vector<int> &played, const NeedFacts &facts, const NeedFileIds &fileIds)
{
	for (;;) {
		std::vector<NeedVerdict> out = NeedPlan(packs, played, &facts);
		bool changed = false;
		for (size_t i = 0; i < packs.size(); i++) {
			const std::string name = out[i].namedClass;
			if (!out[i].load || name.empty()) continue;
			const std::vector<std::string> ids = fileIds(i, name);
			const bool declared = ids.empty() || std::any_of(ids.begin(), ids.end(), [&](const std::string &id) { return id.empty() || id == name; });
			if (declared) continue;
			packs[i].classes.erase(name);
			changed = true;
		}
		if (!changed) return out;
	}
}

std::vector<NeedVerdict> NeedPlanSaved(const std::vector<NeedPack> &packs, const std::vector<std::string> &left)
{
	std::vector<NeedVerdict> out(packs.size());
	for (size_t i = 0; i < packs.size(); i++) {
		const bool named = std::any_of(left.begin(), left.end(), [&](const std::string &f) { return Same(f, packs[i].folder); });
		out[i].load = !named || !packs[i].keepWhy.empty();
		out[i].why = !packs[i].keepWhy.empty() ? packs[i].keepWhy : named ? "the saved game left it out" : "the saved game read it";
	}
	KeepRequired(packs, out);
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
