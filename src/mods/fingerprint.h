// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace mods_impl {

struct FingerprintFile {
	std::string rel;
	std::string sha;
	bool gameplay = false;
};

struct Fingerprint {
	std::string all;
	std::string gameplay;
};

bool FingerprintIgnores(const std::string &rel);

// The SHA-256 a package's .fingerprint remembers for a file, if it is still the file's: the cache says it was made for a file of this size and last write
// time (cachedKey, "<size>:<mtime>"). Any other size or time, or no hash in the cache, gives "": the file is read again.
std::string CachedSha(const std::string &cachedKey, const std::string &cachedSha, uint64_t size, uint64_t mtime);

// What a cache entry is stored with: the key CachedSha compares.
std::string FileCacheKey(uint64_t size, uint64_t mtime);

// The first 8 bytes of a SHA-256 (as hex) as a number, for the clash to compare two files by content. 0 when the hash is empty or not hex: the file could
// not be read, so nothing is known about it.
uint64_t ClashHashOf(const std::string &sha256Hex);

// The clash hash of each loose path of a package (or of one of its rulesets), from the SHA-256 of every file by its path inside the folder. A path is the
// file's own, except "currentlang/x", which the scan makes of "local/<lang>/x" for the game's language. Paths with no SHA-256 are left out.
std::unordered_map<std::string, uint64_t> LooseFileHashes(const std::vector<std::string> &loosePaths, const std::unordered_map<std::string, std::string> &shaByRel,
	const std::string &lang);

Fingerprint ComputeFingerprint(std::vector<FingerprintFile> files);

}
