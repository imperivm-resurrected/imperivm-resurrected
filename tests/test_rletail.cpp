// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "mods/rletail.h"

namespace {

const std::string kSha = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";

const unsigned char *Bytes(const std::string &s)
{
	return reinterpret_cast<const unsigned char *>(s.data());
}

void RoundTrip()
{
	const std::string h = RleTailMakeHeader(410048673, kSha);
	CHECK_EQ(h.size(), kRleTailHeaderSize);
	RleTailHeader out;
	CHECK(RleTailParse(Bytes(h), h.size(), out));
	CHECK_EQ(out.baseSize, static_cast<uint64_t>(410048673));
	CHECK_EQ(out.baseSha256, kSha);
	const std::string upper = RleTailMakeHeader(5, "00112233445566778899AABBCCDDEEFF00112233445566778899AABBCCDDEEFF");
	CHECK(RleTailParse(Bytes(upper), upper.size(), out));
	CHECK_EQ(out.baseSha256, kSha);
	const std::string big = RleTailMakeHeader(0x123456789ull, kSha);
	CHECK(RleTailParse(Bytes(big), big.size(), out));
	CHECK_EQ(out.baseSize, static_cast<uint64_t>(0x123456789ull));
}

void Rejects()
{
	RleTailHeader out;
	CHECK(RleTailMakeHeader(1, "abc").empty());
	CHECK(RleTailMakeHeader(1, std::string(64, 'z')).empty());
	std::string h = RleTailMakeHeader(100, kSha);
	CHECK(!RleTailParse(Bytes(h), h.size() - 1, out));
	CHECK(!RleTailParse(nullptr, 0, out));
	std::string bad = h;
	bad[0] = 'X';
	CHECK(!RleTailParse(Bytes(bad), bad.size(), out));
	bad = h;
	bad[8] = 2;
	CHECK(!RleTailParse(Bytes(bad), bad.size(), out));
	bad = h;
	bad[12] = 57;
	CHECK(!RleTailParse(Bytes(bad), bad.size(), out));
	const std::string zero = RleTailMakeHeader(0, kSha);
	CHECK(!RleTailParse(Bytes(zero), zero.size(), out));
}

void Cache()
{
	RleCacheSource a;
	a.baseSize = 410048673;
	a.baseTime = 1000;
	a.tailPath = "C:/Game/mods/Caesar/RLE.MMP.TAIL";
	a.tailSize = 60114799;
	a.tailTime = 2000;
	RleCacheSource b = a;
	b.tailPath = "c:\\game\\mods\\caesar\\rle.mmp.tail";
	CHECK_EQ(RleCacheKey(a), RleCacheKey(b));
	b.tailTime = 2001;
	CHECK(RleCacheKey(a) != RleCacheKey(b));
	b = a;
	b.baseTime = 999;
	CHECK(RleCacheKey(a) != RleCacheKey(b));
	CHECK_EQ(RleCombinedSize(a), static_cast<uint64_t>(410048673 + 60114799 - kRleTailHeaderSize));
	a.tailSize = 10;
	CHECK_EQ(RleCombinedSize(a), static_cast<uint64_t>(410048673));
}

}

// An offset of the game's rle.mmp with a tail: below the game's own size it is the game's, then the tail's bytes after its header, and nothing past its end.
void TheTailsBytesAreWhereTheGameLooksForThem()
{
	const uint64_t base = 410048673, file = kRleTailHeaderSize + 1000;
	CHECK(RleTailFileOffset(base, file, base - 1) == static_cast<int64_t>(-1));
	CHECK(RleTailFileOffset(base, file, 0) == static_cast<int64_t>(-1));
	CHECK(RleTailFileOffset(base, file, base) == static_cast<int64_t>(kRleTailHeaderSize));
	CHECK(RleTailFileOffset(base, file, base + 999) == static_cast<int64_t>(kRleTailHeaderSize + 999));
	CHECK(RleTailFileOffset(base, file, base + 1000) == static_cast<int64_t>(-1));
	CHECK(RleTailFileOffset(base, kRleTailHeaderSize, base) == static_cast<int64_t>(-1));
	CHECK(RleTailFileOffset(base, 10, base) == static_cast<int64_t>(-1));
	// past 4 GB, which the game cannot ask for, is still answered
	CHECK(RleTailFileOffset(0x100000000ull, file, 0x100000000ull + 5) == static_cast<int64_t>(kRleTailHeaderSize + 5));
}

