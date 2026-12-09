// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/fingerprint.h"

#include <algorithm>

#include "core/sha256.h"
#include "mods/modrules.h"

namespace mods_impl {

bool FingerprintIgnores(const std::string &rel)
{
	return rel == "mod.json" || rel == ".fingerprint" || StartsWith(rel, ".");
}

std::string FileCacheKey(uint64_t size, uint64_t mtime)
{
	return std::to_string(size) + ":" + std::to_string(mtime);
}

std::string CachedSha(const std::string &cachedKey, const std::string &cachedSha, uint64_t size, uint64_t mtime)
{
	return cachedKey == FileCacheKey(size, mtime) ? cachedSha : std::string();
}

uint64_t ClashHashOf(const std::string &sha256Hex)
{
	if (sha256Hex.size() < 16) return 0;
	uint64_t out = 0;
	for (size_t i = 0; i < 16; i++) {
		const char c = sha256Hex[i];
		const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
		if (digit < 0) return 0;
		out = out << 4 | static_cast<uint64_t>(digit);
	}
	return out;
}

std::unordered_map<std::string, uint64_t> LooseFileHashes(const std::vector<std::string> &loosePaths, const std::unordered_map<std::string, std::string> &shaByRel,
	const std::string &lang)
{
	std::unordered_map<std::string, uint64_t> out;
	for (const std::string &path : loosePaths) {
		auto sha = shaByRel.find(path);
		if (sha == shaByRel.end() && StartsWith(path, "currentlang/")) sha = shaByRel.find("local/" + lang + "/" + path.substr(12));
		if (sha == shaByRel.end()) continue;
		const uint64_t hash = ClashHashOf(sha->second);
		if (hash) out[path] = hash;
	}
	return out;
}

Fingerprint ComputeFingerprint(std::vector<FingerprintFile> files)
{
	std::sort(files.begin(), files.end(), [](const FingerprintFile &a, const FingerprintFile &b) { return a.rel < b.rel; });
	Sha256 all, gameplay;
	bool anyGameplay = false;
	for (const FingerprintFile &f : files) {
		if (FingerprintIgnores(f.rel)) {
			continue;
		}
		const std::string line = f.rel + "\t" + f.sha + "\n";
		all.Add(line);
		if (f.gameplay) {
			gameplay.Add(line);
			anyGameplay = true;
		}
	}
	Fingerprint out;
	out.all = all.Hex();
	out.gameplay = anyGameplay ? gameplay.Hex() : std::string();
	return out;
}

}
