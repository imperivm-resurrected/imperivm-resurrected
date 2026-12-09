// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/themes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "core/json.h"
#include "core/palette.h"
#include "core/pathsafe.h"
#include "core/scroll.h"
#include "mods/modrules.h"
#include "mods/rulesets.h"

namespace mods_impl {

namespace {
bool Inside(const std::string &path, const std::string &parent)
{
	return path.size() > parent.size() && path.compare(0, parent.size(), parent) == 0 && path[parent.size()] == '/';
}

std::string Normal(std::string path)
{
	path = NormPath(path);
	while (!path.empty() && path.back() == '/') path.pop_back();
	return path;
}

bool IsToken(const std::string &name)
{
	static const char *const kNames[] = {
#define IMPERIVM_THEME_NAME(n, r, g, b) #n,
		IMPERIVM_PALETTE(IMPERIVM_THEME_NAME)
#undef IMPERIVM_THEME_NAME
	};
	for (const char *n : kNames) {
		if (name == n) return true;
	}
	return false;
}

uint32_t Scale(uint32_t rgb, int percent)
{
	auto channel = [&](int shift) { return ((rgb >> shift) & 0xff) * percent / 100; };
	return channel(16) << 16 | channel(8) << 8 | channel(0);
}

uint32_t TowardWhite(uint32_t rgb, int percent)
{
	auto channel = [&](int shift) {
		const int c = static_cast<int>((rgb >> shift) & 0xff);
		return static_cast<uint32_t>(c + (255 - c) * percent / 100);
	};
	return channel(16) << 16 | channel(8) << 8 | channel(0);
}

void Set(std::vector<std::pair<std::string, uint32_t>> &list, const std::string &name, uint32_t rgb)
{
	for (auto &kv : list) {
		if (kv.first == name) {
			kv.second = rgb;
			return;
		}
	}
	list.push_back({name, rgb});
}

bool HasExtension(const std::string &file, const char *ext)
{
	const size_t n = strlen(ext);
	if (file.size() <= n) return false;
	for (size_t i = 0; i < n; i++) {
		if (tolower(static_cast<unsigned char>(file[file.size() - n + i])) != ext[i]) return false;
	}
	return true;
}
}

std::vector<ThemeIssue> ThemeResolve(std::vector<ThemeDecl> &decls)
{
	std::vector<ThemeIssue> issues;
	std::vector<ThemeDecl> kept;
	for (const ThemeDecl &d : decls) {
		if (!RulesetIdValid(d.id)) {
			issues.push_back({ThemeProblem::kBadId, d.id, ""});
			continue;
		}
		if (std::any_of(kept.begin(), kept.end(), [&](const ThemeDecl &k) { return k.id == d.id; })) {
			issues.push_back({ThemeProblem::kDuplicate, d.id, ""});
			continue;
		}
		ThemeDecl theme = d;
		theme.path = Normal(d.path.empty() ? std::string(kThemesFolder) + d.id : d.path);
		if (!pathsafe::SafeRelative(theme.path) || !Inside(theme.path, "themes")) {
			issues.push_back({ThemeProblem::kBadPath, d.id, ""});
			continue;
		}
		const auto clash = std::find_if(kept.begin(), kept.end(), [&](const ThemeDecl &k) {
			return k.path == theme.path || Inside(k.path, theme.path) || Inside(theme.path, k.path);
		});
		if (clash != kept.end()) {
			issues.push_back({ThemeProblem::kOverlap, d.id, clash->id});
			continue;
		}
		kept.push_back(theme);
	}
	decls = kept;
	return issues;
}

bool IsThemePath(const std::string &rel)
{
	return Inside(rel, "themes");
}

std::string ThemeKey(const std::string &modId, const std::string &themeId)
{
	return modId + "/" + themeId;
}

bool ThemeKeySplit(const std::string &key, std::string &modId, std::string &themeId)
{
	const size_t slash = key.rfind('/');
	if (slash == std::string::npos || slash == 0 || slash + 1 >= key.size()) return false;
	modId = key.substr(0, slash);
	themeId = key.substr(slash + 1);
	return true;
}

bool ThemeParseColor(const std::string &text, uint32_t &rgb)
{
	if (text.size() != 7 || text[0] != '#') return false;
	uint32_t v = 0;
	for (size_t i = 1; i < text.size(); i++) {
		const char c = text[i];
		const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
		if (d < 0) return false;
		v = v << 4 | static_cast<uint32_t>(d);
	}
	rgb = v;
	return true;
}

std::vector<std::pair<std::string, uint32_t>> ThemeAccentColors(uint32_t rgb)
{
	return {{"red", rgb}, {"redPressed", Scale(rgb, 80)}, {"redLocked", Scale(rgb, 55)}, {"redText", TowardWhite(rgb, 30)}};
}

ThemeSpec ThemeParse(const std::string &text)
{
	ThemeSpec spec;
	Json j;
	if (text.size() > kThemeFileMax || !Json::Parse(text, j) || j.type != Json::Object) return spec;
	spec.readable = true;
	std::vector<std::pair<std::string, uint32_t>> named;
	for (const auto &kv : j.obj) {
		bool rectBad = false;
		const std::string &key = kv.first;
		const Json &v = kv.second;
		if (key == "accent") {
			uint32_t rgb = 0;
			if (v.type == Json::String && ThemeParseColor(v.str, rgb)) {
				for (const auto &c : ThemeAccentColors(rgb)) Set(spec.colors, c.first, c.second);
			}
			else {
				spec.warnings.push_back("accent: expected a colour like \"#c4161c\"");
			}
		}
		else if (key == "colors") {
			if (v.type != Json::Object) {
				spec.warnings.push_back("colors: expected an object of colour names");
				continue;
			}
			for (const auto &c : v.obj) {
				uint32_t rgb = 0;
				if (!IsToken(c.first)) spec.warnings.push_back("colors." + c.first + ": not a colour of the interface, ignored");
				else if (c.second.type != Json::String || !ThemeParseColor(c.second.str, rgb)) spec.warnings.push_back("colors." + c.first + ": expected a colour like \"#c4161c\"");
				else Set(named, c.first, rgb);
			}
		}
		else if (key == "fonts") {
			if (v.type != Json::Object) {
				spec.warnings.push_back("fonts: expected an object with body, ui, uiStrong or display");
				continue;
			}
			for (const auto &f : v.obj) {
				std::string *family = f.first == "body" ? &spec.fonts.body : f.first == "ui" ? &spec.fonts.ui : f.first == "uiStrong" ? &spec.fonts.uiStrong
					: f.first == "display" ? &spec.fonts.display : nullptr;
				if (!family) {
					spec.warnings.push_back("fonts." + f.first + ": not a typeface of the interface (body, ui, uiStrong, display), ignored");
					continue;
				}
				const std::string name = f.second.GetString("family");
				const std::string file = f.second.GetString("file");
				// LF_FACESIZE is 32 characters with the end.
				if (f.second.type != Json::Object || name.empty() || name.size() > 31) {
					spec.warnings.push_back("fonts." + f.first + ": needs a \"family\" of up to 31 characters");
					continue;
				}
				if (!file.empty() && (!pathsafe::SafeRelative(file) || !(HasExtension(file, ".ttf") || HasExtension(file, ".otf")))) {
					spec.warnings.push_back("fonts." + f.first + ": \"file\" must be a .ttf or .otf inside the theme's folder");
					continue;
				}
				*family = name;
				if (!file.empty() && std::find(spec.fonts.files.begin(), spec.fonts.files.end(), file) == spec.fonts.files.end()) spec.fonts.files.push_back(file);
			}
		}
		else if (key == "scroll") {
			if (v.type != Json::Object) {
				spec.warnings.push_back("scroll: expected an object like {\"speed\": 30} (optionally with \"rect\")");
				continue;
			}
			spec.hasScroll = true;
			spec.scrollSpeed = scroll::kDefaultSpeed;
			for (const auto &s : v.obj) {
				if (s.first == "rect") {
					double q[4] = {0, 0, 0, 0};
					bool numbers = s.second.type == Json::Array && s.second.arr.size() == 4;
					for (size_t i = 0; numbers && i < 4; i++) {
						numbers = s.second.arr[i].type == Json::Number;
						if (numbers) q[i] = s.second.arr[i].num;
					}
					bool cut = false;
					if (!numbers || !scroll::SafeRect(q, spec.scrollRect, cut)) {
						// Not a part of the picture to move in: the strip over the whole window would hide the frame the author drew the rect for.
						spec.warnings.push_back("scroll.rect: expected [x, y, width, height] as fractions of the backdrop picture, at least 0.01 each and inside it; the scroll is off, the backdrop shows still");
						rectBad = true;
					}
					else {
						spec.hasScrollRect = true;
						if (cut) spec.warnings.push_back("scroll.rect: the part outside the backdrop picture is cut");
					}
					continue;
				}
				if (s.first != "speed") {
					spec.warnings.push_back("scroll." + s.first + ": unknown key, ignored");
					continue;
				}
				if (s.second.type != Json::Number || !std::isfinite(s.second.num)) {
					spec.warnings.push_back("scroll.speed: expected a number of pixels a second; " + std::to_string(static_cast<int>(scroll::kDefaultSpeed)) + " is used");
					continue;
				}
				spec.scrollSpeed = scroll::SafeSpeed(s.second.num);
				if (spec.scrollSpeed != s.second.num) spec.warnings.push_back("scroll.speed: cut to " + std::to_string(static_cast<int>(scroll::kMaxSpeed)) + " pixels a second, either way");
			}
			if (rectBad) {
				spec.hasScroll = false;
				spec.hasScrollRect = false;
			}
		}
		else if (key != "description" && key != "$schema") {
			spec.warnings.push_back(key + ": unknown key, ignored");
		}
	}
	for (const auto &c : named) Set(spec.colors, c.first, c.second);
	// bad is the red of the errors: it follows redText unless the theme sets it.
	auto has = [&](const char *n) {
		return std::any_of(spec.colors.begin(), spec.colors.end(), [&](const std::pair<std::string, uint32_t> &c) { return c.first == n; });
	};
	if (has("redText") && !has("bad")) {
		for (const auto &c : std::vector<std::pair<std::string, uint32_t>>(spec.colors)) {
			if (c.first == "redText") spec.colors.push_back({"bad", c.second});
		}
	}
	return spec;
}

}