const uint64_t kBase = 410048673;

void Put32(std::string &s, uint32_t v)
{
	for (int i = 0; i < 4; i++) s += static_cast<char>((v >> (8 * i)) & 0xff);
}

// An IMGRLE descriptor with one cell per entry: a pamm cell (offset, size), or, when the offset is 0xffffffff, a cell with its 3 pixel bytes inside. An empty cell has an
// inverted rectangle (and nothing else).
std::string Descriptor(const std::vector<std::pair<uint32_t, uint32_t>> &cells, bool emptyFirst = false, const char *kind = "RLE2")
{
	std::string s("IMGRLE");
	Put32(s, 1);
	Put32(s, 0);
	Put32(s, 0);
	Put32(s, static_cast<uint32_t>(cells.size() + (emptyFirst ? 1 : 0)));
	Put32(s, 1);
	if (emptyFirst) {
		for (int v : {5, 5, 1, 1}) Put32(s, static_cast<uint32_t>(v));
	}
	for (const auto &c : cells) {
		for (uint32_t v : {0u, 0u, 7u, 7u}) Put32(s, v);
		s += kind;
		Put32(s, 8);
		Put32(s, 8);
		s += std::string(2, '\1');
		Put32(s, c.second);
		Put32(s, 0);
		Put32(s, 0);
		Put32(s, 0);
		if (c.first == 0xffffffffu) {
			s += std::string(c.second, 'x');
		}
		else {
			s += "pamm";
			Put32(s, c.first);
		}
	}
	Put32(s, 0); // no palette
	return s;
}

uint32_t OffsetOf(const std::string &s, const RleCell &c)
{
	return static_cast<uint32_t>(static_cast<unsigned char>(s[c.at])) | static_cast<uint32_t>(static_cast<unsigned char>(s[c.at + 1])) << 8 |
		static_cast<uint32_t>(static_cast<unsigned char>(s[c.at + 2])) << 16 | static_cast<uint32_t>(static_cast<unsigned char>(s[c.at + 3])) << 24;
}

// The windows follow one another from the game's size, the first at baseSize itself (so its descriptors do not change), and the last must end below 0xffffffff.
void WindowsFollowOneAnother()
{
	std::vector<RleWindow> w;
	CHECK(RleWindowsPlan(kBase, {60114743, 97178329, 53265813, 30164667, 17874284}, w));
	CHECK_EQ(w.size(), static_cast<size_t>(5));
	CHECK_EQ(w[0].start, kBase);
	CHECK_EQ(w[1].start, kBase + 60114743);
	CHECK_EQ(w[4].start + w[4].length, static_cast<uint64_t>(668646509));
	CHECK_EQ(RleWindowAt(w, kBase - 1), -1);
	CHECK_EQ(RleWindowAt(w, kBase), 0);
	CHECK_EQ(RleWindowAt(w, kBase + 60114742), 0);
	CHECK_EQ(RleWindowAt(w, kBase + 60114743), 1);
	CHECK_EQ(RleWindowAt(w, 668646508), 4);
	CHECK_EQ(RleWindowAt(w, 668646509), -1);
	CHECK(RleWindowsPlan(kBase, {}, w) && w.empty());
	CHECK(!RleWindowsPlan(kBase, {3000000000ull, 1000000000ull}, w));
	CHECK(!RleWindowsPlan(kBase, {0xfffffffeull - kBase + 1}, w));
	CHECK(RleWindowsPlan(kBase, {0xfffffffeull - kBase}, w));
	// a tail of nothing has no window to ask
	CHECK(RleWindowsPlan(kBase, {10, 0, 10}, w));
	CHECK_EQ(RleWindowAt(w, kBase + 10), 2);
}

