// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>
#include "MinHook.h"
#include "hooks/hookcount.h"
#include "addr/engine.h"
#include "core/config.h"
#include "core/log.h"
#include "core/sha256.h"
#include "mods/layerdiag.h"
#include "mods/rletail.h"

#include "mods/mods_internal.h"

using namespace mods_impl;

namespace mods_impl {
namespace {
typedef void *(__cdecl *OpenMapped_t)(const char *path);
OpenMapped_t g_origOpenMapped = nullptr;
std::mutex g_rleLock;
std::string g_rlePath;

// The tail of a ruleset's folder is not made part of the file the game maps (that file is mapped once, when the game starts, and every sprite made from a descriptor
// keeps an address in it): the game maps its own rle.mmp, and CMappedFileSource::GetData is answered by the DLL for the offsets past the end of it, from a view of the
// tail file. A switch changes which view answers. The views are kept for the session (a sprite made from a tail may still be alive in a cache the reload keeps) and
// each costs address space (not memory) for the size of its tail only.
typedef void *(__fastcall *GetData_t)(void *self, void *edx, unsigned offset);
GetData_t g_origGetData = nullptr;

struct TailView {
	std::string path;
	uint64_t baseSize = 0, fileSize = 0;
	const unsigned char *bytes = nullptr; // the whole tail file, mapped
};
std::map<std::string, std::unique_ptr<TailView>> g_views;
std::atomic<const TailView *> g_activeTail{nullptr};
bool g_rootTail = false; // the file the game maps is the combined one of a package's root tail
bool g_getDataHooked = false;
std::map<std::string, std::string> g_rleProblems;

// [Mods] MultiTail=1: every tail has a window of its own after the game's rle.mmp (RleWindow in mods/rletail.h) and GetData answers by window. A table is never changed once
// published (the hook reads it without a lock): a new one replaces it and the old one is kept, because a sprite made from a tail keeps its address.
struct MultiTable {
	uint64_t baseSize = 0;
	std::vector<RleWindow> windows;
	std::vector<const TailView *> views;
	std::vector<std::string> folders;
	std::unique_ptr<std::atomic<bool>[]> answered; // per window: the game has been given a sprite from it (said once in the log)
};
std::atomic<const MultiTable *> g_multi{nullptr};
std::vector<std::unique_ptr<MultiTable>> g_multiKept;
std::atomic<unsigned> g_multiLost{0};
// All under g_rleLock.
std::set<std::string> g_multiFolders; // lowercase folders of the packages whose tail has a window
// The sprite descriptors (.mmp files) of the packages whose tails share rle.mmp, by LayerDiagKey of their path: every package's version of each name, with how far its offsets
// move. Which one the engine opened is told by its bytes (ModsRleMoved), not by the order the packs are in.
struct Candidate {
	std::string bytes;
	int64_t delta = 0;
	uint64_t baseSize = 0, tailLength = 0;
};
std::map<std::string, std::vector<Candidate>> g_relocations;
std::set<std::string> g_relocWritten; // the moved copies written in this session (each once: the game may have one open)
bool g_multiFailed = false; // MultiTail is on, two or more tails were asked for and they cannot share rle.mmp

std::string LowerPath(std::string s)
{
	for (char &c : s) c = c == '\\' ? '/' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return s;
}

bool FileInfo(const std::string &path, uint64_t &size, uint64_t &time)
{
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
	size = static_cast<uint64_t>(a.nFileSizeHigh) << 32 | a.nFileSizeLow;
	time = static_cast<uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime;
	return true;
}

std::string ReadSmall(const std::string &path)
{
	HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	if (h == INVALID_HANDLE_VALUE) return "";
	std::string text(4096, '\0');
	DWORD got = 0;
	const BOOL ok = ReadFile(h, &text[0], static_cast<DWORD>(text.size()), &got, nullptr);
	CloseHandle(h);
	text.resize(ok ? got : 0);
	return text;
}

bool WriteSmall(const std::string &path, const std::string &text)
{
	HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	DWORD put = 0;
	const BOOL ok = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr);
	CloseHandle(h);
	return ok && put == text.size();
}

bool CopyRange(HANDLE from, uint64_t offset, HANDLE to, std::vector<char> &buffer, Sha256 *hash)
{
	LARGE_INTEGER at;
	at.QuadPart = static_cast<LONGLONG>(offset);
	if (!SetFilePointerEx(from, at, nullptr, FILE_BEGIN)) return false;
	for (;;) {
		DWORD got = 0;
		if (!ReadFile(from, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr)) return false;
		if (!got) return true;
		if (hash) hash->Add(buffer.data(), got);
		if (to != INVALID_HANDLE_VALUE) {
			DWORD put = 0;
			if (!WriteFile(to, buffer.data(), got, &put, nullptr) || put != got) return false;
		}
	}
}

std::string HashFile(const std::string &path)
{
	HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
	if (h == INVALID_HANDLE_VALUE) return "";
	std::vector<char> buffer(4 << 20);
	Sha256 sha;
	const bool ok = CopyRange(h, 0, INVALID_HANDLE_VALUE, buffer, &sha);
	CloseHandle(h);
	return ok ? sha.Hex() : "";
}

bool BuildCombined(const std::string &base, const std::string &tail, const std::string &out)
{
	const std::string tmp = out + ".tmp";
	HANDLE b = CreateFileA(base.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
	HANDLE t = CreateFileA(tail.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
	HANDLE o = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
	std::vector<char> buffer(4 << 20);
	const bool ok = b != INVALID_HANDLE_VALUE && t != INVALID_HANDLE_VALUE && o != INVALID_HANDLE_VALUE && CopyRange(b, 0, o, buffer, nullptr) &&
		CopyRange(t, kRleTailHeaderSize, o, buffer, nullptr);
	if (b != INVALID_HANDLE_VALUE) CloseHandle(b);
	if (t != INVALID_HANDLE_VALUE) CloseHandle(t);
	if (o != INVALID_HANDLE_VALUE) CloseHandle(o);
	if (!ok || !MoveFileExA(tmp.c_str(), out.c_str(), MOVEFILE_REPLACE_EXISTING)) {
		DeleteFileA(tmp.c_str());
		return false;
	}
	return true;
}

void *__fastcall HookGetData(void *self, void *edx, unsigned offset)
{
	if (const MultiTable *table = g_multi.load()) {
		if (offset < table->baseSize) return g_origGetData(self, edx, offset);
		const int i = RleWindowAt(table->windows, offset);
		const int64_t at = i < 0 ? -1 : RleTailFileOffset(table->windows[i].start, table->views[i]->fileSize, offset);
		if (at >= 0) {
			if (!table->answered[i].exchange(true)) LogI("content", "graphics: the first sprite from window %d (the tail of %s): byte %u of rle.mmp", i, table->folders[i].c_str(), offset);
			return const_cast<unsigned char *>(table->views[i]->bytes) + at;
		}
		// In no window (the "none" offset, or a descriptor that was not moved): nothing, the sprite says it is damaged. Said once.
		if (g_multiLost.fetch_add(1) == 0) LogW("content", "graphics: the game asked for byte %u of rle.mmp, which is in no tail's window (a descriptor that was not moved?)", offset);
		return nullptr;
	}
	if (const TailView *tail = g_activeTail.load()) {
		if (offset >= tail->baseSize) {
			const int64_t at = RleTailFileOffset(tail->baseSize, tail->fileSize, offset);
			// Past the end of the tail: nothing (the sprite says it is damaged) rather than an address in nowhere.
			return at < 0 ? nullptr : const_cast<unsigned char *>(tail->bytes) + at;
		}
	}
	return g_origGetData(self, edx, offset);
}

// Maps a tail file (read-only, the whole file) once; the next time it is asked for the same view is returned.
const TailView *ViewOf(const std::string &path, uint64_t baseSize, uint64_t fileSize, uint64_t fileTime)
{
	const std::string key = path + "|" + std::to_string(fileSize) + "|" + std::to_string(fileTime) + "|" + std::to_string(baseSize);
	std::lock_guard<std::mutex> lock(g_rleLock);
	const auto it = g_views.find(key);
	if (it != g_views.end()) return it->second.get();
	HANDLE file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	if (file == INVALID_HANDLE_VALUE) return nullptr;
	HANDLE mapping = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
	const void *view = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : nullptr;
	// The view keeps the file alive: the handles are not needed any more.
	if (mapping) CloseHandle(mapping);
	CloseHandle(file);
	if (!view) return nullptr;
	auto tail = std::make_unique<TailView>();
	tail->path = path;
	tail->baseSize = baseSize;
	tail->fileSize = fileSize;
	tail->bytes = static_cast<const unsigned char *>(view);
	return g_views.emplace(key, std::move(tail)).first->second.get();
}

void SetProblem(const std::string &folder, const std::string &text)
{
	std::lock_guard<std::mutex> lock(g_rleLock);
	g_rleProblems[folder] = text;
}

void *__cdecl HookOpenMapped(const char *path)
{
	if (path && _stricmp(path, "rle.mmp") == 0) {
		std::string redirect;
		{
			std::lock_guard<std::mutex> lock(g_rleLock);
			redirect = g_rlePath;
		}
		if (!redirect.empty()) {
			if (void *r = g_origOpenMapped(redirect.c_str())) {
				LogI("content", "graphics: rle.mmp opened from %s", redirect.c_str());
				return r;
			}
			LogW("content", "graphics: could not open %s; the game's rle.mmp is used", redirect.c_str());
		}
	}
	return g_origOpenMapped(path);
}
}

namespace {
// Whether a ruleset's tail file was made for the game's rle.mmp: its base size and sha256 are the game's. Hashing the 391 MB takes a few seconds, so the answer is kept next
// to the cache of the DLL (marker file with the key of both files) and asked again only when either file changes.
bool TailMadeForThisGame(const std::string &folder, const std::string &tailPath, uint64_t baseSize, const std::string &baseSha256)
{
	const std::string base = GameDir() + "\\rle.mmp";
	RleCacheSource src;
	src.tailPath = tailPath;
	if (!FileInfo(base, src.baseSize, src.baseTime) || !FileInfo(tailPath, src.tailSize, src.tailTime)) {
		LogW("content", "graphics: rle.mmp or %s cannot be read", tailPath.c_str());
		return false;
	}
	if (src.baseSize != baseSize) {
		LogW("content", "graphics: %s extends an rle.mmp of %u KB and the game's has %u KB", folder.c_str(), static_cast<unsigned>(baseSize >> 10), static_cast<unsigned>(src.baseSize >> 10));
		SetProblem(folder, "Made for another version of the game's graphics (rle.mmp): its new graphics cannot be shown");
		return false;
	}
	const std::string dir = GameDir() + "\\imperivm-resurrected\\_cache";
	CreateDirectoryA((GameDir() + "\\imperivm-resurrected").c_str(), nullptr);
	CreateDirectoryA(dir.c_str(), nullptr);
	std::string name;
	for (char c : tailPath) name += isalnum(static_cast<unsigned char>(c)) ? c : '_';
	const std::string marker = dir + "\\tail-" + name.substr(name.size() > 80 ? name.size() - 80 : 0) + ".ok", key = RleCacheKey(src);
	if (ReadSmall(marker) == key) return true;
	const DWORD start = GetTickCount();
	// Several tails are asked about one after the other (MultiTail): the game's file is hashed once per run, not once per tail.
	static std::string hashed, hashedKey;
	if (hashedKey != RleCacheKey(RleCacheSource{src.baseSize, src.baseTime, "", 0, 0}) || hashed.empty()) {
		hashed = HashFile(base);
		hashedKey = RleCacheKey(RleCacheSource{src.baseSize, src.baseTime, "", 0, 0});
	}
	const std::string hash = hashed;
	if (hash != baseSha256) {
		LogW("content", "graphics: %s extends another rle.mmp (sha256 %s, the game's is %s)", folder.c_str(), baseSha256.c_str(), hash.empty() ? "unreadable" : hash.c_str());
		SetProblem(folder, "Made for another version of the game's graphics (rle.mmp): its new graphics cannot be shown");
		return false;
	}
	WriteSmall(marker, key);
	LogI("content", "graphics: %s was made for this game's rle.mmp (checked in %.1f s)", folder.c_str(), (GetTickCount() - start) / 1000.0);
	return true;
}
}

bool RleActivateTail(const std::string &folder, const std::string &tailPath, uint64_t baseSize, const std::string &baseSha256)
{
	if (g_multi.load()) {
		LogW("content", "graphics: %s has a tail and the profile already serves several from windows: the tail of a ruleset is not added beside them", folder.c_str());
		return false;
	}
	if (RleRootTailActive()) {
		LogW("content", "graphics: %s has a tail and the profile already has the combined one of a package's root: only one tail at a time", folder.c_str());
		return false;
	}
	if (!TailMadeForThisGame(folder, tailPath, baseSize, baseSha256)) return false;
	uint64_t size = 0, time = 0;
	if (!FileInfo(tailPath, size, time)) return false;
	const DWORD start = GetTickCount();
	const TailView *view = ViewOf(tailPath, baseSize, size, time);
	if (!view) {
		LogE("content", "graphics: could not map %s (error %lu)", tailPath.c_str(), static_cast<unsigned long>(GetLastError()));
		SetProblem(folder, "Could not read the graphics file (rle.mmp.tail)");
		return false;
	}
	g_activeTail.store(view);
	LogI("content", "graphics: the tail of %s (%u MB) answers the game's sprites past the end of rle.mmp (%lu ms)", folder.c_str(), static_cast<unsigned>((size - kRleTailHeaderSize) >> 20),
		static_cast<unsigned long>(GetTickCount() - start));
	return true;
}

void RleDeactivateTail()
{
	if (g_activeTail.exchange(nullptr)) LogI("content", "graphics: no tail answers past the end of rle.mmp any more");
}

bool RleTailsInPlace()
{
	return g_getDataHooked;
}

bool RleMultiTailOn()
{
	return GetConfig().multiTail && g_getDataHooked;
}

bool RleMultiServes(const std::string &folder)
{
	std::lock_guard<std::mutex> lock(g_rleLock);
	return g_multiFolders.count(LowerPath(folder)) != 0;
}

bool RleTailsMayShare(const ModInfo &a, const ModLayer *la, const ModInfo &b, const ModLayer *lb)
{
	// Only package roots (the tail of a ruleset would need a window that does not move when the ruleset is switched), and not once a profile has shown that its tails cannot share.
	if (!RleMultiTailOn() || (la && la->rleTail) || (lb && lb->rleTail) || !a.rleTail || !b.rleTail) return false;
	std::lock_guard<std::mutex> lock(g_rleLock);
	return !g_multiFailed;
}

bool RleRootTailActive()
{
	std::lock_guard<std::mutex> lock(g_rleLock);
	return g_rootTail;
}

std::string RleMmpPath()
{
	{
		std::lock_guard<std::mutex> lock(g_rleLock);
		if (!g_rlePath.empty()) return g_rlePath;
	}
	return GameDir() + "\\rle.mmp";
}

uint64_t GameRleSize()
{
	static uint64_t size = 0;
	static bool known = false;
	if (!known) {
		uint64_t time = 0;
		known = FileInfo(GameDir() + "\\rle.mmp", size, time);
	}
	return size;
}

std::string RleProblemOf(const std::string &folder)
{
	std::lock_guard<std::mutex> lock(g_rleLock);
	const auto it = g_rleProblems.find(folder);
	return it == g_rleProblems.end() ? std::string() : it->second;
}

namespace {
struct TailProvider {
	std::string folder, tailDir;
	uint64_t rleBaseSize = 0;
	std::string rleBaseSha256;
	bool fromLayer = false;
	// Where its sprite descriptors can be: the package's root and the ruleset of it the profile mounts. dir on disk; loose: its loose files; paths: all its paths (the members of its paks too).
	struct Source {
		std::string dir;
		std::vector<std::string> loose, paths;
	};
	std::vector<Source> sources;
};

bool ReadFileAll(const std::string &path, std::string &out)
{
	HANDLE h = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	LARGE_INTEGER size;
	bool ok = GetFileSizeEx(h, &size) && size.QuadPart < (64 << 20);
	if (ok) {
		out.assign(static_cast<size_t>(size.QuadPart), '\0');
		DWORD got = 0;
		ok = ReadFile(h, &out[0], static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size();
	}
	CloseHandle(h);
	return ok;
}

bool IsMmpFile(const std::string &rel)
{
	return rel.size() > 4 && _stricmp(rel.c_str() + rel.size() - 4, ".mmp") == 0;
}

// [Mods] MultiTail=1 with two or more tails: each gets a window after the game's rle.mmp (RleWindowsPlan), in the order of the profile, and the first stays where it always was
// (its descriptors are not touched). Everything is checked before anything is published, so a profile that cannot share leaves the single-tail behaviour (the first tail,
// as the combined file) and the Content screen keeps its problem. Only package roots for now: the tail of a ruleset is switched in place and its window would move.
bool ActivateMulti(const std::vector<TailProvider> &providers)
{
	auto fail = [&](const std::string &folder, const char *problem, const std::string &why) {
		LogW("content", "graphics: the tails cannot share rle.mmp: %s: %s", folder.c_str(), why.c_str());
		if (problem) SetProblem(folder, problem);
		std::lock_guard<std::mutex> lock(g_rleLock);
		g_multiFailed = true;
		return false;
	};
	if (!g_getDataHooked) return fail(providers[0].folder, nullptr, "the hook of the sprite data is not installed");
	auto table = std::make_unique<MultiTable>();
	std::vector<uint64_t> lengths;
	for (const TailProvider &t : providers) {
		if (t.fromLayer) return fail(t.folder, nullptr, "the tail of a ruleset is not served with others yet");
		const std::string path = t.tailDir + "\\" + kRleTailFile;
		if (!TailMadeForThisGame(t.folder, path, t.rleBaseSize, t.rleBaseSha256)) return fail(t.folder, nullptr, "it was not made for this game's rle.mmp");
		uint64_t size = 0, time = 0;
		if (!FileInfo(path, size, time) || size < kRleTailHeaderSize) return fail(t.folder, "Could not read the graphics file (rle.mmp.tail)", "unreadable");
		const TailView *view = ViewOf(path, t.rleBaseSize, size, time);
		if (!view) return fail(t.folder, "Could not read the graphics file (rle.mmp.tail)", "it cannot be mapped");
		table->views.push_back(view);
		table->folders.push_back(t.folder);
		lengths.push_back(size - kRleTailHeaderSize);
	}
	table->baseSize = providers[0].rleBaseSize;
	table->answered.reset(new std::atomic<bool>[providers.size()]);
	for (size_t i = 0; i < providers.size(); i++) table->answered[i] = false;
	if (!RleWindowsPlan(table->baseSize, lengths, table->windows)) {
		return fail(providers.back().folder, "Its graphics cannot share rle.mmp with another pack's: together they do not fit in the 4 GB the game can address", "the windows do not fit below 4 GB");
	}
	// A descriptor inside a .pak is opened by the engine from the pak, where the DLL does not see its bytes: it cannot be moved.
	for (const TailProvider &t : providers) {
		for (const TailProvider::Source &src : t.sources) {
			const std::set<std::string> loose(src.loose.begin(), src.loose.end());
			for (const std::string &path : src.paths) {
				if (IsMmpFile(path) && !loose.count(path)) return fail(t.folder, "Its graphics cannot share rle.mmp with another pack's: it has sprite files (.rle.mmp) inside a .pak", path + " is in a pak");
			}
		}
	}
	// The sprite descriptors of every tail (loose .mmp files): all must be ones that can be moved. A name that two packs have with the same bytes must have the same graphics
	// at the offsets it says, because the DLL then cannot tell which of the two the engine opened (with other bytes it can: see ModsRleMoved).
	std::map<std::string, std::vector<Candidate>> relocations;
	std::map<std::string, std::vector<size_t>> owners;
	unsigned descriptors = 0, moved = 0;
	for (size_t i = 0; i < providers.size(); i++) {
		const int64_t delta = static_cast<int64_t>(table->windows[i].start - table->baseSize);
		for (const TailProvider::Source &src : providers[i].sources) for (const std::string &rel : src.loose) {
			if (!IsMmpFile(rel)) continue;
			std::string path = src.dir + "\\" + rel, bytes;
			std::replace(path.begin(), path.end(), '/', '\\');
			if (!ReadFileAll(path, bytes)) return fail(providers[i].folder, "Its graphics cannot share rle.mmp with another pack's: a sprite file (.rle.mmp) of it cannot be read", rel + " cannot be read");
			std::string copy = bytes;
			const RleRebase r = RleRebaseDescriptor(copy, table->baseSize, lengths[i], delta);
			if (r == RleRebase::kNot) continue;
			if (r == RleRebase::kDamaged) {
				return fail(providers[i].folder, "Its graphics cannot share rle.mmp with another pack's: a sprite file (.rle.mmp) of it is damaged or of a kind that cannot be moved", rel + " is damaged, points outside its tail or has a kind of image that is not known");
			}
			descriptors++;
			if (r == RleRebase::kRebased) moved++;
			const std::string key = LayerDiagKey(rel);
			std::vector<Candidate> &list = relocations[key];
			std::vector<RleCell> cells;
			RleDescriptorCells(bytes, cells);
			for (size_t j = 0; j < list.size(); j++) {
				if (list[j].bytes != bytes) continue;
				const size_t other = owners[key][j];
				for (const RleCell &c : cells) {
					if (c.offset < table->baseSize) continue;
					const uint64_t local = c.offset - table->baseSize;
					// (inside this pack's tail: RleRebaseDescriptor checked it; the other's tail may be shorter)
					if (local + c.size > lengths[other] ||
						memcmp(table->views[i]->bytes + kRleTailHeaderSize + local, table->views[other]->bytes + kRleTailHeaderSize + local, c.size) != 0) {
						return fail(providers[i].folder, "Its graphics cannot share rle.mmp with another pack's: it has a sprite file that another pack has too, with different graphics",
							rel + " is in " + providers[other].folder + " too, with the same offsets and other graphics");
					}
				}
			}
			list.push_back({bytes, delta, table->baseSize, lengths[i]});
			owners[key].push_back(i);
		}
	}
	for (auto it = relocations.begin(); it != relocations.end();) {
		bool any = false;
		for (const Candidate &c : it->second) any = any || c.delta != 0;
		it = any ? std::next(it) : relocations.erase(it);
	}
	const MultiTable *published = table.get();
	{
		std::lock_guard<std::mutex> lock(g_rleLock);
		g_relocations = std::move(relocations);
		g_relocWritten.clear();
		g_multiFolders.clear();
		for (const TailProvider &t : providers) g_multiFolders.insert(LowerPath(t.folder));
		g_rootTail = true; // a tail of a ruleset cannot be added beside them
	}
	g_multiKept.push_back(std::move(table));
	g_multi.store(published);
	uint64_t views = 0;
	for (size_t i = 0; i < providers.size(); i++) {
		views += lengths[i];
		LogI("content", "graphics: window %u is the tail of %s: bytes %u to %u of the game's sprite data, its descriptors move by %lld", static_cast<unsigned>(i),
			providers[i].folder.c_str(), static_cast<unsigned>(published->windows[i].start), static_cast<unsigned>(published->windows[i].start + lengths[i]),
			static_cast<long long>(published->windows[i].start - published->baseSize));
	}
	LogI("content", "graphics: %u tails share rle.mmp (%u MB of address space for their views, %u descriptors checked, %u of them moved)", static_cast<unsigned>(providers.size()),
		static_cast<unsigned>(views >> 20), descriptors, moved);
	return true;
}
}

void PrepareRleMmp(const ModProfile &p, const std::vector<ModInfo> &all)
{
	{
		std::lock_guard<std::mutex> lock(g_rleLock);
		g_rlePath.clear();
		g_rleProblems.clear();
		g_rootTail = false;
		g_relocations.clear();
		g_relocWritten.clear();
		g_multiFolders.clear();
		g_multiFailed = false;
	}
	g_activeTail.store(nullptr);
	g_multi.store(nullptr);
	// The first package with a tail provides it; the tail of a ruleset the profile mounts counts as its package's and goes first.
	std::vector<TailProvider> providers;
	for (const std::string &folder : p.mods) {
		for (const ModInfo &m : all) {
			if (_stricmp(m.folder.c_str(), folder.c_str()) != 0 || !m.forbidden.empty()) continue;
			if (std::any_of(providers.begin(), providers.end(), [&](const TailProvider &t) { return _stricmp(t.folder.c_str(), m.folder.c_str()) == 0; })) continue;
			const ModLayer *layer = ModsActiveLayer(p, m);
			if (layer && layer->rleTail && layer->rleTailError.empty()) {
				TailProvider t = {m.folder, ModsDir() + "\\" + m.folder + "\\" + layer->path, layer->rleBaseSize, layer->rleBaseSha256, true, {}};
				std::replace(t.tailDir.begin(), t.tailDir.end(), '/', '\\');
				providers.push_back(std::move(t));
			}
			else if (m.rleTail && m.rleTailError.empty()) {
				TailProvider t = {m.folder, ModsDir() + "\\" + m.folder, m.rleBaseSize, m.rleBaseSha256, false, {}};
				t.sources.push_back({t.tailDir, m.loosePaths, m.paths});
				// The ruleset of the package that the profile mounts has its descriptors for the same tail.
				if (layer) {
					std::string dir = t.tailDir + "\\" + layer->path;
					std::replace(dir.begin(), dir.end(), '/', '\\');
					std::vector<std::string> paths = layer->paths;
					for (const LayerPak &pak : layer->paks) paths.insert(paths.end(), pak.members.begin(), pak.members.end());
					t.sources.push_back({dir, layer->loosePaths, paths});
				}
				providers.push_back(std::move(t));
			}
		}
	}
	if (providers.empty()) return;
	if (providers.size() > 1 && GetConfig().multiTail && ActivateMulti(providers)) return;
	const TailProvider found = providers[0];
	// The tail of a ruleset is not put in the file the game maps: the DLL answers for it (see HookGetData), so the ruleset can be changed without restarting.
	if (found.fromLayer && g_getDataHooked) {
		RleActivateTail(found.folder, found.tailDir + "\\" + kRleTailFile, found.rleBaseSize, found.rleBaseSha256);
		return;
	}
	const TailProvider *provider = &found;
	const std::string base = GameDir() + "\\rle.mmp";
	const std::string tail = provider->tailDir + "\\" + kRleTailFile;
	RleCacheSource src;
	src.tailPath = tail;
	if (!FileInfo(base, src.baseSize, src.baseTime) || !FileInfo(tail, src.tailSize, src.tailTime)) {
		LogW("content", "graphics: rle.mmp or %s\\%s cannot be read", provider->folder.c_str(), kRleTailFile);
		return;
	}
	if (src.baseSize != provider->rleBaseSize) {
		LogW("content", "graphics: %s extends an rle.mmp of %u KB and the game's has %u KB", provider->folder.c_str(),
			static_cast<unsigned>(provider->rleBaseSize >> 10), static_cast<unsigned>(src.baseSize >> 10));
		SetProblem(provider->folder, "Made for another version of the game's graphics (rle.mmp): its new graphics cannot be shown");
		return;
	}
	const std::string dir = GameDir() + "\\imperivm-resurrected\\_cache";
	CreateDirectoryA((GameDir() + "\\imperivm-resurrected").c_str(), nullptr);
	CreateDirectoryA(dir.c_str(), nullptr);
	const std::string cache = dir + "\\rle.mmp", keyFile = cache + ".key";
	const std::string key = RleCacheKey(src);
	uint64_t cacheSize = 0, cacheTime = 0;
	if (ReadSmall(keyFile) == key && FileInfo(cache, cacheSize, cacheTime) && cacheSize == RleCombinedSize(src)) {
		std::lock_guard<std::mutex> lock(g_rleLock);
		g_rlePath = cache;
		g_rootTail = true;
		LogI("content", "graphics: rle.mmp extended by %s (already prepared)", provider->folder.c_str());
		return;
	}
	const DWORD start = GetTickCount();
	const std::string hash = HashFile(base);
	if (hash != provider->rleBaseSha256) {
		LogW("content", "graphics: %s extends another rle.mmp (sha256 %s, the game's is %s)", provider->folder.c_str(), provider->rleBaseSha256.c_str(),
			hash.empty() ? "unreadable" : hash.c_str());
		SetProblem(provider->folder, "Made for another version of the game's graphics (rle.mmp): its new graphics cannot be shown");
		return;
	}
	DeleteFileA(keyFile.c_str());
	if (!BuildCombined(base, tail, cache)) {
		LogE("content", "graphics: could not write %s (error %lu)", cache.c_str(), GetLastError());
		SetProblem(provider->folder, "Could not prepare the graphics file (rle.mmp): check the free disk space");
		return;
	}
	WriteSmall(keyFile, key);
	std::lock_guard<std::mutex> lock(g_rleLock);
	g_rlePath = cache;
	g_rootTail = true;
	LogI("content", "graphics: rle.mmp extended with %u MB from %s (%.1f s)",
		static_cast<unsigned>((src.tailSize - kRleTailHeaderSize) >> 20), provider->folder.c_str(), (GetTickCount() - start) / 1000.0);
}

void InstallRleHook()
{
	void *target = reinterpret_cast<void *>(addr::kOpenMappedFileSource);
	void *getData = reinterpret_cast<void *>(addr::kMappedFileSourceGetData);
	if (HookCreate(target, reinterpret_cast<void *>(&HookOpenMapped), reinterpret_cast<void **>(&g_origOpenMapped)) == MH_OK &&
		HookEnable(target) == MH_OK) {
		LogD("content", "graphics: ready to extend rle.mmp");
		// Without this hook a ruleset's tail cannot be served: the tail of a ruleset then needs the restart (ModsRuleTailsInPlace).
		g_getDataHooked = HookCreate(getData, reinterpret_cast<void *>(&HookGetData), reinterpret_cast<void **>(&g_origGetData)) == MH_OK && HookEnable(getData) == MH_OK;
		if (!g_getDataHooked) LogW("content", "graphics: could not hook the sprite data of rle.mmp; the tail of a ruleset is mounted as a package's");
	}
	else {
		LogE("content", "graphics: could not hook the opening of rle.mmp; content packs cannot add graphics to it");
	}
}
}

bool ModsRleMovesFile(const std::string &rel)
{
	if (!g_multi.load()) return false;
	std::lock_guard<std::mutex> lock(g_rleLock);
	return g_relocations.count(LayerDiagKey(rel)) != 0;
}

std::string ModsRleMoved(const std::string &rel, const std::string &served)
{
	const std::string key = LayerDiagKey(rel);
	mods_impl::Candidate match;
	{
		std::lock_guard<std::mutex> lock(g_rleLock);
		const auto it = g_relocations.find(key);
		if (it == g_relocations.end()) return "";
		bool found = false;
		for (const mods_impl::Candidate &c : it->second) {
			if (c.bytes == served) {
				match = c;
				found = true;
				break;
			}
		}
		// Not one of the tails' files (the game's own, or another pack's that has no tail): as it is.
		if (!found || match.delta == 0) return "";
	}
	std::string moved = served;
	if (RleRebaseDescriptor(moved, match.baseSize, match.tailLength, match.delta) != RleRebase::kRebased) return "";
	// One folder per move: two packs can have a file of the same name, and a copy is never written again once the game may have it open.
	const std::string vfsPath = "imperivm-resurrected/_cache/rle/" + std::to_string(match.delta) + "/" + key;
	std::string disk = GameDir() + "\\" + vfsPath;
	std::replace(disk.begin(), disk.end(), '/', '\\');
	std::lock_guard<std::mutex> lock(g_rleLock);
	if (!g_relocWritten.count(disk)) {
		for (size_t i = GameDir().size() + 1; i < disk.size(); i++) {
			if (disk[i] == '\\') CreateDirectoryA(disk.substr(0, i).c_str(), nullptr);
		}
		if (!WriteSmall(disk, moved)) {
			LogW("content", "graphics: could not write %s; the sprite file is used as it is", disk.c_str());
			return "";
		}
		if (g_relocWritten.empty()) LogI("content", "graphics: the first sprite file with its offsets moved (by %lld): %s", static_cast<long long>(match.delta), key.c_str());
		g_relocWritten.insert(disk);
	}
	return vfsPath;
}

std::string ModsRleMmpPath() { return mods_impl::RleMmpPath(); }
