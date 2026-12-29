// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <string>
#include <vector>

#include "mods/modtext.h"

namespace mods_impl {

const char kGameId[] = "gbr-hd-1.0";

const int kSimLevel = 7;

const int kRulesSchema = 3;

using modtext::Lower;

std::string NormPath(std::string s);

bool StartsWith(const std::string &s, const char *prefix);

bool EndsWith(const std::string &s, const char *suffix);

std::string SafeFileName(const std::string &name);

std::string MakeId(const std::string &folder);

bool AllowedExtension(const std::string &rel);
bool IsDocumentation(const std::string &rel);
// credits/<language>.txt in the root of a package (normalized, relative to it): the text the Credits screen adds for the package. Not a game file, not gameplay,
// and never a clash, whatever other package has the same path (tests/test_creditspack.cpp).
bool IsCreditsPath(const std::string &rel);

bool IsGameplayPath(const std::string &p);

bool IsContentPath(const std::string &p);

// One piece of what the players must share: a package's root (layer empty) or the ruleset it mounts (layer = its id).
struct RulesPart {
	std::string id;
	std::string gameplayHash;
	std::string layer;
};

std::string RulesFingerprint(std::vector<RulesPart> parts);

}