void DescriptorCells()
{
	std::vector<RleCell> cells;
	const std::string d = Descriptor({{1000, 40}, {0xffffffffu, 3}, {kBase + 8, 16}}, true);
	CHECK(RleDescriptorCells(d, cells) == RleDescriptor::kOk);
	CHECK_EQ(cells.size(), static_cast<size_t>(2));
	CHECK_EQ(OffsetOf(d, cells[0]), static_cast<uint32_t>(1000));
	CHECK_EQ(cells[0].size, static_cast<uint32_t>(40));
	CHECK_EQ(OffsetOf(d, cells[1]), static_cast<uint32_t>(kBase + 8));
	CHECK(RleDescriptorCells("RLE2 something", cells) == RleDescriptor::kNot);
	CHECK(RleDescriptorCells("", cells) == RleDescriptor::kNot);
	CHECK(RleDescriptorCells("IMGRLE", cells) == RleDescriptor::kDamaged);
	CHECK(RleDescriptorCells(d.substr(0, d.size() - 9), cells) == RleDescriptor::kDamaged);
	CHECK(RleDescriptorCells(Descriptor({{1000, 40}}, false, "RLE3"), cells) == RleDescriptor::kDamaged);
	// a cell whose pixels are inside and say they go past the end of the file
	std::string cut = Descriptor({{0xffffffffu, 3}});
	cut = cut.substr(0, cut.size() - 6);
	CHECK(RleDescriptorCells(cut, cells) == RleDescriptor::kDamaged);
	// a million cells claimed by a file of 30 bytes: no loop over them
	std::string huge("IMGRLE");
	for (uint32_t v : {1u, 0u, 0u, 4096u, 4096u}) Put32(huge, v);
	CHECK(RleDescriptorCells(huge, cells) == RleDescriptor::kDamaged);
}

void TheDescriptorsOfALaterWindowMove()
{
	const uint64_t length = 5000, delta = 60114743;
	std::string d = Descriptor({{1000, 40}, {kBase, 16}, {kBase + 4984, 16}});
	const std::string original = d;
	CHECK(RleRebaseDescriptor(d, kBase, length, delta) == RleRebase::kRebased);
	std::vector<RleCell> cells;
	CHECK(RleDescriptorCells(d, cells) == RleDescriptor::kOk);
	CHECK_EQ(OffsetOf(d, cells[0]), static_cast<uint32_t>(1000)); // the game's part does not move
	CHECK_EQ(OffsetOf(d, cells[1]), static_cast<uint32_t>(kBase + delta));
	CHECK_EQ(OffsetOf(d, cells[2]), static_cast<uint32_t>(kBase + 4984 + delta));
	CHECK_EQ(d.size(), original.size());
	// everything but the three offsets is as it was
	size_t different = 0;
	for (size_t i = 0; i < d.size(); i++) different += d[i] != original[i];
	CHECK(different <= 8 && different > 0);
	// the first window: nothing to move
	d = original;
	CHECK(RleRebaseDescriptor(d, kBase, length, 0) == RleRebase::kUnchanged);
	CHECK(d == original);
	// only the game's part: nothing to move, whatever the delta
	d = Descriptor({{1000, 40}, {0xffffffffu, 3}});
	CHECK(RleRebaseDescriptor(d, kBase, length, delta) == RleRebase::kUnchanged);
	// moving back works too (a delta is signed)
	d = Descriptor({{static_cast<uint32_t>(kBase + delta), 16}});
	CHECK(RleRebaseDescriptor(d, kBase, length + delta, -static_cast<int64_t>(delta)) == RleRebase::kRebased);
	CHECK(RleDescriptorCells(d, cells) == RleDescriptor::kOk);
	CHECK_EQ(OffsetOf(d, cells[0]), static_cast<uint32_t>(kBase));
	// a cell that ends past its own tail is damaged whatever the delta
	d = Descriptor({{static_cast<uint32_t>(kBase + 90), 16}});
	CHECK(RleRebaseDescriptor(d, kBase, 100, 1) == RleRebase::kDamaged);
}

