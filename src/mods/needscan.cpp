// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/needscan.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace {
const uint32_t kOneFile = 16u << 20;
const uint64_t kAllFiles = 96ull << 20;

bool EndsWith(const std::string &s, const char *suffix)
{
	const std::string x = suffix;
	return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}

std::string Lowered(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return c == '\\' ? '/' : static_cast<char>(tolower(c)); });
	return s;
}

// The translations and the conversations are text for the player: no class is placed or created from them.
bool IsText(const std::string &lower, bool &script)
{
	script = EndsWith(lower, ".vs");
	if (!script && !EndsWith(lower, ".xml")) return false;
	return lower.compare(0, 6, "local/") != 0 && lower.compare(0, 14, "conversations/") != 0 && lower.find("/conversations/") == std::string::npos;
}

// The territories of a conquest: the `interface` of each is the civilization the player takes when they choose it (0 to 7 the game's, 10 and up a mod's, -1 none).
void CollectCivs(const std::string &xml, std::vector<int> &out)
{
	for (size_t at = xml.find("interface"); at != std::string::npos; at = xml.find("interface", at + 1)) {
		size_t p = at + 9;
		while (p < xml.size() && isspace(static_cast<unsigned char>(xml[p]))) p++;
		if (p >= xml.size() || xml[p] != '=') continue;
		p++;
		while (p < xml.size() && isspace(static_cast<unsigned char>(xml[p]))) p++;
		if (p >= xml.size() || xml[p] != '"') continue;
		const int value = atoi(xml.c_str() + p + 1);
		if (value >= 10 && std::find(out.begin(), out.end(), value) == out.end()) out.push_back(value);
	}
}
}

bool NeedScanMap(const HpfsFile &map, NeedMapFacts &out)
{
	out = NeedMapFacts();
	uint64_t total = 0;
	std::vector<unsigned char> bytes;
	for (const HpfsEntry &e : map.Entries()) {
		bool script = false;
		const std::string path = Lowered(e.path);
		if (e.directory || !IsText(path, script)) continue;
		total += e.size;
		if (e.size > kOneFile || total > kAllFiles || !map.Read(e, bytes, kOneFile)) return false;
		const std::string text(bytes.begin(), bytes.end());
		NeedCollectNames(text, script, out.facts);
		if (path == "territories.xml" || EndsWith(path, "/territories.xml")) CollectCivs(text, out.civs);
		out.files++;
	}
	return true;
}
