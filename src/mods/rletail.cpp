// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/rletail.h"

#include <cstring>

namespace {
const char kMagic[8] = {'I', 'M', 'P', 'R', 'T', 'A', 'I', 'L'};
const uint32_t kVersion = 1;

uint32_t Read32(const unsigned char *p)
{
	return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
}

uint64_t Read64(const unsigned char *p)
{
	return static_cast<uint64_t>(Read32(p)) | static_cast<uint64_t>(Read32(p + 4)) << 32;
}

void Put32(std::string &out, uint32_t v)
{
	for (int i = 0; i < 4; i++) out += static_cast<char>((v >> (8 * i)) & 0xff);
}

void Put64(std::string &out, uint64_t v)
{
	Put32(out, static_cast<uint32_t>(v));
	Put32(out, static_cast<uint32_t>(v >> 32));
}

void Put32At(std::string &out, size_t at, uint32_t v)
{
	for (int i = 0; i < 4; i++) out[at + i] = static_cast<char>((v >> (8 * i)) & 0xff);
}

int HexValue(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}
}

bool RleTailParse(const unsigned char *data, size_t size, RleTailHeader &out)
{
	if (!data || size < kRleTailHeaderSize) return false;
	if (memcmp(data, kMagic, sizeof(kMagic)) != 0) return false;
	if (Read32(data + 8) != kVersion || Read32(data + 12) != kRleTailHeaderSize) return false;
	out.baseSize = Read64(data + 16);
	if (!out.baseSize) return false;
	static const char *digits = "0123456789abcdef";
	out.baseSha256.clear();
	for (int i = 0; i < 32; i++) {
		out.baseSha256 += digits[data[24 + i] >> 4];
		out.baseSha256 += digits[data[24 + i] & 15];
	}
	return true;
}

std::string RleTailMakeHeader(uint64_t baseSize, const std::string &baseSha256)
{
	if (baseSha256.size() != 64) return "";
	std::string out(kMagic, sizeof(kMagic));
	Put32(out, kVersion);
	Put32(out, static_cast<uint32_t>(kRleTailHeaderSize));
	Put64(out, baseSize);
	for (size_t i = 0; i < 64; i += 2) {
		const int hi = HexValue(baseSha256[i]), lo = HexValue(baseSha256[i + 1]);
		if (hi < 0 || lo < 0) return "";
		out += static_cast<char>(hi << 4 | lo);
	}
	return out;
}

int64_t RleTailFileOffset(uint64_t baseSize, uint64_t tailFileSize, uint64_t offset)
{
	if (tailFileSize < kRleTailHeaderSize || offset < baseSize) return -1;
	const uint64_t inside = offset - baseSize;
	if (inside >= tailFileSize - kRleTailHeaderSize) return -1;
	return static_cast<int64_t>(kRleTailHeaderSize + inside);
}

std::string RleCacheKey(const RleCacheSource &s)
{
	std::string path;
	for (char c : s.tailPath) path += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c == '/' ? '\\' : c;
	return "base " + std::to_string(s.baseSize) + " " + std::to_string(s.baseTime) + "\ntail " + path + " " + std::to_string(s.tailSize) + " " +
		std::to_string(s.tailTime) + "\n";
}

uint64_t RleCombinedSize(const RleCacheSource &s)
{
	return s.tailSize < kRleTailHeaderSize ? s.baseSize : s.baseSize + s.tailSize - kRleTailHeaderSize;
}

bool RleWindowsPlan(uint64_t baseSize, const std::vector<uint64_t> &lengths, std::vector<RleWindow> &out)
{
	out.clear();
	uint64_t at = baseSize;
	for (uint64_t length : lengths) {
		out.push_back({at, length});
		at += length;
		if (at > 0xfffffffeull) return false;
	}
	return true;
}

int RleWindowAt(const std::vector<RleWindow> &windows, uint64_t offset)
{
	for (size_t i = 0; i < windows.size(); i++) {
		if (offset >= windows[i].start && offset - windows[i].start < windows[i].length) return static_cast<int>(i);
	}
	return -1;
}

RleDescriptor RleDescriptorCells(const std::string &bytes, std::vector<RleCell> &cells)
{
	cells.clear();
	const unsigned char *b = reinterpret_cast<const unsigned char *>(bytes.data());
	const size_t n = bytes.size();
	if (n < 6 || memcmp(b, "IMGRLE", 6) != 0) return RleDescriptor::kNot;
	if (n < 26) return RleDescriptor::kDamaged;
	const uint64_t count = static_cast<uint64_t>(Read32(b + 18)) * Read32(b + 22);
	size_t p = 26;
	for (uint64_t i = 0; i < count; i++) {
		if (p + 16 > n) return RleDescriptor::kDamaged;
		const int32_t x0 = static_cast<int32_t>(Read32(b + p)), y0 = static_cast<int32_t>(Read32(b + p + 4));
		const int32_t x1 = static_cast<int32_t>(Read32(b + p + 8)), y1 = static_cast<int32_t>(Read32(b + p + 12));
		p += 16;
		if (x0 > x1 || y0 > y1) continue;
		if (p + 30 > n || memcmp(b + p, "RLE2", 4) != 0) return RleDescriptor::kDamaged;
		const uint32_t size = Read32(b + p + 14);
		if (p + 38 <= n && memcmp(b + p + 30, "pamm", 4) == 0) {
			cells.push_back({p + 34, Read32(b + p + 34), size});
			p += 38;
		}
		else {
			if (size > n - p - 30) return RleDescriptor::kDamaged;
			p += 30 + size;
		}
	}
	return RleDescriptor::kOk;
}

RleRebase RleRebaseDescriptor(std::string &bytes, uint64_t baseSize, uint64_t tailLength, int64_t delta)
{
	std::vector<RleCell> cells;
	const RleDescriptor kind = RleDescriptorCells(bytes, cells);
	if (kind == RleDescriptor::kNot) return RleRebase::kNot;
	if (kind == RleDescriptor::kDamaged) return RleRebase::kDamaged;
	bool any = false;
	for (const RleCell &c : cells) {
		const uint64_t end = static_cast<uint64_t>(c.offset) + c.size;
		if (c.offset < baseSize) {
			if (end > baseSize) return RleRebase::kDamaged; // starts in the game's part and ends in the tail's
			continue;
		}
		if (end > baseSize + tailLength) return RleRebase::kDamaged;
		const int64_t moved = static_cast<int64_t>(c.offset) + delta;
		if (moved < static_cast<int64_t>(baseSize) || moved + static_cast<int64_t>(c.size) > 0xfffffffell) return RleRebase::kDamaged;
		any = true;
	}
	if (!any || delta == 0) return RleRebase::kUnchanged;
	for (const RleCell &c : cells) {
		if (c.offset < baseSize) continue;
		Put32At(bytes, c.at, static_cast<uint32_t>(static_cast<int64_t>(c.offset) + delta));
	}
	return RleRebase::kRebased;
}