// Nothing is written when any cell is wrong: a cell past the tail, one that starts in the game's part and ends in the tail's, a move that leaves the 32-bit offsets.
void ADamagedDescriptorIsLeftAlone()
{
	const uint64_t length = 5000;
	for (const std::vector<std::pair<uint32_t, uint32_t>> &cells : std::vector<std::vector<std::pair<uint32_t, uint32_t>>>{
		     {{kBase, 16}, {static_cast<uint32_t>(kBase + 4990), 16}},
		     {{kBase, 16}, {static_cast<uint32_t>(kBase - 8), 16}},
		     {{kBase, 16}, {static_cast<uint32_t>(kBase + 4999), 2}}}) {
		std::string d = Descriptor(cells);
		const std::string original = d;
		CHECK(RleRebaseDescriptor(d, kBase, length, 777) == RleRebase::kDamaged);
		CHECK(d == original);
	}
	std::string d = Descriptor({{kBase, 16}});
	CHECK(RleRebaseDescriptor(d, kBase, length, 0xfffffff0ll) == RleRebase::kDamaged); // would go past the offsets the game can ask for
	CHECK(RleRebaseDescriptor(d, kBase, length, -1) == RleRebase::kDamaged);           // would go into the game's part
	std::string notDescriptor = "<xml/>";
	CHECK(RleRebaseDescriptor(notDescriptor, kBase, length, 5) == RleRebase::kNot);
	std::string rle3 = Descriptor({{kBase, 16}}, false, "RLE3");
	CHECK(RleRebaseDescriptor(rle3, kBase, length, 5) == RleRebase::kDamaged);
}

// The one-tail case that works today: a descriptor of the only tail is never touched (delta 0) and the game's own part is answered by the game.
void TheFirstWindowIsTheTailOfToday()
{
	std::vector<RleWindow> w;
	CHECK(RleWindowsPlan(kBase, {1000}, w));
	const uint64_t file = kRleTailHeaderSize + 1000;
	for (uint64_t off : {kBase - 1, kBase, kBase + 999, kBase + 1000}) {
		const int i = RleWindowAt(w, off);
		CHECK_EQ(i >= 0 ? RleTailFileOffset(w[0].start, file, off) : static_cast<int64_t>(-1), RleTailFileOffset(kBase, file, off));
	}
	std::string d = Descriptor({{kBase + 10, 16}});
	const std::string original = d;
	CHECK(RleRebaseDescriptor(d, kBase, 1000, static_cast<int64_t>(w[0].start - kBase)) == RleRebase::kUnchanged);
	CHECK(d == original);
}

// Two tails: what the game asks for in each window is in that tail's file, at the place its own descriptor says before the move.
void TwoTailsAnswerEachOwnSprites()
{
	std::vector<RleWindow> w;
	CHECK(RleWindowsPlan(kBase, {1000, 2000}, w));
	const uint64_t files[2] = {kRleTailHeaderSize + 1000, kRleTailHeaderSize + 2000};
	std::string b = Descriptor({{kBase + 500, 32}});
	CHECK(RleRebaseDescriptor(b, kBase, 2000, static_cast<int64_t>(w[1].start - kBase)) == RleRebase::kRebased);
	std::vector<RleCell> cells;
	CHECK(RleDescriptorCells(b, cells) == RleDescriptor::kOk);
	const uint64_t asked = OffsetOf(b, cells[0]);
	const int i = RleWindowAt(w, asked);
	CHECK_EQ(i, 1);
	CHECK(RleTailFileOffset(w[i].start, files[i], asked) == static_cast<int64_t>(kRleTailHeaderSize + 500));
	// the same offset in the first tail's own descriptor is the first tail's
	CHECK_EQ(RleWindowAt(w, kBase + 500), 0);
}

