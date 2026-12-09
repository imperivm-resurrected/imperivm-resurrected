// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/localtext.h"

#include "core/strutil.h"

using strutil::Lower;

std::string ModsLocalizedTextIn(const Json &j, const char *key, const std::string &def, const std::string &language)
{
	const Json *v = j.Get(key);
	if (!v) return def;
	if (v->type == Json::String) return v->str;
	if (v->type != Json::Object) return def;
	for (const std::string &want : {language, std::string("english")}) {
		for (const auto &kv : v->obj) {
			if (kv.second.type == Json::String && !kv.second.str.empty() && Lower(kv.first) == want) return kv.second.str;
		}
	}
	for (const auto &kv : v->obj) {
		if (kv.second.type == Json::String && !kv.second.str.empty()) return kv.second.str;
	}
	return def;
}
