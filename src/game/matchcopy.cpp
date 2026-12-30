// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/matchcopy.h"

#include <windows.h>

#include <cstring>
#include <utility>

#include "addr/engine.h"
#include "addr/net.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/exactstate.h"
#include "core/json.h"
#include "core/log.h"
#include "core/winpath.h"
#include "game/exactsave.h"
#include "game/gamestats.h"
#include "mods/modvars.h"

namespace {
const size_t kGameTick = 0x1258, kWindowFrom = 0x125c, kWindowTo = 0x1260;
const size_t kReplayPlayed = 0x44e4, kReplayEnd = 0x44e8, kBucketsBegin = 0x44f0, kBucketsEnd = 0x44f4;
const size_t kBucketSize = 0xf8;
const uint32_t kMagic = 0x504f434d;

template <class T> T &At(void *p, size_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
void **Vt(void *obj) { return *reinterpret_cast<void ***>(obj); }
uint8_t *Game() { return *reinterpret_cast<uint8_t **>(addr::kGame); }

std::string g_stagedPath, g_stagedDisk, g_stagedState;
const char kSideFile[] = ".mods.json";
const char kLastSettings[] = "\\profiles\\lastsettings.usr";

uint32_t BucketsIn(uint8_t *game)
{
	const uint8_t *begin = At<uint8_t *>(game, kBucketsBegin);
	return begin ? static_cast<uint32_t>((At<uint8_t *>(game, kBucketsEnd) - begin) / kBucketSize) : 0;
}

// A file of the game (CFile) that keeps what is written to it. The save stream calls nothing but Write.
struct MemoryFile {
	void **vtable;
	std::string *out;
	bool full;
};

void Grow(MemoryFile *file, const void *data, unsigned size)
{
	try {
		file->out->append(static_cast<const char *>(data), size);
	}
	catch (...) {
		file->full = true;
	}
}

void *__fastcall WriteToMemory(MemoryFile *file, void *, const void *data, unsigned size, unsigned *done)
{
	Grow(file, data, size);
	*done = file->full ? 0 : size;
	return nullptr;
}

bool SaveToMemory(MemoryFile *file)
{
	void *stream = nullptr;
	bool ok = false;
	const unsigned version = *reinterpret_cast<unsigned *>(addr::kPersistVersion);
	__try {
		stream = reinterpret_cast<void *(__cdecl *)(unsigned)>(addr::kOperatorNew)(0x3c);
		reinterpret_cast<void *(__fastcall *)(void *, void *, int)>(addr::kSaveStreamCtor)(stream, nullptr, 1);
		At<MemoryFile *>(stream, 8) = file;
		At<int>(stream, 0xc) = 0;
		reinterpret_cast<void(__fastcall *)(void *, void *, void *)>(addr::kPersistSavedGame)(nullptr, nullptr, stream);
		reinterpret_cast<void(__fastcall *)(void *)>(Vt(stream)[0xc / 4])(stream);
		ok = !file->full;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	if (stream) {
		__try {
			reinterpret_cast<void(__fastcall *)(void *, void *, int)>(Vt(stream)[0])(stream, nullptr, 1);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}
	*reinterpret_cast<unsigned *>(addr::kPersistVersion) = version;
	return ok;
}

bool ReadAll(const std::string &path, std::string &data)
{
	FILE *f = nullptr;
	if (fopen_s(&f, path.c_str(), "rb") != 0 || !f) return false;
	char part[4096];
	for (size_t got; (got = fread(part, 1, sizeof(part), f)) > 0;) data.append(part, got);
	return fclose(f) == 0;
}

bool WriteAll(const std::string &path, const std::string &data)
{
	FILE *f = nullptr;
	if (fopen_s(&f, path.c_str(), "wb") != 0 || !f) return false;
	const size_t put = data.empty() ? 0 : fwrite(data.data(), 1, data.size(), f);
	return fclose(f) == 0 && put == data.size();
}

// As LoadReplayFile leaves the game: a replay, seen whole from the observer's place.
void WatchAsReplay(uint8_t *game)
{
	const int kObserver = 9;
	uint8_t *settings = *reinterpret_cast<uint8_t **>(addr::kGameSettings);
	At<int>(settings, 0xdc4) = 1;
	reinterpret_cast<void(__fastcall *)(void *)>(addr::kHideFogAndRefresh)(game);
	uint8_t *observer = game + 0x12cc + kObserver * 800;
	At<int>(observer, 0x7c) = At<int>(At<uint8_t *>(game, 0x12c8), 0x7c);
	reinterpret_cast<void(__fastcall *)(void *, void *, int)>(addr::kSetCurrentPlayer)(game, nullptr, kObserver);
	At<int>(observer, 100) = 1;
	for (int i = 0; i < 8; i++) {
		reinterpret_cast<void(__fastcall *)(void *, void *, void *, int, int)>(addr::kPlayerSetRelation)(game + 0x12cc + i * 800, nullptr, observer, 0x35, 1);
	}
}

// The orders the players had given and nobody had carried out yet: a replay takes them from its record.
void ForgetWaitingOrders(uint8_t *game)
{
	uint8_t *waiting = game + 0x1054 + 0xf4;
	reinterpret_cast<void(__fastcall *)(void *)>(addr::kCmdQueueSetDtor)(waiting);
	reinterpret_cast<void(__fastcall *)(void *)>(addr::kCmdQueueSetCtor)(waiting);
}
}

bool MatchCopyTake(MatchCopy &out)
{
	out = MatchCopy();
	uint8_t *game = Game();
	if (!game || !*reinterpret_cast<void **>(addr::kMap)) return false;
	const DWORD start = GetTickCount();
	static void *vtable[16] = {};
	vtable[0x14 / 4] = reinterpret_cast<void *>(&WriteToMemory);
	MemoryFile file = {vtable, &out.game, false};
	if (!SaveToMemory(&file) || out.game.empty()) {
		LogW("game", "copy of the match: the game could not be saved");
		return false;
	}
	out.tick = At<uint32_t>(game, kGameTick);
	out.buckets = BucketsIn(game);
	out.state = ExactSaveTake();
	if (ModVarsCount() > 0) out.variables = ModVarsToJson().Dump();
	out.history = GameStatsBytes();
	LogD("game", "copy of the match: tick %u, %u KB in %lu ms", out.tick, static_cast<unsigned>(out.game.size() / 1024), GetTickCount() - start);
	return true;
}

std::string MatchCopyPack(const MatchCopy &copy)
{
	std::string out;
	exactstate::Put(out, kMagic);
	exactstate::Put(out, copy.tick);
	exactstate::Put(out, copy.buckets);
	for (const std::string *part : {&copy.game, &copy.state, &copy.variables, &copy.history}) {
		exactstate::Put(out, static_cast<uint32_t>(part->size()));
		out += *part;
	}
	return out;
}

bool MatchCopyUnpack(const std::string &data, MatchCopy &out)
{
	out = MatchCopy();
	size_t at = 0;
	uint32_t magic = 0;
	if (!exactstate::Get(data, at, magic) || magic != kMagic || !exactstate::Get(data, at, out.tick) || !exactstate::Get(data, at, out.buckets)) return false;
	for (std::string *part : {&out.game, &out.state, &out.variables, &out.history}) {
		uint32_t size = 0;
		if (!exactstate::Get(data, at, size) || size > data.size() - at) return false;
		part->assign(data, at, size);
		at += size;
	}
	return at == data.size() && !out.game.empty();
}

bool MatchCopyStage(const std::string &vfsPath, const std::string &diskPath, const MatchCopy &copy)
{
	g_stagedPath.clear();
	Json side = Json::MakeObject(), variables;
	if (!copy.variables.empty() && Json::Parse(copy.variables, variables)) side.Set("variables", variables);
	if (!WriteAll(diskPath, copy.game) || !WriteAll(diskPath + kSideFile, side.Dump())) return false;
	GameStatsWriteBytes(diskPath, copy.history);
	g_stagedPath = vfsPath;
	g_stagedDisk = diskPath;
	g_stagedState = copy.state;
	return true;
}

bool MatchCopyLoad(const char *vfsPath, void *&error)
{
	if (!vfsPath || g_stagedPath.empty() || g_stagedPath != vfsPath) return false;
	g_stagedPath.clear();
	const std::string state = std::exchange(g_stagedState, {});
	const DWORD start = GetTickCount();
	// A save brings the settings of the last game set up by who saved it.
	const std::string lastSettings = winpath::GameDir() + kLastSettings;
	std::string mine;
	const bool had = ReadAll(lastSettings, mine);
	ModVarsPendingFromSave(vfsPath);
	error = reinterpret_cast<void *(__cdecl *)(const char *)>(addr::kLoadGameFromFile)(vfsPath);
	if (had) WriteAll(lastSettings, mine);
	for (const std::string &file : {g_stagedDisk, g_stagedDisk + kSideFile}) DeleteFileA(file.c_str());
	GameStatsWriteBytes(g_stagedDisk, {});
	uint8_t *game = Game();
	if (error || !game) {
		LogW("game", "copy of the match: the game could not load it");
		return true;
	}
	WatchAsReplay(game);
	ForgetWaitingOrders(game);
	ExactSavePut(state);
	// The ticks the clock is running: they may be others when the match was being caught up with.
	const uint32_t window = At<uint32_t>(game, kWindowTo) - At<uint32_t>(game, kWindowFrom);
	At<uint32_t>(game, kWindowFrom) = At<uint32_t>(game, kGameTick);
	At<uint32_t>(game, kWindowTo) = At<uint32_t>(game, kGameTick) + window;
	// The save says the replay ends where it was taken.
	At<uint32_t>(game, kReplayEnd) = 0x7fffffff;
	LogI("game", "copy of the match: loaded at tick %u, %u of %u orders played, in %lu ms", At<uint32_t>(game, kGameTick), At<uint32_t>(game, kReplayPlayed), BucketsIn(game), GetTickCount() - start);
	return true;
}