// The real tails of the five big mods (read only): set IMPERIVM_MODS_DIR to the game's mods folder to run it. Every descriptor of every tail must lie inside its tail's
// window, move to the window of its slot, and the windows must not overlap, as the DLL needs.
void TheRealTails()
{
	const char *dir = std::getenv("IMPERIVM_MODS_DIR");
	if (!dir) return;
	namespace fs = std::filesystem;
	std::vector<std::string> packs;
	for (const char *p : {"caesar-mod-civs", "greek-civilization-mod", "imperivm-legacy", "mediterranevm-3-6", "mediterranevm-alpha"}) {
		if (fs::exists(fs::path(dir) / p / kRleTailFile)) packs.push_back(p);
	}
	if (packs.size() < 2) return;
	std::vector<uint64_t> lengths, bases;
	for (const std::string &p : packs) {
		std::ifstream f(fs::path(dir) / p / kRleTailFile, std::ios::binary);
		std::string head(kRleTailHeaderSize, '\0');
		f.read(&head[0], head.size());
		RleTailHeader h;
		CHECK(RleTailParse(reinterpret_cast<const unsigned char *>(head.data()), head.size(), h));
		bases.push_back(h.baseSize);
		lengths.push_back(fs::file_size(fs::path(dir) / p / kRleTailFile) - kRleTailHeaderSize);
		CHECK_EQ(h.baseSize, bases[0]);
	}
	std::vector<RleWindow> w;
	CHECK(RleWindowsPlan(bases[0], lengths, w));
	size_t descriptors = 0, moved = 0;
	for (size_t i = 0; i < packs.size(); i++) {
		for (const auto &e : fs::recursive_directory_iterator(fs::path(dir) / packs[i])) {
			if (!e.is_regular_file()) continue;
			std::string ext = e.path().extension().string();
			std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (ext != ".mmp") continue;
			std::ifstream f(e.path(), std::ios::binary);
			std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
			const std::string original = bytes;
			const int64_t delta = static_cast<int64_t>(w[i].start - bases[i]);
			const RleRebase r = RleRebaseDescriptor(bytes, bases[i], lengths[i], delta);
			if (r == RleRebase::kNot) continue;
			CHECK(r == RleRebase::kUnchanged || r == RleRebase::kRebased);
			descriptors++;
			std::vector<RleCell> before, after;
			CHECK(RleDescriptorCells(original, before) == RleDescriptor::kOk);
			CHECK(RleDescriptorCells(bytes, after) == RleDescriptor::kOk);
			CHECK_EQ(before.size(), after.size());
			for (size_t c = 0; c < before.size() && c < after.size(); c++) {
				const uint32_t was = OffsetOf(original, before[c]), now = OffsetOf(bytes, after[c]);
				if (was < bases[i]) {
					CHECK_EQ(now, was);
					continue;
				}
				moved++;
				const int at = RleWindowAt(w, now);
				CHECK_EQ(at, static_cast<int>(i));
				// the byte the game gets through the moved offset is the one the tail's own descriptor meant
				CHECK(RleTailFileOffset(w[i].start, kRleTailHeaderSize + lengths[i], now) == RleTailFileOffset(bases[i], kRleTailHeaderSize + lengths[i], was));
				CHECK(now + static_cast<uint64_t>(after[c].size) <= w[i].start + w[i].length);
			}
		}
	}
	std::printf("rletail: real tails: %u packs, %u descriptors, %u cells moved, windows end at %llu\n", static_cast<unsigned>(packs.size()), static_cast<unsigned>(descriptors),
		static_cast<unsigned>(moved), static_cast<unsigned long long>(w.back().start + w.back().length));
}

int main()
{
	TheTailsBytesAreWhereTheGameLooksForThem();
	RoundTrip();
	Rejects();
	Cache();
	WindowsFollowOneAnother();
	DescriptorCells();
	TheDescriptorsOfALaterWindowMove();
	ADamagedDescriptorIsLeftAlone();
	TheFirstWindowIsTheTailOfToday();
	TwoTailsAnswerEachOwnSprites();
	TheRealTails();
	return test::Summary("rletail");
}
