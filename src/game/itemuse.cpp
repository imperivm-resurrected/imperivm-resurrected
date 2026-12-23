// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/itemuse.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <set>

namespace {
const char *const kTypes[] = {"int", "bool", "item", "obj", "unit", "hero"};
// What does nothing on its own, and what looks at the item and its owner.
const char *const kHarmless[] = {"if", "else", "return", "true", "false", "owner", "this", "getthis", "getitemindex", "getusecount", "usecount",
	"isvalid", "isalive", "ashero", "asunit"};

template <size_t N> bool In(const char *const (&words)[N], const std::string &word)
{
	return std::find(std::begin(words), std::end(words), word) != std::end(words);
}

std::string WithoutComments(const std::string &text)
{
	std::string out;
	for (size_t i = 0; i < text.size();) {
		const bool line = text.compare(i, 2, "//") == 0, block = text.compare(i, 2, "/*") == 0;
		if (!line && !block) {
			out += text[i++];
			continue;
		}
		const size_t end = text.find(line ? "\n" : "*/", i + 2);
		if (end == std::string::npos) break;
		i = line ? end : end + 2;
		out += ' ';
	}
	return out;
}
}

bool ItemUseOnlyDiscards(const std::string &script)
{
	const std::string text = WithoutComments(script);
	const auto wordAt = [&](size_t i) { return i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) || text[i] == '_'); };
	std::set<std::string> variables;
	// The next word is a new variable's name; the last one was.
	bool declares = false, declared = false, discards = false;
	for (size_t i = 0; i < text.size();) {
		const char c = text[i];
		if (!wordAt(i)) {
			if (c == '"') return false;
			// The game's own way of writing < in its XML files.
			if (c == '\\' && wordAt(i + 1)) i++;
			if (c == ',') declares = declared;
			if (!std::isspace(static_cast<unsigned char>(c))) declared = false;
			i++;
			continue;
		}
		std::string word;
		for (; wordAt(i); i++) word += static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
		const bool naming = declares;
		declares = declared = false;
		if (std::isdigit(static_cast<unsigned char>(word[0]))) continue;
		if (word == "removeitem") {
			discards = true;
		}
		else if (naming) {
			variables.insert(word);
			declared = true;
		}
		else if (In(kTypes, word) && !variables.count(word)) {
			declares = true;
		}
		else if (!variables.count(word) && !In(kHarmless, word)) {
			return false;
		}
	}
	return discards;
}
