// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/creditspack.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "game/helpabout.h"

namespace {

std::string Lower(std::string s)
{
	for (char &c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return s;
}

// "Spanish.txt" -> "spanish"; empty when it is not a .txt.
std::string Stem(const std::string &file)
{
	const std::string l = Lower(file);
	if (l.size() <= 4 || l.compare(l.size() - 4, 4, ".txt") != 0) return "";
	return l.substr(0, l.size() - 4);
}

}

int CreditsPackPick(const std::vector<std::string> &files, const std::string &language)
{
	int first = -1;
	int english = -1;
	for (size_t i = 0; i < files.size(); i++) {
		const std::string stem = Stem(files[i]);
		if (stem.empty()) continue;
		if (!language.empty() && stem == Lower(language)) return static_cast<int>(i);
		if (stem == "english") english = static_cast<int>(i);
		if (first < 0 || stem < Stem(files[first])) first = static_cast<int>(i);
	}
	return english >= 0 ? english : first;
}

std::string CreditsPackClean(const std::string &raw)
{
	// A NUL byte (and the marks of UTF-16) means the file is not UTF-8: cleaned it would be letters with holes.
	if (raw.find('\0') != std::string::npos) return "";
	if (raw.size() >= 2 && ((raw[0] == '\xFF' && raw[1] == '\xFE') || (raw[0] == '\xFE' && raw[1] == '\xFF'))) return "";
	return HelpAboutClean(raw, kCreditsPackMax, true);
}

bool CreditsPackWanted(const CreditsPackSource &p)
{
	return !p.text.empty() || p.civs;
}

void CreditsPackAppend(CreditsDoc &doc, const CreditsPackSource &p, const std::string &versionLine, const std::string &authorsRole)
{
	const std::string name = HelpAboutClean(p.name, kAboutMaxName, false);
	if (!CreditsPackWanted(p) || name.empty()) return;
	if (!doc.items.empty()) doc.items.push_back({kCreditsRule, {}});
	doc.index.push_back({name, doc.items.size()});
	doc.items.push_back({kCreditsHeading, {name}});
	const std::string version = HelpAboutClean(versionLine, kAboutMaxItem, false);
	if (!p.version.empty() && !version.empty()) doc.items.push_back({kCreditsSubtitle, {version}});
	if (!p.text.empty()) {
		// The index of the text itself is left out; its items go on as they are.
		CreditsDoc own = ParseCredits(p.text);
		for (CreditsItem &it : own.items) doc.items.push_back(std::move(it));
		return;
	}
	std::vector<std::string> authors;
	for (const std::string &a : p.authors) {
		const std::string clean = HelpAboutClean(a, kAboutMaxItem, false);
		if (!clean.empty() && authors.size() < kAboutMaxItems) authors.push_back(clean);
	}
	if (authors.empty()) return;
	doc.items.push_back({kCreditsRole, {authorsRole}});
	doc.items.push_back({kCreditsNames, authors});
}
