// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Json;

const uint64_t kGbSoundFlag = 1ull << 40;

inline bool GbIsSound(uint64_t key) { return (key & kGbSoundFlag) != 0; }
inline uint64_t GbRow(uint64_t key) { return key & ~kGbSoundFlag; }
inline uint64_t GbSoundKey(uint64_t row) { return row | kGbSoundFlag; }

struct GbPicture {
	std::string big, card, thumb;
};

const char *GbApiBase();
const char *GbModel(uint64_t key);
std::string GbApiPath(uint64_t key);
std::string GbKeyText(uint64_t key);
std::string GbCatalogId(uint64_t key);
uint64_t GbKeyFromUrl(const std::string &url);
uint64_t GbKeyFromJson(const Json &o);
void GbKeyToJson(Json &o, uint64_t key);
bool GbHiddenSubmission(uint64_t key, const Json *submission = nullptr);
std::vector<GbPicture> GbPictures(const Json &submission, bool webp);
// Who made a submission, from its profile page's credits: the names of the first group that has any (GameBanana puts the key or the
// original authors first), each once. Empty when the credits name nobody: then only the uploader is known.
std::vector<std::string> GbCreditedAuthors(const Json &profile);

bool GbSameVersionNewFile(unsigned catalogFiles, uint64_t catalogFile, uint64_t catalogDate, uint64_t installedFile, uint64_t installedDate);
