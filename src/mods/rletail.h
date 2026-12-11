// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

const char kRleTailFile[] = "rle.mmp.tail";
const size_t kRleTailHeaderSize = 56;

struct RleTailHeader {
	uint64_t baseSize = 0;
	std::string baseSha256;
};

bool RleTailParse(const unsigned char *data, size_t size, RleTailHeader &out);
std::string RleTailMakeHeader(uint64_t baseSize, const std::string &baseSha256);

struct RleCacheSource {
	uint64_t baseSize = 0;
	uint64_t baseTime = 0;
	std::string tailPath;
	uint64_t tailSize = 0;
	uint64_t tailTime = 0;
};

// Where byte `offset` of the game's rle.mmp-with-a-tail is in the tail file: the tail goes after the game's rle.mmp (baseSize bytes), and its bytes start after
// the header in its file. -1 when the offset is in the game's own part, or past the end of the tail.
int64_t RleTailFileOffset(uint64_t baseSize, uint64_t tailFileSize, uint64_t offset);

std::string RleCacheKey(const RleCacheSource &s);
uint64_t RleCombinedSize(const RleCacheSource &s);

// Several tails at once (docs/plans/multi-rle-tail.md). Every tail was made as if it were the only one: its bytes start at the game's rle.mmp size (baseSize) and the
// "pamm" offsets of its .rle.mmp descriptors say so. Each tail gets a window of its own after the game's rle.mmp, one after the other, and the descriptors of a tail that
// is not in the first window are moved by (window start - baseSize) when the game reads them.
struct RleWindow {
	uint64_t start = 0, length = 0; // length: the bytes of the tail after its header
};
// The windows of tails with these lengths, in order. False if the last one would end where the game's 32-bit offsets (0xffffffff is "none") cannot reach.
bool RleWindowsPlan(uint64_t baseSize, const std::vector<uint64_t> &lengths, std::vector<RleWindow> &out);
// The window that holds the offset, or -1.
int RleWindowAt(const std::vector<RleWindow> &windows, uint64_t offset);

// A "pamm" cell of a descriptor: where its u32 offset is in the file, and what it says (the size is the cell's data size).
struct RleCell {
	size_t at = 0;
	uint32_t offset = 0, size = 0;
};
enum class RleDescriptor { kNot, kDamaged, kOk };
// The "pamm" cells of an "IMGRLE" descriptor (a .rle.mmp). kNot: it does not start with IMGRLE. kDamaged: cut short or has a cell that is not RLE2 (the only kind the
// mods that have a tail use; the layout of the others is not known here). Cells with their pixels inside are skipped.
RleDescriptor RleDescriptorCells(const std::string &bytes, std::vector<RleCell> &cells);

enum class RleRebase { kNot, kDamaged, kUnchanged, kRebased };
// Moves the offsets of the cells that point into the tail (offset >= baseSize) by delta, in place. Checked first, nothing is written otherwise: a cell must lie inside
// the game's part or inside [baseSize, baseSize + tailLength), and the moved offset must be a valid one. Cells of the game's own part never move.
RleRebase RleRebaseDescriptor(std::string &bytes, uint64_t baseSize, uint64_t tailLength, int64_t delta);
