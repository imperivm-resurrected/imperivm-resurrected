// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/layerindex.h"

#include <cstring>

namespace {
// Lowercase ASCII, "/" for "\", no slash in front: the form two names of one file share when nothing else is odd about them.
std::string Fold(const std::string &path)
{
	std::string key;
	key.reserve(path.size());
	for (const unsigned char c : path) {
		if (c == '\\') key += '/';
		else if (c >= 'A' && c <= 'Z') key += static_cast<char>(c + ('a' - 'A'));
		else key += static_cast<char>(c);
	}
	const size_t start = key.find_first_not_of('/');
	key.erase(0, start == std::string::npos ? key.size() : start);
	return key;
}

// CON, NUL, COM1... are devices for Windows in any folder, with or without an extension.
bool IsDevice(const std::string &part)
{
	const std::string stem = part.substr(0, part.find('.'));
	if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") return true;
	return stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0) && stem[3] >= '1' && stem[3] <= '9';
}

// Whether the folded name can only mean the one file it spells: Windows would have nothing else to do with it.
bool Plain(const std::string &key)
{
	if (key.empty()) return false;
	for (const unsigned char c : key) {
		if (c >= 0x80 || c < 0x20 || std::strchr("~:*?\"<>|", c)) return false;
	}
	size_t at = 0;
	for (;;) {
		const size_t end = key.find('/', at);
		const size_t last = end == std::string::npos ? key.size() : end;
		// An empty part ("a//b", a name ending in "/"), "." and "..", and any part ending in a dot or a space (Windows drops them).
		if (last == at || key[last - 1] == '.' || key[last - 1] == ' ' || IsDevice(key.substr(at, last - at))) return false;
		if (end == std::string::npos) return true;
		at = end + 1;
	}
}
}

LayerFileIndex::LayerFileIndex(const std::vector<std::string> &files)
{
	for (const std::string &file : files) {
		const std::string key = Fold(file);
		if (key.empty()) continue;
		keys_.insert(key);
		for (size_t slash = key.find('/'); slash != std::string::npos; slash = key.find('/', slash + 1)) keys_.insert(key.substr(0, slash));
	}
}

LayerHas LayerFileIndex::Has(const std::string &asked) const
{
	const std::string key = Fold(asked);
	if (!Plain(key)) return LayerHas::kUnknown;
	return keys_.count(key) ? LayerHas::kYes : LayerHas::kNo;
}
