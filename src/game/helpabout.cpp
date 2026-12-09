// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/helpabout.h"

#include <cctype>
#include <cstring>
#include <string>
#include <vector>

#include "i18n/tr.h"

namespace {

// Length of the valid UTF-8 character at s[i], or 0.
size_t CharLength(const std::string &s, size_t i)
{
	const unsigned char c = static_cast<unsigned char>(s[i]);
	size_t n = 0;
	unsigned cp = 0;
	if (c < 0x80) return 1;
	if (c >= 0xC2 && c <= 0xDF) n = 2, cp = c & 0x1F;
	else if (c >= 0xE0 && c <= 0xEF) n = 3, cp = c & 0x0F;
	else if (c >= 0xF0 && c <= 0xF4) n = 4, cp = c & 0x07;
	else return 0;
	if (i + n > s.size()) return 0;
	for (size_t k = 1; k < n; k++) {
		const unsigned char t = static_cast<unsigned char>(s[i + k]);
		if ((t & 0xC0) != 0x80) return 0;
		cp = (cp << 6) | (t & 0x3F);
	}
	if ((n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
	return n;
}

std::string Join(const std::vector<std::string> &items)
{
	std::string out;
	size_t shown = 0, left = 0;
	for (const std::string &raw : items) {
		const std::string item = HelpAboutClean(raw, kAboutMaxItem, false);
		if (item.empty()) continue;
		if (left > 0 || shown >= kAboutMaxItems || out.size() + item.size() > kAboutMaxList) {
			left++;
			continue;
		}
		out += (shown ? ", " : "") + item;
		shown++;
	}
	if (left > 0) out += ", +" + std::to_string(left);
	return out;
}

bool IsWebAddress(const std::string &s)
{
	auto starts = [&](const char *p) {
		const size_t n = strlen(p);
		if (s.size() <= n) return false;
		for (size_t i = 0; i < n; i++) {
			if (tolower(static_cast<unsigned char>(s[i])) != p[i]) return false;
		}
		return true;
	};
	return (starts("http://") || starts("https://")) && s.find(' ') == std::string::npos;
}

}

std::string HelpAboutClean(const std::string &text, size_t max, bool paragraphs)
{
	std::string out;
	int newlines = 0;
	bool space = false;
	for (size_t i = 0; i < text.size();) {
		const size_t n = CharLength(text, i);
		if (n == 0) {
			i++;
			continue;
		}
		const unsigned char c = static_cast<unsigned char>(text[i]);
		const std::string ch = text.substr(i, n);
		i += n;
		// C1 controls (U+0080..U+009F) and the line and paragraph separators are not text either.
		const bool c1 = n == 2 && c == 0xC2 && static_cast<unsigned char>(ch[1]) < 0xA0;
		const bool sep = n == 3 && c == 0xE2 && static_cast<unsigned char>(ch[1]) == 0x80 && (static_cast<unsigned char>(ch[2]) == 0xA8 || static_cast<unsigned char>(ch[2]) == 0xA9);
		if (c == '\n' || sep) {
			if (paragraphs) newlines++;
			else space = true;
			continue;
		}
		// The marks that turn the text around (U+202A..202E, U+2066..2069) could make a line read as another one.
		const unsigned char b1 = n == 3 ? static_cast<unsigned char>(ch[1]) : 0, b2 = n == 3 ? static_cast<unsigned char>(ch[2]) : 0;
		if (n == 3 && c == 0xE2 && ((b1 == 0x80 && b2 >= 0xAA && b2 <= 0xAE) || (b1 == 0x81 && b2 >= 0xA6 && b2 <= 0xA9))) continue;
		if (c == '\r') continue;
		if (c == ' ' || c1 || c < 0x20 || c == 0x7F) {
			space = true;
			continue;
		}
		if (!out.empty()) {
			if (newlines > 0) out += newlines > 1 ? "\n\n" : "\n";
			else if (space) out += ' ';
		}
		newlines = 0;
		space = false;
		out += ch;
	}
	if (out.size() > max) {
		size_t cut = max > 3 ? max - 3 : 0;
		// Not in the middle of a character: back to the start of one.
		while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) cut--;
		out = out.substr(0, cut);
		while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
		out += "...";
	}
	return out;
}

std::vector<HelpEntry> HelpAboutEntries(const ModInfo &m, const std::vector<std::string> &civs)
{
	std::vector<HelpEntry> out;
	HelpEntry heading;
	heading.text = Tr("About");
	heading.large = heading.hcenter = true;
	out.push_back(heading);
	auto text = [&](const std::string &s) {
		if (s.empty()) return;
		HelpEntry e;
		e.text = s;
		out.push_back(e);
	};
	const std::string version = HelpAboutClean(m.version, kAboutMaxItem, false), license = HelpAboutClean(m.license, kAboutMaxField, false),
		category = HelpAboutClean(m.category, kAboutMaxItem, false), authors = Join(m.authors);
	text(HelpAboutClean(m.description, kAboutMaxDescription, true));
	if (!version.empty()) text(TrFmt("Version: %s", {version}));
	if (!authors.empty()) text((m.authors.size() == 1 ? Tr("Author: ") : Tr("Authors: ")) + authors);
	if (!license.empty()) text(TrFmt("License: %s", {license}));
	const std::string url = HelpAboutClean(m.sourceUrl, kAboutMaxField, false);
	if (IsWebAddress(url) && url.size() < kAboutMaxField) {
		HelpEntry e;
		e.text = TrFmt("Website: %s", {url});
		e.link = url;
		e.web = true;
		out.push_back(e);
	}
	else if (!url.empty()) {
		text(TrFmt("Website: %s", {url}));
	}
	if (!category.empty()) text(TrFmt("Category: %s", {category}));
	const std::string civNames = Join(civs);
	if (!civNames.empty()) text(TrFmt("Civilizations (%s): %s", {std::to_string(civs.size()), civNames}));
	std::vector<std::string> items;
	for (const ModTheme &t : m.themes) items.push_back(t.name.empty() ? t.id : t.name);
	if (const std::string v = Join(items); !v.empty()) text(TrFmt("Themes: %s", {v}));
	items.clear();
	for (const ModLayer &l : m.layers) items.push_back(l.name.empty() ? l.id : l.name);
	if (const std::string v = Join(items); !v.empty()) text(TrFmt("Rulesets: %s", {v}));
	items.clear();
	for (const ModDependency &d : m.requires) items.push_back(d.version.empty() ? d.id : d.id + " " + d.version);
	if (const std::string v = Join(items); !v.empty()) text(TrFmt("Needs: %s", {v}));
	if (const std::string v = Join(m.incompatible); !v.empty()) text(TrFmt("Does not go with: %s", {v}));
	if (out.size() == 1) text(Tr("This package gives no more details about itself."));
	return out;
}
