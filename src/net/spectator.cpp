// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>
#include <map>
#include <atomic>
#include <cstring>

#include "MinHook.h"
#include "hooks/hookcount.h"
#include "hooks/gamestate.h"
#include "hooks/audio.h"
#include "game/civs.h"
#include "game/gamehook.h"
#include "game/loadneeded.h"
#include "game/controls.h"
#include "game/tickparts.h"
#include "net/spectator.h"
#include "net/spectatorbatch.h"
#include "net/spectatoroutbox.h"
#include "net/spectatorpov.h"
#include "core/leagueseats.h"
#include "core/buildid.h"
#include "core/log.h"
#include "core/perfstats.h"
#include "core/seekplan.h"
#include "core/simrounding.h"
#include "mods/savelib.h"
#include "mods/modoptions.h"
#include "net/rejoin.h"
#include "net/sharemsg.h"
#include "net/steamnet.h"
#include "i18n/tr.h"
#include "addr/engine.h"
#include "addr/state.h"
#include "addr/net.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "core/uiport.h"
#include "core/version.h"
#include "game/cmdcheck.h"
#include "game/gamelayout.h"
#include "game/loadcurtain.h"
#include "game/matchshelf.h"
#include "game/matchtick.h"
#include "game/povzoom.h"
#include "game/povfog.h"
#include "game/worldcam.h"
#include "game/worldzoom.h"

namespace {
const unsigned kMagic = 0x76787367;

const size_t kBucketSize = 0xf8;
const size_t kBucketHashes = 0xc8;
const int kBucketHashCount = 8;
const size_t kBucketTick = 0xf0;
const size_t kGameTick = 0x1258;
const size_t kGameSpeed = 0x1244;
const size_t kReplayData = 0x44e4;
const size_t kReplayEnd = 0x44e8;
const size_t kBucketsVec = 0x44ec, kBucketsBegin = 0x44f0, kBucketsEnd = 0x44f4;
const size_t kWindowFrom = 0x24, kWindowTo = 0x28;

typedef int(__cdecl *IsDemo_t)();
typedef void *(__cdecl *OperatorNew_t)(unsigned size);
typedef void *(__fastcall *Ctor1_t)(void *obj, void *edx, int arg);
typedef void(__fastcall *ThisOnly_t)(void *obj);
typedef void(__fastcall *ThisArg_t)(void *obj, void *edx, void *arg);
typedef void(__fastcall *ThisInt_t)(void *obj, void *edx, int arg);
typedef int(__fastcall *StreamOpen_t)(void *stream, void *edx, const char *path);
typedef int(__fastcall *StreamInt_t)(void *stream, void *edx, void *value, const char *name);
typedef void(__fastcall *RunTicks_t)(void *timer, void *edx, unsigned target);
typedef void *(__fastcall *Assign_t)(void *self, void *edx, const char *text, unsigned len);

RunTicks_t g_origRunTicks = nullptr;
char g_ini[MAX_PATH];

void **Vt(void *obj) { return *reinterpret_cast<void ***>(obj); }
uint8_t *Game() { return *reinterpret_cast<uint8_t **>(addr::kGame); }
template <class T> T &At(void *p, size_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
bool IsDemo() { return reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)() != 0; }

bool GamePaused(uint8_t *game)
{
	__try {
		return reinterpret_cast<int(__fastcall *)(void *)>(Vt(game)[22])(game) != 0;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void QuitToMenu()
{
	reinterpret_cast<void(__cdecl *)()>(addr::kRequestQuitToMenu)();
}

size_t BucketCount(uint8_t *game)
{
	uint8_t *b = At<uint8_t *>(game, kBucketsBegin), *e = At<uint8_t *>(game, kBucketsEnd);
	return b ? static_cast<size_t>(e - b) / kBucketSize : 0;
}

uint32_t BucketTickAt(uint8_t *game, size_t i) { return At<uint32_t>(At<uint8_t *>(game, kBucketsBegin) + i * kBucketSize, kBucketTick); }

std::string GameDir()
{
	char path[MAX_PATH];
	GetModuleFileNameA(nullptr, path, MAX_PATH);
	std::string p = path;
	return p.substr(0, p.find_last_of('\\'));
}

std::string Profile()
{
	static std::string cached;
	static DWORD at = 0;
	if (!at || GetTickCount() - at > 5000) {
		cached = SaveLibActiveProfile();
		at = GetTickCount() | 1;
	}
	return cached;
}

std::string ScratchVfs(const std::string &name)
{
	const std::string profile = Profile();
	return "Profiles/" + (profile.empty() ? std::string() : profile + "/") + "Spectator/" + name;
}

std::string DiskOf(const std::string &vfs)
{
	std::string d = GameDir() + "\\" + vfs;
	std::replace(d.begin(), d.end(), '/', '\\');
	return d;
}

void EnsureScratchDir()
{
	const std::string profile = Profile();
	std::string dir = GameDir() + "\\Profiles";
	CreateDirectoryA(dir.c_str(), nullptr);
	if (!profile.empty()) {
		dir += "\\" + profile;
		CreateDirectoryA(dir.c_str(), nullptr);
	}
	dir += "\\Spectator";
	CreateDirectoryA(dir.c_str(), nullptr);
}

bool ReadAll(const std::string &path, std::string &out)
{
	FILE *f = nullptr;
	if (fopen_s(&f, path.c_str(), "rb") != 0 || !f) return false;
	fseek(f, 0, SEEK_END);
	const long size = ftell(f);
	fseek(f, 0, SEEK_SET);
	out.resize(size > 0 ? static_cast<size_t>(size) : 0);
	const size_t got = out.empty() ? 0 : fread(&out[0], 1, out.size(), f);
	fclose(f);
	return got == out.size();
}

bool WriteAll(const std::string &path, const std::string &data)
{
	FILE *f = nullptr;
	if (fopen_s(&f, path.c_str(), "wb") != 0 || !f) return false;
	const size_t put = data.empty() ? 0 : fwrite(data.data(), 1, data.size(), f);
	return fclose(f) == 0 && put == data.size();
}

void Put32(std::string &s, uint32_t v) { s.append(reinterpret_cast<const char *>(&v), 4); }

bool StreamWrite(const char *path, uint8_t *game, size_t first, size_t last, bool header)
{
	void *stream = nullptr;
	bool ok = false;
	const unsigned oldVersion = *reinterpret_cast<unsigned *>(addr::kPersistVersion);
	__try {
		uint32_t fake[7];
		memcpy(fake, game + kReplayData, sizeof(fake));
		uint8_t *vec = At<uint8_t *>(game, kBucketsBegin);
		fake[3] = reinterpret_cast<uint32_t>(vec ? vec + first * kBucketSize : nullptr);
		fake[4] = reinterpret_cast<uint32_t>(vec ? vec + last * kBucketSize : nullptr);
		fake[5] = fake[4];
		*reinterpret_cast<unsigned *>(addr::kPersistVersion) = *reinterpret_cast<unsigned *>(addr::kPersistVersionSrc);
		stream = reinterpret_cast<OperatorNew_t>(addr::kOperatorNew)(0x3c);
		reinterpret_cast<Ctor1_t>(addr::kSaveStreamCtor)(stream, nullptr, 1);
		reinterpret_cast<StreamOpen_t>(Vt(stream)[0x8 / 4])(stream, nullptr, path);
		if (header) {
			unsigned magic = kMagic;
			reinterpret_cast<StreamInt_t>(Vt(stream)[0x44 / 4])(stream, nullptr, &magic, "magic");
			reinterpret_cast<StreamInt_t>(Vt(stream)[0x44 / 4])(stream, nullptr, reinterpret_cast<void *>(addr::kNetProtocol), "build");
			int type = 4;
			reinterpret_cast<StreamInt_t>(Vt(stream)[0x4c / 4])(stream, nullptr, &type, "gametype");
			reinterpret_cast<ThisArg_t>(addr::kReplaySettings)(fake, nullptr, stream);
		}
		reinterpret_cast<ThisArg_t>(addr::kReplaySerialize)(fake, nullptr, stream);
		reinterpret_cast<ThisOnly_t>(Vt(stream)[0xc / 4])(stream);
		ok = true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	if (stream) {
		__try {
			reinterpret_cast<ThisInt_t>(Vt(stream)[0])(stream, nullptr, 1);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}
	*reinterpret_cast<unsigned *>(addr::kPersistVersion) = oldVersion;
	return ok;
}

int StreamAppend(const char *path, uint8_t *game, uint32_t *ticks, int maxTicks)
{
	void *stream = nullptr;
	uint32_t tmp[7];
	int count = -1;
	const unsigned oldVersion = *reinterpret_cast<unsigned *>(addr::kPersistVersion);
	reinterpret_cast<ThisOnly_t>(addr::kReplayCtor)(tmp);
	__try {
		*reinterpret_cast<unsigned *>(addr::kPersistVersion) = *reinterpret_cast<unsigned *>(addr::kPersistVersionSrc);
		stream = reinterpret_cast<OperatorNew_t>(addr::kOperatorNew)(0x40);
		reinterpret_cast<Ctor1_t>(addr::kStreamLoadCtor)(stream, nullptr, 1);
		reinterpret_cast<StreamOpen_t>(Vt(stream)[0x8 / 4])(stream, nullptr, path);
		reinterpret_cast<ThisArg_t>(addr::kReplaySerialize)(tmp, nullptr, stream);
		const int n = tmp[3] ? static_cast<int>((tmp[4] - tmp[3]) / kBucketSize) : 0;
		for (int i = 0; i < n; i++) {
			uint8_t *bucket = reinterpret_cast<uint8_t *>(tmp[3]) + i * kBucketSize;
			if (i < maxTicks) ticks[i] = *reinterpret_cast<uint32_t *>(bucket + kBucketTick);
			if (game) reinterpret_cast<ThisArg_t>(addr::kBucketPush)(game + kBucketsVec, nullptr, bucket);
		}
		count = n;
		reinterpret_cast<ThisOnly_t>(Vt(stream)[0xc / 4])(stream);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		count = -1;
	}
	if (stream) {
		__try {
			reinterpret_cast<ThisInt_t>(Vt(stream)[0])(stream, nullptr, 1);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}
	__try {
		reinterpret_cast<ThisOnly_t>(addr::kReplayDtor)(tmp);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
	}
	*reinterpret_cast<unsigned *>(addr::kPersistVersion) = oldVersion;
	return count;
}

const DWORD kResendWaitMs = 6000;
// The cover over a catch-up only gives up when the game stops getting closer to live: a long game
// on a slow computer can take minutes and must not be shown fast-forwarding.
const DWORD kCoverStallMs = 30000;
const DWORD kCoverMaxMs = 10 * 60 * 1000;
const size_t kChunk = 48 * 1024;
const char kRestFile[] = "rest.tmp";
// With no part of the copy asked for in this long, the jump goes on without it.
const DWORD kAskCopyMs = 8000;
const size_t kCaptureChunk = 128;
const uint32_t kRecordMs = 500;
const DWORD kCopyAgainMs = 2000;
// The size of a snapshot comes from the host: reserving more than this up front could throw out of the game's frame.
const size_t kSnapReserveMax = 64 * 1024 * 1024;
const double kStartBufferMs = 2000;

struct Msg {
	uint64_t peer;
	uint8_t type;
	std::string data;
};
std::mutex g_mx;
std::deque<Msg> g_queue;
struct IncomingPov {
	int number;
	std::string wire;
};
std::deque<IncomingPov> g_povQueue;

void Send(uint64_t peer, uint8_t type, const std::string &data = std::string()) { SteamSpectatorSend(peer, type, data); }

SpectatorOutbox g_outbox;
void HostSend(uint64_t peer, uint8_t type, const std::string &data = std::string()) { g_outbox.Add(peer, type, data, SteamSpectatorSend); }

// A player's camera at a time of the match, for the spectators who follow that player.
struct CamSample {
	uint32_t clock = 0;
	int32_t x = 0, y = 0;
	uint32_t player = 0;
	// In thousandths; 0 while the player has the game's own view, and from a version that does not send it.
	uint32_t zoom = 0;
};
const uint32_t kMostZoom = 64000;
const size_t kCamsMax = 400000;
const size_t kCamsPerMsg = 300;
// A spectator who joins gets the cameras of the last minute before what they will see first.
const uint32_t kCamsBackMs = 60000;
std::mutex g_camMx;
std::atomic<uint32_t> g_cameraClock{0};

struct Client {
	uint64_t id = 0;
	int state = 0;
	size_t next = 0;
	size_t camNext = 0;
	size_t povNext[spectatorpov::kPlayers] = {};
	uint32_t nextBucket = 0;
	DWORD lastSend = 0, since = 0, lastWait = 0, copyAsked = 0, copySent = 0;
	bool seen = false;
	// To start again from a copy of the match as it is since the players loaded it again.
	bool renew = false;
};
struct Host {
	bool armed = false;
	uint8_t *game = nullptr;
	std::vector<SpectatorRecord> recs;
	std::vector<CamSample> cams;
	size_t captured = 0;
	SpectatorPace pace;
	std::map<uint64_t, Client> clients;
	uint32_t lastClock = 0;
	uint32_t visible = 0;
	bool decided = false;
	uint64_t match = 0;
	spectatorpov::Timeline pov[spectatorpov::kPlayers];
	DWORD armedAt = 0;
	bool copyWanted = false;
	// The players are loading the match again, for one who comes back or to repair it: the broadcast waits for them.
	bool reloading = false, gone = false;
	uint32_t renewFrom = 0;
} g_h;
// Copies of the match being played, for whoever starts watching, and of the one being watched, to go back. Never destroyed: at the exit of the
// game the thread that compresses is gone and waiting for it would not end.
// Whoever plays pays for each one with a stop of a few ms; whoever watches does not notice, and jumps from them.
MatchShelf &g_hostShelf = *new MatchShelf(60000, 180000, 45), &g_watchShelf = *new MatchShelf(30000, 60000, 90);
// With no delay, a spectator gets a copy no older than this.
const uint32_t kFreshCopyMs = 20000;
const DWORD kCopyWaitMs = 3000;
std::atomic<int> g_clientCount{0};

bool BuildFile(uint8_t *game, size_t first, size_t last, bool header, std::string &out)
{
	EnsureScratchDir();
	const std::string vfs = ScratchVfs("host.tmp");
	DeleteFileA(DiskOf(vfs).c_str());
	if (!StreamWrite(vfs.c_str(), game, first, last, header)) return false;
	const bool ok = ReadAll(DiskOf(vfs), out) && !out.empty();
	DeleteFileA(DiskOf(vfs).c_str());
	return ok;
}

void HostSendPov(Client &c, uint32_t visible, bool flush);
void HostSendTicks(Client &c, uint32_t V, bool force, bool all = false);
void HostSendCams(Client &c, uint32_t visible, bool flush, bool last);

void HostSendSnapshot(Client &c, uint8_t *game, uint32_t V, uint32_t clock)
{
	SpectatorBatch batch = PlanSpectatorBatch(g_h.recs, 0, V, SpectatorBatchKind::Snapshot);
	size_t nb = batch.end ? g_h.recs[batch.end - 1].first + g_h.recs[batch.end - 1].count : g_h.recs.empty() ? g_h.captured : g_h.recs[0].first;
	V = batch.clock;
	uint32_t at = 0, played = 0, start = V;
	bool ready = false, copy = false;
	std::string file;
	if (g_hostShelf.Newest(V, at, played, ready) && ready) {
		size_t next = 0;
		while (next < g_h.recs.size() && g_h.recs[next].first < played) next++;
		const bool whole = next < g_h.recs.size() ? g_h.recs[next].first == played : g_h.captured == played;
		if (whole) file = g_hostShelf.Packed(at);
		if (!file.empty()) {
			copy = true;
			batch.end = next;
			nb = played;
			start = at;
		}
	}
	if (!copy && !BuildFile(game, 0, nb, true, file)) {
		LogW("spectator", "could not prepare the header for %llu", c.id);
		HostSend(c.id, kSpNo, "This game cannot be broadcast.");
		c.state = -1;
		return;
	}
	HostSend(c.id, kSpSnapBegin, SpectatorSnapshotBegin(static_cast<uint32_t>(file.size()), static_cast<uint32_t>(nb),
		start, clock, (ModRulesActive() & kRuleFreeAttach) != 0, copy));
	for (size_t p = 0; p < file.size(); p += kChunk) HostSend(c.id, kSpSnapData, file.substr(p, kChunk));
	HostSend(c.id, kSpSnapEnd);
	c.next = batch.end;
	c.nextBucket = static_cast<uint32_t>(nb);
	c.state = 2;
	for (unsigned i = 0; i < spectatorpov::kPlayers; ++i) c.povNext[i] = g_h.pov[i].StartAt(V);
	{
		std::lock_guard<std::mutex> lock(g_camMx);
		c.camNext = 0;
		while (c.camNext < g_h.cams.size() && g_h.cams[c.camNext].clock + kCamsBackMs < V) c.camNext++;
	}
	HostSendCams(c, V, true, false);
	HostSendPov(c, V, true);
	c.lastSend = GetTickCount();
	for (size_t sent = c.next; copy; sent = c.next) {
		HostSendTicks(c, V, true);
		if (c.next == sent) break;
	}
	LogI("spectator", "%s sent to %llu (%u bytes, %u buckets, tick %u of %u)", copy ? "copy of the match" : "match from its start", c.id,
		static_cast<unsigned>(file.size()), static_cast<unsigned>(nb), start, V);
}

// The cameras that arrived since the last ones sent to this spectator. An older viewer ignores the message.
void HostSendCams(Client &c, uint32_t visible, bool flush, bool last)
{
	do {
		std::string data(sizeof(uint32_t), '\0'), zooms;
		uint32_t count = 0;
		{
			std::lock_guard<std::mutex> lock(g_camMx);
			count = spectatorpov::CameraBatch(g_h.cams, c.camNext, visible, last, kCamsPerMsg, [&](const CamSample &s) {
				Put32(data, s.clock);
				Put32(data, s.player);
				Put32(data, static_cast<uint32_t>(s.x));
				Put32(data, static_cast<uint32_t>(s.y));
				Put32(zooms, s.zoom);
			});
		}
		if (!count) return;
		std::memcpy(data.data(), &count, sizeof(count));
		// The zooms go after all of them, where an older viewer does not look.
		HostSend(c.id, kSpCams, data + zooms);
	} while (flush);
}

void HostSendPov(Client &c, uint32_t visible, bool flush)
{
	for (unsigned i = 0; i < spectatorpov::kPlayers; ++i) {
		do {
			const auto data = spectatorpov::Batch(g_h.pov[i], i, c.povNext[i], visible);
			if (data.empty()) break;
			HostSend(c.id, kSpPov, data);
		} while (flush);
	}
}

void HostSendTicks(Client &c, uint32_t V, bool force, bool all)
{
	const SpectatorBatch batch = PlanSpectatorBatch(g_h.recs, c.next, V, all ? SpectatorBatchKind::FinalTicks : SpectatorBatchKind::Ticks);
	const size_t last = batch.end;
	const DWORD now = GetTickCount();
	if (last == c.next && !force && now - c.lastSend < 250) return;
	std::string data;
	Put32(data, batch.clock);
	Put32(data, c.nextBucket);
	Put32(data, static_cast<uint32_t>(last - c.next));
	uint8_t *hostGame = all ? nullptr : g_h.game;
	Put32(data, hostGame ? At<uint32_t>(hostGame, kGameSpeed) : 0);
	Put32(data, hostGame && GamePaused(hostGame) ? 1u : 0u);
	for (size_t i = c.next; i < last; i++) {
		Put32(data, static_cast<uint32_t>(g_h.recs[i].bytes.size()));
		data += g_h.recs[i].bytes;
	}
	const uint32_t povClock = spectatorpov::VisibleClock(batch.clock, all, g_h.decided, g_h.visible);
	HostSendCams(c, povClock, all, all && last == g_h.recs.size());
	HostSendPov(c, povClock, all);
	HostSend(c.id, kSpTicks, data);
	if (last > c.next) c.nextBucket = g_h.recs[last - 1].first + g_h.recs[last - 1].count;
	c.next = last;
	c.lastSend = now;
}
void HostFinish()
{
	for (auto &kv : g_h.clients) {
		Client &c = kv.second;
		if (c.state == 2) {
			do HostSendTicks(c, g_h.lastClock, true, true);
			while (c.next < g_h.recs.size());
			std::string end;
			Put32(end, g_h.lastClock);
			Put32(end, c.nextBucket);
			HostSend(c.id, kSpEnd, end);
		}
	}
	g_outbox.Flush(SteamSpectatorSend);
	LogI("spectator", "the game ended; %u buckets, %u spectators", static_cast<unsigned>(g_h.captured), static_cast<unsigned>(g_h.clients.size()));
	{
		std::lock_guard<std::mutex> lock(g_camMx);
		g_h.cams.clear();
		g_h.armed = false;
	}
	for (auto &timeline : g_h.pov) timeline = {};
	g_h.decided = false;
	g_h.match = 0;
	g_h.game = nullptr;
	g_h.recs.clear();
	g_h.captured = 0;
	g_h.reloading = g_h.gone = false;
	g_hostShelf.Clear();
	for (auto &kv : g_h.clients) kv.second.state = 0;
}

// The match the players loaded again is the one being broadcast. The spectators did not load it: they go on with its orders until there is a
// copy of it from after that, so that nothing they had differently lasts.
void HostGoOn(uint8_t *game)
{
	g_h.reloading = g_h.gone = false;
	g_h.game = game;
	g_h.match = static_cast<uint64_t>(SteamGameStartedAtMs());
	const bool goesOn = SpectatorHistoryGoesOn(g_h.recs, g_h.captured, BucketCount(game), [game](size_t i) { return BucketTickAt(game, i); });
	LogI("spectator", "the match was loaded again at tick %u (%u buckets, %u copied, %u spectators); the broadcast %s", At<uint32_t>(game, kGameTick),
		static_cast<unsigned>(BucketCount(game)), static_cast<unsigned>(g_h.captured), static_cast<unsigned>(g_h.clients.size()), goesOn ? "goes on" : "starts again");
	g_h.copyWanted = true;
	g_h.renewFrom = At<uint32_t>(game, kGameTick);
	if (!goesOn) {
		g_h.recs.clear();
		g_h.captured = 0;
		g_hostShelf.Clear();
	}
	for (auto &kv : g_h.clients) {
		Client &c = kv.second;
		if (c.state != 2) continue;
		c.renew = goesOn;
		c.copyAsked = 0;
		if (!goesOn) c.state = 1;
	}
}

// Whether the match being broadcast is out of sight only while it is loaded again.
bool HostWaitsForReload(uint8_t *game)
{
	const bool reloading = RejoinReloading();
	g_h.reloading = g_h.reloading || reloading;
	if (!g_h.reloading || IsDemo()) return false;
	// The new one may be where the old one was in memory.
	g_h.gone = g_h.gone || game != g_h.game;
	if (reloading) return true;
	if (!game) return false;
	if (g_h.gone) HostGoOn(game);
	else g_h.reloading = false;
	return true;
}

void HostHello(uint64_t peer, const std::string &hello, bool open, int delaySec)
{
	if (!open) {
		HostSend(peer, kSpNo, "The host no longer allows spectators.");
		return;
	}
	const size_t tab = hello.find('\t');
	const std::string mismatch = SteamVersionMismatch(hello.substr(0, tab));
	if (!mismatch.empty()) {
		HostSend(peer, kSpNo, mismatch);
		return;
	}
	// The rest is the gameplay key and, after another tab, the SHA-256 of the viewer's mod DLL.
	const std::string rest = tab == std::string::npos ? "" : hello.substr(tab + 1);
	const size_t tab2 = rest.find('\t'), tab3 = tab2 == std::string::npos ? tab2 : rest.find('\t', tab2 + 1);
	const std::string key = rest.substr(0, tab2), build = tab2 == std::string::npos ? "" : rest.substr(tab2 + 1, tab3 == std::string::npos ? tab3 : tab3 - tab2 - 1), own = SteamOwnGameplayKey();
	if (!BuildSha256().empty() && CompareBuilds(BuildSha256(), build) != BuildMatch::kSame) {
		HostSend(peer, kSpNo, TrFmt("That room uses another build of Imperivm Resurrected %s. Both must install the same build.", {ModVersionText()}));
		LogW("spectator", "%llu runs %s and this game %s; not accepted", peer, build.empty() ? "no announced build" : ("the build " + BuildShortId(build)).c_str(),
			BuildShortId(BuildSha256()).c_str());
		return;
	}
	if (key.empty() || key != own) {
		HostSend(peer, kSpNo, "This game uses different content. Join it from the game list to download it.");
		LogI("spectator", "%llu has different content (%s, the game's %s); not accepted", peer, key.empty() ? "unknown" : key.c_str(), own.c_str());
		return;
	}
	if (g_h.clients.size() >= 16 && !g_h.clients.count(peer)) {
		HostSend(peer, kSpNo, "There are too many spectators.");
		return;
	}
	const bool known = g_h.clients.count(peer) != 0;
	Client &c = g_h.clients[peer];
	c.id = peer;
	// They start again from what this message says they have.
	g_outbox.Drop(peer);
	c.since = GetTickCount();
	// One whose connection was cut has the match open, and only lacks what was played since.
	if (tab3 != std::string::npos && g_h.armed) {
		const uint32_t bucket = static_cast<uint32_t>(strtoul(rest.c_str() + tab3 + 1, nullptr, 10));
		const int from = SpectatorRecordFrom(g_h.recs, bucket);
		if (from >= 0) {
			c.next = static_cast<size_t>(from);
			c.nextBucket = bucket;
			c.state = 2;
			if (!known) {
				for (unsigned i = 0; i < spectatorpov::kPlayers; ++i) c.povNext[i] = g_h.pov[i].StartAt(g_h.visible);
				std::lock_guard<std::mutex> lock(g_camMx);
				while (c.camNext < g_h.cams.size() && g_h.cams[c.camNext].clock + kCamsBackMs < g_h.visible) c.camNext++;
			}
			LogI("spectator", "%llu is back and goes on from bucket %u", peer, bucket);
			return;
		}
	}
	c.state = g_h.armed ? 1 : 0;
	c.copyAsked = 0;
	std::string ok = std::to_string(delaySec * 1000) + "\t" + (g_h.armed ? "1" : "0");
	HostSend(peer, kSpOk, ok);
	LogI("spectator", "%llu watches the game (delay %d s, %s)", peer, delaySec, g_h.armed ? "already started" : "not started yet");
}

void HostResend(uint64_t peer, const std::string &data)
{
	size_t pos = 0;
	uint32_t from = 0;
	const auto it = g_h.clients.find(peer);
	if (it == g_h.clients.end() || it->second.state != 2 || !ReadSpectatorWord(data, pos, from)) return;
	const int at = SpectatorRecordFrom(g_h.recs, from);
	if (at >= 0) {
		LogI("spectator", "%llu lost data from bucket %u: sending it again", peer, from);
		it->second.next = static_cast<size_t>(at);
		it->second.nextBucket = from;
		return;
	}
	LogW("spectator", "%llu asked for bucket %u again, which the host no longer has", peer, from);
}

void HostSendCopy(uint64_t peer, const std::string &data);

void HostTick(std::deque<Msg> &msgs)
{
	int delaySec = 0;
	const bool open = SteamSpectatorsOpen(delaySec);
	uint8_t *game = Game();
	const bool waits = g_h.game && HostWaitsForReload(game);
	if (g_h.game && !waits && (game != g_h.game || IsDemo() || static_cast<uint64_t>(SteamGameStartedAtMs()) != g_h.match)) HostFinish();
	for (const Msg &m : msgs) {
		if (m.type == kSpHello) HostHello(m.peer, m.data, open, delaySec);
		else if (m.type == kSpBye) {
			g_h.clients.erase(m.peer);
			g_outbox.Drop(m.peer);
			LogI("spectator", "%llu stops watching", m.peer);
		}
		else if (m.type == kSpResend) HostResend(m.peer, m.data);
		else if (m.type == kSpAskCopy) HostSendCopy(m.peer, m.data);
	}
	if (!g_h.clients.empty()) {
		const std::vector<uint64_t> ids = SteamSpectatorIds();
		const DWORD listNow = GetTickCount();
		for (auto it = g_h.clients.begin(); it != g_h.clients.end();) {
			Client &listed = it->second;
			const bool present = std::find(ids.begin(), ids.end(), it->first) != ids.end();
			if (present) listed.seen = true;
			if (!present && (listed.seen || listNow - listed.since > 20000)) {
				g_outbox.Drop(it->first);
				it = g_h.clients.erase(it);
			}
			else ++it;
		}
	}
	g_clientCount = static_cast<int>(g_h.clients.size());
	SteamPublishWatchers(g_clientCount);
}

void HostArmIfStarted(bool open, uint8_t *game)
{
	if (g_h.armed || !open || !game || IsDemo() || SteamGameStartedAt() == 0) return;
	{
		std::lock_guard<std::mutex> lock(g_camMx);
		g_h.armed = true;
	}
	g_h.game = game;
	g_h.match = static_cast<uint64_t>(SteamGameStartedAtMs());
	g_h.visible = 0;
	g_h.recs.clear();
	g_h.captured = 0;
	g_h.lastClock = 0;
	g_hostShelf.Clear();
	g_h.copyWanted = false;
	g_h.armedAt = GetTickCount();
	for (auto &kv : g_h.clients) kv.second.state = 1;
	LogD("spectator", "starting to copy the game for whoever watches");
}

// A record goes out whole, once its last order is visible: the ones after `due`, what the delay lets be seen by now, go in small ones, and none goes
// over the moment of a copy.
size_t RecordEnd(uint8_t *game, size_t first, size_t count, uint32_t due)
{
	size_t most = std::min(count, first + kCaptureChunk);
	if (const uint32_t copy = g_hostShelf.Boundary(static_cast<uint32_t>(first))) most = std::min<size_t>(most, copy);
	const uint32_t from = BucketTickAt(game, first);
	size_t last = first + 1;
	while (last < most && (BucketTickAt(game, last) <= due || BucketTickAt(game, last) - from < kRecordMs)) last++;
	return last;
}

void HostCapture(uint8_t *game, uint32_t due)
{
	const size_t n = BucketCount(game);
	if (g_h.captured >= n) return;
	EnsureScratchDir();
	const std::string vfs = ScratchVfs("bucket.tmp");
	const size_t first = g_h.captured, last = RecordEnd(game, first, n, due);
	SpectatorRecord r;
	r.first = static_cast<uint32_t>(first);
	r.count = static_cast<uint32_t>(last - first);
	r.firstTick = BucketTickAt(game, first);
	r.lastTick = BucketTickAt(game, last - 1);
	DeleteFileA(DiskOf(vfs).c_str());
	const bool ok = StreamWrite(vfs.c_str(), game, first, last, false) && ReadAll(DiskOf(vfs), r.bytes) && !r.bytes.empty();
	DeleteFileA(DiskOf(vfs).c_str());
	if (!ok) {
		static DWORD lastLog = 0;
		if (GetTickCount() - lastLog > 5000) {
			lastLog = GetTickCount();
			LogW("spectator", "could not copy buckets %u to %u", static_cast<unsigned>(first), static_cast<unsigned>(last));
		}
		return;
	}
	g_h.recs.push_back(std::move(r));
	g_h.captured = last;
}

// Between two ticks of the match, on the thread that runs them.
void HostShelve(uint8_t *game)
{
	int delaySec = 0;
	if (!g_h.armed || game != g_h.game || !SteamSpectatorsOpen(delaySec) || GamePaused(game)) return;
	const uint32_t tick = At<uint32_t>(game, kGameTick);
	if (tick) g_hostShelf.Tick(tick, std::exchange(g_h.copyWanted, false) ? MatchShelf::kNow : MatchShelf::kSeen);
}

// With nobody watching yet, the orders before the copy the next spectator starts from are of no use, nor are the ones kept for those who left.
void HostSkipOrders(uint32_t visible)
{
	uint32_t at = 0, played = 0;
	bool ready = false;
	for (const auto &kv : g_h.clients) {
		if (kv.second.state == 2) return;
	}
	if (!g_hostShelf.Newest(visible, at, played, ready) || played <= g_h.captured) return;
	g_h.recs.clear();
	g_h.captured = played;
	g_h.pace = {};
}

// The newest copy before the moment a spectator goes back to.
void HostSendCopy(uint64_t peer, const std::string &data)
{
	size_t pos = 0;
	uint32_t tick = 0, has = 0, at = 0, played = 0;
	bool ready = false;
	const auto it = g_h.clients.find(peer);
	const DWORD now = GetTickCount();
	if (it == g_h.clients.end() || it->second.state != 2 || !ReadSpectatorWord(data, pos, tick) || !ReadSpectatorWord(data, pos, has) ||
		now - it->second.copySent < kCopyAgainMs) return;
	it->second.copySent = now;
	std::string packed;
	if (g_hostShelf.Newest((std::min)(tick, g_h.visible), at, played, ready) && ready && at > has) packed = g_hostShelf.Packed(at);
	g_outbox.DropLast(peer);
	size_t p = 0;
	do g_outbox.AddLast(peer, kSpCopy, SpectatorCopy::Part(at, played, packed, p, kChunk));
	while ((p += kChunk) < packed.size());
	LogI("spectator", "copy of the match at tick %u sent to %llu, who goes back to %u (%u bytes)", at, peer, tick, static_cast<unsigned>(packed.size()));
}

// Whether the copy this spectator starts from is still to come: with no delay the last one may be a minute old. The orders up to it have to be copied too.
bool HostWaitsForCopy(Client &c, uint8_t *game, uint32_t visible, uint32_t due, uint32_t delayMs)
{
	uint32_t at = 0, played = 0;
	bool ready = false;
	const DWORD now = GetTickCount();
	const bool any = g_hostShelf.Newest(due, at, played, ready);
	if (!c.copyAsked) {
		c.copyAsked = now | 1;
		if (!delayMs && !GamePaused(game) && due - (any ? at : 0) > kFreshCopyMs) {
			g_h.copyWanted = true;
			return true;
		}
	}
	return static_cast<int>(now - c.copyAsked) < static_cast<int>(kCopyWaitMs) && (g_h.copyWanted || (any && (!ready || at > visible)));
}

void HostDrive(std::deque<Msg> &msgs)
{
	HostTick(msgs);
	g_outbox.Pump(perf::QpcMs(), SteamSpectatorSend);
	int delaySec = 0;
	const bool open = SteamSpectatorsOpen(delaySec);
	uint8_t *game = Game();
	HostArmIfStarted(open, game);
	if (!g_h.armed || !game || game != g_h.game) return;
	const uint32_t clock = At<uint32_t>(game, kGameTick), delayMs = static_cast<uint32_t>(delaySec) * 1000;
	const uint32_t due = clock > delayMs ? clock - delayMs : 0;
	if (!g_h.clients.empty()) {
		HostSkipOrders(due);
		// One at a time and with rests: this is the thread the players' turns go through, and whoever comes in late has minutes of orders to copy.
		const double now = perf::QpcMs();
		if (g_h.captured < BucketCount(game) && g_h.pace.Ready(now)) {
			HostCapture(game, due);
			g_h.pace.Spent(now, perf::QpcMs());
		}
	}
	g_cameraClock = clock;
	g_h.lastClock = g_h.captured < BucketCount(game) ? SpectatorClockBefore(clock, BucketTickAt(game, g_h.captured)) : clock;
	static DWORD lastDiag = 0;
	if (GetTickCount() - lastDiag > 15000) {
		lastDiag = GetTickCount();
		LogD("spectator", "tick %u s, %u buckets in the game, %u copied, settings %s, %u spectators", clock / 1000,
			static_cast<unsigned>(BucketCount(game)), static_cast<unsigned>(g_h.captured),
			At<uint32_t>(game, kReplayData + 0x18) ? "yes" : "NO", static_cast<unsigned>(g_h.clients.size()));
	}
	const uint32_t V = (std::min)(due, g_h.lastClock);
	g_h.visible = V;
	if (!g_h.decided) {
		for (unsigned i = 0; i < spectatorpov::kPlayers; ++i) {
			const char *p = layout::PlayerAt(reinterpret_cast<const char *>(game), i);
			const int control = Field<int>(p, layout::kPlayerControl);
			if (control != 3 && control != 4 && Field<int>(p, layout::kPlayerState) == 3) {
				g_h.decided = true;
				break;
			}
		}
	}
	for (auto &kv : g_h.clients) {
		Client &c = kv.second;
		if (c.renew && c.state == 2) {
			uint32_t at = 0, played = 0;
			bool ready = false;
			if (g_hostShelf.Newest(V, at, played, ready) && ready && at >= g_h.renewFrom) {
				c.renew = false;
				c.state = 1;
			}
		}
		if (c.state == 1) {
			if (clock == 0) continue;
			if (!At<uint32_t>(game, kReplayData + 0x18)) {
				if (GetTickCount() - g_h.armedAt > 20000) {
					HostSend(c.id, kSpNo, "This game cannot be broadcast.");
					c.state = -1;
				}
				continue;
			}
			const uint32_t speed = At<uint32_t>(game, kGameSpeed);
			const double pace = speed >= 1 && speed <= 100000 ? std::max(0.5, speed / 1000.0) : 1.0;
			const uint32_t startV = static_cast<uint32_t>(kStartBufferMs * pace);
			if (V < startV) {
				const DWORD waitNow = GetTickCount();
				if (waitNow - c.lastWait >= 1000) {
					c.lastWait = waitNow;
					const double left = (static_cast<double>(delayMs) + startV - clock) / pace / 1000.0;
					HostSend(c.id, kSpWait, std::to_string((std::max)(1, static_cast<int>(left + 0.999))));
				}
				continue;
			}
			if (HostWaitsForCopy(c, game, V, due, delayMs)) continue;
			HostSendSnapshot(c, game, V, clock);
		}
		else if (c.state == 2) {
			HostSendTicks(c, V, false);
		}
	}
	for (auto it = g_h.clients.begin(); it != g_h.clients.end();) {
		if (it->second.state == -1) it = g_h.clients.erase(it);
		else ++it;
	}
}

enum Phase { kIdle, kHello, kWaitStart, kRecvSnap, kLoading, kViewing, kEnded, kFailed };
enum Flow { kFlowWaiting, kFlowCatching, kFlowLive };
const char *const kFlowNames[] = {"waiting for data", "catching up", "live"};

struct Viewer {
	Phase phase = kIdle;
	uint64_t host = 0;
	std::string hostName;
	DWORD helloAt = 0, loadAt = 0, lastHostMsg = 0;
	int helloTries = 0;
	uint32_t delayMs = 30000;
	uint32_t hostSpeed = 0;
	bool hostPaused = false;
	int waitFrom = 0;
	std::string snap;
	SpectatorSnapshotHeader header;
	// Another copy of the match that arrives while it is being watched, to go on from it.
	SpectatorSnapshotHeader nextHeader;
	bool renewing = false, renewed = false;
	unsigned loads = 0;
	DWORD hostGoneAt = 0;
	bool silent = false;
	std::deque<Msg> pending;
	uint32_t limit = 0;
	bool ended = false;
	bool endShown = false;
	uint32_t endTick = 0;
	Flow flow = kFlowWaiting;
	uint32_t catchFrom = 0;
	DWORD catchSince = 0;
	size_t buckets = 0;
	DWORD resendAt = 0, mismatchSince = 0;
	bool covering = false;
	DWORD coverSince = 0, coverMovedAt = 0;
	uint32_t coverTick = 0;
	std::string error;
	DWORD lastRoom = 0;
	// The spectator room this broadcast belongs to, and whether the player has left it (cancel, another room).
	uint64_t room = 0;
	bool left = false, quitAsked = false;
	uint8_t *game = nullptr;
	bool timeshift = false;
	int contentWait = 0;
};
Viewer g_v;
std::mutex g_viewMx;

// The cameras the host sent, per player, in the order of the match's clock; and the player followed. Game thread, but for the
// state the bar reads.
std::vector<CamSample> g_viewCams[16];
spectatorpov::Timeline g_viewPov[spectatorpov::kPlayers];
struct Follow {
	int player = -1;
	bool paused = false;
	bool placed = false;
	int lastX = 0, lastY = 0, lastZoom = 0;
	std::string name;
	uint32_t rgb = 0;
	bool hasPov = false;
	PlayerPovView pov;
	spectatorpov::FollowZoom zoom;
};
Follow g_follow;
std::mutex g_followMx;
std::atomic<int> g_followAsk{0};
std::string g_status;
std::atomic<bool> g_viewing{false}, g_watching{false}, g_covering{false};
std::atomic<int> g_progress{-1};

struct Controls {
	std::atomic<bool> active{false};
	std::atomic<bool> broadcast{false};
	std::atomic<bool> paused{false};
	std::atomic<bool> atLive{false};
	std::atomic<bool> collapsed{false};
	std::atomic<bool> uiHidden{false};
	std::atomic<bool> goLive{false};
	std::atomic<int> speed{1};
} g_ctl;

struct Seeking {
	bool ffActive = false;
	unsigned ffTarget = 0;
	bool reloading = false;
	bool wasBroadcast = false;
	DWORD reloadAt = 0;
	// Where the bar was left while the match loads.
	bool moved = false;
	unsigned reloadClock = 0, reloadTarget = 0, origEnd = 0;
	unsigned loads = 0;
	// The orders after the copy that is loaded, which it does not have.
	size_t rest = 0;
	// To go back to `reloadTarget` once the copy the host has of that moment comes.
	bool wanted = false;
	// Since when no part of it came, and whether it is still to be asked for: the host takes one question each kCopyAgainMs.
	DWORD askedAt = 0;
	bool toAsk = false;
	SpectatorCopy received;
	bool hasCam = false;
	int camX = 0, camY = 0;
} g_sk;
seekplan::Costs g_costs;
// When the host was last asked for a copy.
DWORD g_askSentAt = 0;
std::atomic<int64_t> g_seekReq{-1};
std::atomic<unsigned> g_curMs{0}, g_totalMs{0};
typedef void(__fastcall *CenterOn_t)(void *view, void *edx, int *pos, int x);

// Where this computer looks: the camera of the continuous zoom, or the game's view while it is off (`zoom` is 0 then).
bool GetCamera(int &x, int &y, int *zoom = nullptr)
{
	int z = 0;
	const bool on = WorldCamView(WorldCamNow(), x, y, z);
	if (zoom) *zoom = on ? z : 0;
	if (on) return true;
	char *view = *reinterpret_cast<char **>(addr::kVisibleMgr);
	if (!view) return false;
	x = (*reinterpret_cast<int *>(view + 0x618) + *reinterpret_cast<int *>(view + 0x620)) / 2;
	y = (*reinterpret_cast<int *>(view + 0x61c) + *reinterpret_cast<int *>(view + 0x624)) / 2;
	return true;
}

void SetCamera(int x, int y)
{
	void *view = *reinterpret_cast<void **>(addr::kVisibleMgr);
	if (!view) return;
	int pos[2] = {x, y};
	__try {
		reinterpret_cast<CenterOn_t>(addr::kCenterOn)(view, nullptr, pos, 0);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
	}
}

std::atomic<unsigned> g_effMs{0};
std::atomic<bool> g_busy{false};

typedef void(__fastcall *ThisInt2_t)(void *obj, void *edx, int a, int b);
typedef void(__fastcall *SetFocus_t)(void *root, void *edx, void *window);
const unsigned kUiRootSetFocusSlot = 0x6c / 4;
typedef unsigned(__fastcall *EndMenuShow_t)(void *dlg);
typedef void *(__fastcall *GetChild_t)(void *dlg, void *edx, int id, const char *cls);
typedef unsigned(__fastcall *GetFlags_t)(void *win, void *edx, int redraw);
typedef void(__fastcall *ModFlags_t)(void *win, void *edx, unsigned set, unsigned clear, int redraw);
EndMenuShow_t g_origEndShow = nullptr;

void ApplyGameUi(bool hidden)
{
	void *mgr = *reinterpret_cast<void **>(addr::kSelectionManager);
	uint8_t *game = Game();
	if (!mgr || !game) return;
	int *state = nullptr;
	int old = 0;
	__try {
		uint8_t *player = At<uint8_t *>(game, 0x12c8);
		if (player) {
			state = reinterpret_cast<int *>(player + 0x290);
			old = *state;
			*state = 1;
		}
		reinterpret_cast<ThisInt2_t>(addr::kSetInterfaceHidden)(mgr, nullptr, hidden ? 1 : 0, hidden ? 1 : 0);
		void *root = *reinterpret_cast<void **>(addr::kUIRoot);
		void *map = *reinterpret_cast<void **>(addr::kMapView);
		if (root && map) reinterpret_cast<SetFocus_t>((*reinterpret_cast<void ***>(root))[kUiRootSetFocusSlot])(root, nullptr, map);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
	}
	if (state) {
		__try {
			*state = old;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
		}
	}
}

const unsigned kBufferBase = 1500;
const unsigned kCatchUpBase = 4000;
const unsigned kCatchUpStep = 2000;
const double kCatchUpBudget = 25;
const unsigned kGentleBase = 3500;

double HostPace()
{
	const uint32_t speed = g_v.hostSpeed;
	return speed >= 1 && speed <= 100000 ? std::max(0.5, speed / 1000.0) : 1.0;
}

unsigned Buf() { return static_cast<unsigned>(kBufferBase * HostPace()); }
unsigned CatchUp() { return static_cast<unsigned>(kCatchUpBase * HostPace()); }
unsigned Gentle() { return static_cast<unsigned>(kGentleBase * HostPace()); }

unsigned LiveTotal(unsigned limit, unsigned cur)
{
	const unsigned playable = limit > Buf() ? limit - Buf() : 0;
	return std::max(playable, cur);
}

void SetStatus(const std::string &s)
{
	std::lock_guard<std::mutex> lock(g_viewMx);
	g_status = s;
}

const char *const kHashNames[kBucketHashCount] = {"object positions", "checksums", "sync 3", "sync 4", "sync 5", "commands", "fire and smoke", "sync 8"};

// Which of the game's sync hashes differ, and for how many buckets: a single hash that keeps differing while the
// object positions match is a value the replay computes differently, not a game that went its own way.
struct ReplayCheck {
	unsigned matched = 0, differed = 0;
	unsigned byHash[kBucketHashCount] = {};
	bool reported = false, positionsReported = false;
	const void *game = nullptr;
};
ReplayCheck g_check;

void ReplayCheckSummary()
{
	if (!g_check.matched && !g_check.differed) return;
	std::string by;
	for (int i = 0; i < kBucketHashCount; i++) {
		if (g_check.byHash[i]) by += (by.empty() ? "" : ", ") + std::string(kHashNames[i]) + " " + std::to_string(g_check.byHash[i]);
	}
	LogI("spectator", "the replay matched the game in %u buckets and differed in %u%s%s%s", g_check.matched, g_check.differed, by.empty() ? "" : " (",
		by.c_str(), by.empty() ? "" : ")");
	g_check = ReplayCheck();
}

void ViewerReset()
{
	ReplayCheckSummary();
	if (g_v.phase != kIdle) LogI("spectator", "stopped watching");
	const std::string snap = DiskOf(ScratchVfs("live.dmo"));
	DeleteFileA(snap.c_str());
	g_v = Viewer();
	for (auto &timeline : g_viewPov) timeline = {};
	for (auto &cams : g_viewCams) cams.clear();
	g_viewing = false;
	g_watching = false;
	g_covering = false;
	AudioSetCoverMute(false);
	g_progress = -1;
	std::lock_guard<std::mutex> lock(g_viewMx);
	g_status.clear();
}

void ViewerFail(const std::string &why)
{
	LogW("spectator", "%s", TrSource(why).c_str());
	g_v.phase = kFailed;
	g_v.error = why;
	UiToast(why, true);
	SetStatus(why);
	SteamLeaveLobby();
}

// Those of the host's match. It only takes viewers of its own version (HostHello), so its units keep their route as this version's do.
ReplayRules BroadcastRules()
{
	return {g_v.header.freeAttachment, true, true};
}

void RequestReplayLoad(const std::string &vfs, const ReplayRules &rules)
{
	GameStageReplayRules(vfs, rules);
	reinterpret_cast<Assign_t>(addr::kStringAssign)(reinterpret_cast<void *>(addr::kSaveName), nullptr, vfs.c_str(), static_cast<unsigned>(vfs.size()));
	*reinterpret_cast<int *>(addr::kReplayRequest) = 1;
	if (char *frame = *reinterpret_cast<char **>(addr::kMenuFrame)) *reinterpret_cast<int *>(frame + 0x6c) = 1;
}

void ViewerAbortStream()
{
	uint8_t *game = Game();
	if (game && game == g_v.game && IsDemo()) {
		g_v.quitAsked = true;
		At<uint32_t>(game, kReplayEnd) = g_v.limit;
		QuitToMenu();
	}
	ViewerFail(Tr("The game arrived incomplete."));
}

void ViewerRequestRecords()
{
	const DWORD now = GetTickCount();
	if (!g_v.mismatchSince) g_v.mismatchSince = now;
	if (now - g_v.mismatchSince >= kResendWaitMs) {
		ViewerAbortStream();
		return;
	}
	if (g_v.resendAt && now - g_v.resendAt < 1500) return;
	g_v.resendAt = now;
	std::string ask;
	Put32(ask, static_cast<uint32_t>(g_v.buckets));
	Send(g_v.host, kSpResend, ask);
	LogW("spectator", "asking the host to resend from bucket %u", static_cast<unsigned>(g_v.buckets));
}

void ViewerApplyTicks(const std::string &data)
{
	uint8_t *game = Game();
	size_t pos = 0;
	uint32_t V = 0, first = 0, count = 0, speed = 0, flags = 0;
	if (!game) return;
	if (!ReadSpectatorWord(data, pos, V) || !ReadSpectatorWord(data, pos, first) || !ReadSpectatorWord(data, pos, count) ||
		!ReadSpectatorWord(data, pos, speed) || !ReadSpectatorWord(data, pos, flags)) {
		ViewerRequestRecords();
		return;
	}
	if (speed >= 1 && speed <= 100000) g_v.hostSpeed = speed;
	g_v.hostPaused = (flags & 1) != 0;
	const size_t before = g_v.buckets;
	const std::string vfs = ScratchVfs("received-bucket.tmp");
	const std::string disk = DiskOf(vfs);
	if (count && first == before) EnsureScratchDir();
	const auto received = ApplySpectatorBatch(data, pos, first, count, V, g_v.buckets, g_v.limit, [&](const std::string &record) {
		uint32_t tick = 0;
		const int n = WriteAll(disk, record) ? StreamAppend(vfs.c_str(), game, &tick, 1) : 0;
		DeleteFileA(disk.c_str());
		return n;
	});
	if (received == SpectatorReceive::Applied || g_v.buckets > before) g_v.mismatchSince = 0;
	if (received == SpectatorReceive::Retry) ViewerRequestRecords();
	if (received == SpectatorReceive::Failed) {
		LogW("spectator", "could not append the received record at bucket %u", static_cast<unsigned>(g_v.buckets));
		ViewerAbortStream();
	}
}

// Nothing more comes: what was seen stays, to look back over it.
void ViewerOver(const char *text)
{
	g_v.ended = g_v.endShown = true;
	g_v.renewing = false;
	g_v.mismatchSince = 0;
	g_v.endTick = g_v.limit;
	if (uint8_t *game = Game()) At<uint32_t>(game, kReplayEnd) = g_v.endTick;
	UiNotice("The game has ended", text);
}

void ViewerHandle(const Msg &m)
{
	if (g_v.phase == kFailed) return;
	g_v.lastHostMsg = GetTickCount();
	switch (m.type) {
	case kSpOk: {
		// Asked by one who was cut off, when the match is over by now.
		if (g_v.phase == kViewing && !g_v.ended && m.data.find("\t1") == std::string::npos) {
			ViewerOver("The players have left the game or it has finished. You can look back over it with the bar, or leave with Esc.");
		}
		if (g_v.phase >= kLoading) break;
		g_v.header = {};
		g_v.snap.clear();
		const size_t tab = m.data.find('\t');
		g_v.delayMs = static_cast<uint32_t>(atoi(m.data.c_str()));
		const bool started = tab != std::string::npos && m.data.compare(tab + 1, 1, "1") == 0;
		g_v.phase = started ? kRecvSnap : kWaitStart;
		SetStatus(started ? "Receiving the game..." : "Waiting for the game to start");
		break;
	}
	case kSpNo:
		if (g_v.phase == kViewing) {
			if (!g_v.ended) ViewerOver(m.data.empty() ? "The host does not let you watch." : m.data.c_str());
			break;
		}
		ViewerFail(m.data.empty() ? "The host does not let you watch." : m.data);
		break;
	case kSpWait:
		if (g_v.phase == kRecvSnap || g_v.phase == kWaitStart) {
			const int left = (std::max)(1, atoi(m.data.c_str()));
			if (left > g_v.waitFrom) g_v.waitFrom = left;
			SetStatus(TrFmt("The game has just started: you will start watching in %d s", {std::to_string(left)}));
			g_progress = (g_v.waitFrom - left) * 100 / g_v.waitFrom;
		}
		break;
	case kSpSnapBegin: {
		if (g_v.phase == kViewing && !g_v.ended) {
			g_v.snap.clear();
			g_v.renewing = ReadSpectatorSnapshotBegin(m.data, g_v.nextHeader);
			break;
		}
		if (g_v.phase != kWaitStart && g_v.phase != kRecvSnap) break;
		g_v.snap.clear();
		if (!ReadSpectatorSnapshotBegin(m.data, g_v.header)) {
			ViewerFail(Tr("The game arrived incomplete."));
			break;
		}
		for (auto &timeline : g_viewPov) timeline = {};
		for (auto &cams : g_viewCams) cams.clear();
		{
			std::lock_guard<std::mutex> lock(g_followMx);
			g_follow = Follow();
			g_followAsk = 0;
		}
		g_v.snap.reserve((std::min<size_t>)(g_v.header.bytes, kSnapReserveMax));
		g_v.phase = kRecvSnap;
		SetStatus("Receiving the game...");
		break;
	}
	case kSpSnapData:
		if (g_v.renewing) {
			if (m.data.size() > g_v.nextHeader.bytes - g_v.snap.size()) g_v.renewing = false;
			else g_v.snap += m.data;
			break;
		}
		if (g_v.phase != kRecvSnap) break;
		if (!g_v.header.bytes || m.data.size() > g_v.header.bytes - g_v.snap.size()) {
			ViewerFail("The game arrived incomplete.");
			break;
		}
		g_v.snap += m.data;
		g_progress = static_cast<int>(static_cast<uint64_t>(g_v.snap.size()) * 100 / g_v.header.bytes);
		break;
	case kSpSnapEnd: {
		if (g_v.renewing) {
			g_v.renewing = false;
			if (g_v.snap.size() != g_v.nextHeader.bytes) {
				LogW("spectator", "the new copy of the match arrived incomplete; the one on screen goes on");
				break;
			}
			// Whoever is looking back over the match stays where they are, and has the copy to come back with.
			if (g_v.timeshift || g_sk.reloading || g_sk.wanted) {
				if (g_v.nextHeader.copy && g_v.nextHeader.buckets <= g_v.buckets) g_watchShelf.Add(g_v.nextHeader.visible, g_v.nextHeader.buckets, std::move(g_v.snap));
				g_v.snap.clear();
				break;
			}
			g_v.header = g_v.nextHeader;
			g_v.renewed = true;
			g_v.mismatchSince = 0;
			g_v.pending.clear();
			g_sk = Seeking();
			g_seekReq = -1;
			g_watchShelf.Clear();
		}
		else if (g_v.phase != kRecvSnap) break;
		if (!g_v.header.bytes || g_v.snap.size() != g_v.header.bytes) {
			ViewerFail("The game arrived incomplete.");
			break;
		}
		EnsureScratchDir();
		const std::string vfs = ScratchVfs("live.dmo");
		if (g_v.header.copy) {
			MatchCopy copy;
			if (!MatchShelfOpen(g_v.snap, copy)) {
				ViewerFail("The game arrived incomplete.");
				break;
			}
			if (!MatchCopyStage(vfs, DiskOf(vfs), copy)) {
				ViewerFail("The received game could not be saved.");
				break;
			}
		}
		else if (!WriteAll(DiskOf(vfs), g_v.snap)) {
			ViewerFail("The received game could not be saved.");
			break;
		}
		g_v.snap.clear();
		g_v.snap.shrink_to_fit();
		g_v.buckets = g_v.header.buckets;
		g_progress = -1;
		g_v.phase = kLoading;
		g_v.loadAt = GetTickCount();
		g_v.loads = GameReplayLoads();
		SetStatus("Loading the game...");
		LogI("spectator", "loading the broadcast (%s, %u buckets up to tick %u)", g_v.header.copy ? "a copy of the match" : "from its start", g_v.header.buckets, g_v.header.visible);
		RequestReplayLoad(vfs, BroadcastRules());
		break;
	}
	case kSpTicks:
		if (g_v.phase == kViewing && !g_sk.reloading) ViewerApplyTicks(m.data);
		else g_v.pending.push_back(m);
		break;
	case kSpCams: {
		size_t pos = 0;
		uint32_t n = 0;
		if (!ReadSpectatorWord(m.data, pos, n) || n > kCamsPerMsg) break;
		std::vector<CamSample> cams;
		for (uint32_t i = 0; i < n; i++) {
			CamSample s;
			uint32_t x = 0, y = 0;
			if (!ReadSpectatorWord(m.data, pos, s.clock) || !ReadSpectatorWord(m.data, pos, s.player) || !ReadSpectatorWord(m.data, pos, x) || !ReadSpectatorWord(m.data, pos, y)) break;
			s.x = static_cast<int32_t>(x);
			s.y = static_cast<int32_t>(y);
			cams.push_back(s);
		}
		for (CamSample &s : cams) {
			if (!ReadSpectatorWord(m.data, pos, s.zoom)) break;
			if (s.zoom > kMostZoom) s.zoom = 0;
		}
		for (const CamSample &s : cams) {
			if (s.player >= 16) continue;
			std::vector<CamSample> &v = g_viewCams[s.player];
			if (v.size() >= kCamsMax / 16) continue;
			if (v.empty() || v.back().clock <= s.clock) v.push_back(s);
			else v.insert(std::upper_bound(v.begin(), v.end(), s, [](const CamSample &a, const CamSample &b) { return a.clock < b.clock; }), s);
		}
		break;
	}
	case kSpPov: {
		unsigned player;
		std::vector<PlayerPovFrame> frames;
		if (spectatorpov::ReadBatch(m.data, player, frames))
			for (auto &f : frames) g_viewPov[player].Add(std::move(f));
		break;
	}
	case kSpCopy:
		// The rest of one asked for earlier.
		if (!g_sk.askedAt || (!g_sk.received.bytes && !SpectatorCopy::Starts(m.data))) break;
		if (!g_sk.received.Add(m.data)) {
			LogW("spectator", "the copy of an earlier moment arrived incomplete");
			g_sk.askedAt = 0;
		}
		else if (!g_sk.received.Whole()) {
			g_sk.askedAt = GetTickCount() | 1;
		}
		else {
			SpectatorCopy &copy = g_sk.received;
			if (copy.bytes) seekplan::Learn(g_costs.ask, GetTickCount() - g_askSentAt, 200, 15000);
			if (copy.bytes && copy.buckets <= g_v.buckets) g_watchShelf.Add(copy.tick, copy.buckets, std::move(copy.data));
			g_sk.askedAt = 0;
		}
		break;
	case kSpEnd:
		if (g_v.phase == kViewing && !g_sk.reloading) {
			if (!ApplySpectatorEnd(m.data, g_v.buckets, g_v.mismatchSince != 0, g_v.limit)) {
				ViewerAbortStream();
				break;
			}
			g_v.ended = true;
			g_v.mismatchSince = 0;
			g_v.endTick = g_v.limit;
			if (Game()) At<uint32_t>(Game(), kReplayEnd) = g_v.endTick;
			LogI("spectator", "the game ended (tick %u)", g_v.endTick);
		}
		else g_v.pending.push_back(m);
		break;
	default: break;
	}
}

void ViewerAdopt(uint8_t *game)
{
	// While the new copy loads, the match on screen is still the old one.
	if (g_v.renewed && (*reinterpret_cast<int *>(addr::kReplayRequest) || GameReplayLoads() == g_v.loads)) return;
	g_v.renewed = false;
	g_v.game = game;
	const size_t n = BucketCount(game);
	if (n != g_v.header.buckets) {
		LogW("spectator", "the snapshot has %u buckets and %u were expected", static_cast<unsigned>(n), g_v.header.buckets);
		ViewerAbortStream();
		return;
	}
	g_v.limit = g_v.header.visible;
	g_v.phase = kViewing;
	g_v.flow = kFlowWaiting;
	g_v.covering = true;
	g_v.coverSince = g_v.coverMovedAt = GetTickCount();
	g_covering = true;
	// The game runs at full speed under the cover to reach the live game; its sound would play all of that.
	AudioSetCoverMute(true);
	At<uint32_t>(game, kReplayEnd) = 0x7fffffff;
	g_viewing = true;
	LogI("spectator", "watching the broadcast (%u buckets, visible up to tick %u)", static_cast<unsigned>(n), g_v.limit);
	while (!g_v.pending.empty()) {
		const Msg m = g_v.pending.front();
		g_v.pending.pop_front();
		ViewerHandle(m);
	}
}

void ViewerReattach(uint8_t *game)
{
	g_v.game = game;
	if (BucketCount(game) != g_v.buckets) {
		ViewerAbortStream();
		return;
	}
	g_v.flow = kFlowWaiting;
	At<uint32_t>(game, kReplayEnd) = g_v.ended ? g_v.endTick : 0x7fffffff;
	while (!g_v.pending.empty()) {
		const Msg m = g_v.pending.front();
		g_v.pending.pop_front();
		ViewerHandle(m);
	}
}

std::string HelloText()
{
	return std::string(ModVersionText()) + "\t" + SteamOwnGameplayKey() + "\t" + BuildSha256();
}

const DWORD kSilentMs = 8000, kAskAgainMs = 5000;
// As long as the players have to load the match again.
const DWORD kGiveUpMs = 180000;
const DWORD kHostGoneMs = 20000;

// The host says something four times a second: with nothing for a while, the connection of one of the two was cut or the players are loading.
void ViewerKeepLink(DWORD now)
{
	const int quiet = static_cast<int>(now - g_v.lastHostMsg);
	if (quiet < static_cast<int>(kSilentMs)) {
		if (g_v.silent) LogI("spectator", "the broadcast is back");
		g_v.silent = false;
		return;
	}
	if (quiet > static_cast<int>(kGiveUpMs)) {
		LogW("spectator", "nothing from the host for %d s; the broadcast is over", quiet / 1000);
		ViewerOver("The connection with the game was lost. You can look back over what you saw with the bar, or leave with Esc and watch it again from the list.");
		return;
	}
	if (now - g_v.helloAt < kAskAgainMs || SteamDisconnected()) return;
	if (!g_v.silent) LogW("spectator", "nothing from the host for %d s; asking to go on from bucket %u", quiet / 1000, static_cast<unsigned>(g_v.buckets));
	g_v.silent = true;
	g_v.helloAt = now;
	SteamRenewRoom();
	SteamResetStaleSession(g_v.host);
	Send(g_v.host, kSpHello, HelloText() + "\t" + std::to_string(g_v.buckets));
}

bool ViewerContentReady(const OnlineRoom &room)
{
	const RoomContent content = SteamRoomContent(room.info, SteamOwnGameplayKey());
	if (content == RoomContent::kSame) {
		g_v.contentWait = 0;
		return true;
	}
	if (content == RoomContent::kChecking) {
		if (g_v.contentWait != 1) {
			g_v.contentWait = 1;
			SetStatus("Checking your content...");
			LogI("spectator", "waiting until the content of this computer is checked");
		}
		return false;
	}
	if (room.contentSync) {
		if (g_v.contentWait != 2) {
			g_v.contentWait = 2;
			LogI("spectator", "the content for this game is being prepared; the broadcast waits for the restart");
		}
		return false;
	}
	if (g_v.contentWait != 3) {
		g_v.contentWait = 3;
		LogW("spectator", "the content of this computer differs from the game's; leaving the spectator room");
		SteamLeaveForContent();
	}
	return false;
}

void ViewerTick(std::deque<Msg> &msgs)
{
	const DWORD now = GetTickCount();
	uint8_t *game = Game();
	for (const Msg &m : msgs) {
		if (g_v.phase == kIdle || g_v.phase == kFailed || m.peer != g_v.host) continue;
		ViewerHandle(m);
	}
	if (now - g_v.lastRoom > 300) {
		g_v.lastRoom = now;
		const OnlineRoom room = SteamCurrentRoom();
		const bool inSpec = room.id && room.info.spectate && (!room.owner || g_v.phase != kIdle);
		if (g_v.phase == kIdle || g_v.phase == kFailed) {
			if (inSpec && g_v.phase == kIdle && ViewerContentReady(room)) {
				g_v = Viewer();
				for (const OnlineMember &m : room.members) {
					if (m.owner) {
						g_v.host = m.id;
						g_v.hostName = m.name;
					}
				}
				if (g_v.host) {
					g_v.room = room.id;
					g_v.phase = kHello;
					g_v.helloAt = 0;
					g_watching = true;
					SteamResetStaleSession(g_v.host);
					SetStatus("Connecting to the host...");
				}
			}
			else if (!inSpec && g_v.phase == kFailed) {
				ViewerReset();
			}
			else if (!inSpec && g_v.contentWait) {
				g_v.contentWait = 0;
				SetStatus("");
			}
		}
		else if (!inSpec && !game) {
			ViewerReset();
		}
		else if (room.id != g_v.room && !g_v.left) {
			// Cancelled while the broadcast loads, or already in another room: the replay must stop here without
			// leaving the room the player is in now.
			g_v.left = true;
			LogI("spectator", "the player left the spectator room; stopping the broadcast");
			if (!g_v.ended) Send(g_v.host, kSpBye);
			if (g_v.phase < kLoading) {
				ViewerReset();
				return;
			}
		}
		else if (inSpec && g_v.phase == kViewing && !g_v.ended) {
			bool hostThere = false;
			for (const OnlineMember &m : room.members) hostThere = hostThere || m.id == g_v.host;
			if (hostThere || SteamDisconnected()) g_v.hostGoneAt = 0;
			else if (!g_v.hostGoneAt) g_v.hostGoneAt = now | 1;
			else if (now - g_v.hostGoneAt > kHostGoneMs && static_cast<int>(now - g_v.lastHostMsg) > static_cast<int>(kHostGoneMs)) {
				ViewerOver("The host has left the game, so the broadcast is over. You can look back over what you saw with the bar, or leave with Esc.");
				LogI("spectator", "the host left the spectator room");
			}
		}
	}
	switch (g_v.phase) {
	case kHello:
		if (now - g_v.helloAt > 3000) {
			if (g_v.helloTries >= 6) {
				ViewerFail("The host is not answering.");
				break;
			}
			if (g_v.helloTries > 0) SteamResetStaleSession(g_v.host);
			g_v.helloTries++;
			g_v.helloAt = now;
			Send(g_v.host, kSpHello, HelloText());
		}
		break;
	case kWaitStart:
		if (static_cast<int>(now - g_v.lastHostMsg) > 8000 && static_cast<int>(now - g_v.helloAt) > 8000) {
			SteamResetStaleSession(g_v.host);
			g_v.helloAt = now;
			Send(g_v.host, kSpHello, HelloText());
		}
		break;
	case kRecvSnap:
		if (static_cast<int>(now - g_v.lastHostMsg) > 8000 && static_cast<int>(now - g_v.helloAt) > 8000) {
			if (g_v.helloTries >= 8) {
				ViewerFail(Tr("The host stopped responding."));
				break;
			}
			SteamResetStaleSession(g_v.host);
			g_v.helloTries++;
			g_v.helloAt = now;
			Send(g_v.host, kSpHello, HelloText());
		}
		break;
	case kLoading:
		if (g_v.left && static_cast<int>(now - g_v.loadAt) > 40000) ViewerReset();
		else if (game && IsDemo() && !(g_v.renewed && static_cast<int>(now - g_v.loadAt) > 40000)) ViewerAdopt(game);
		else if (static_cast<int>(now - g_v.loadAt) > 40000) ViewerFail("The game could not load the received game.");
		break;
	case kViewing:
		if (g_sk.reloading) break;
		if (!game || !IsDemo()) {
			if (!g_v.left) {
				if (!g_v.ended) Send(g_v.host, kSpBye);
				SteamLeaveLobby();
			}
			ViewerReset();
			break;
		}
		if (g_v.left && !g_v.quitAsked) {
			g_v.quitAsked = true;
			QuitToMenu();
		}
		else if (!g_v.ended && !g_v.left) {
			if (g_v.mismatchSince) ViewerRequestRecords();
			if (g_v.phase == kViewing) ViewerKeepLink(now);
		}
		break;
	default: break;
	}
}

// The last copy before the tick, to go on from it; without one the match is played from its start.
bool StageCopyBefore(const std::string &vfs, uint8_t *game, unsigned target, size_t orders)
{
	uint32_t at = 0, has = 0;
	bool ready = false;
	MatchCopy copy;
	if (!g_watchShelf.Newest(target, at, has, ready) || has > orders) return false;
	try {
		if (!MatchShelfOpen(g_watchShelf.Packed(at), copy)) return false;
	}
	catch (...) {
		return false;
	}
	if (has < orders) {
		const std::string rest = ScratchVfs(kRestFile);
		DeleteFileA(DiskOf(rest).c_str());
		if (!StreamWrite(rest.c_str(), game, has, orders, false)) return false;
	}
	if (!MatchCopyStage(vfs, DiskOf(vfs), copy)) return false;
	g_sk.rest = orders - has;
	return true;
}

bool AppendRest(uint8_t *game)
{
	const size_t rest = std::exchange(g_sk.rest, 0);
	if (!rest) return true;
	const std::string vfs = ScratchVfs(kRestFile);
	const int got = StreamAppend(vfs.c_str(), game, nullptr, 0);
	DeleteFileA(DiskOf(vfs).c_str());
	if (got == static_cast<int>(rest)) return true;
	LogW("spectator", "going back: %d orders were added after the copy and not %u", got, static_cast<unsigned>(rest));
	return false;
}

bool StartReload(uint8_t *game, unsigned target, bool broadcast)
{
	const ReplayRules rules = broadcast ? BroadcastRules() : GameReplayRules();
	EnsureScratchDir();
	const std::string vfs = ScratchVfs("rewind.dmo");
	DeleteFileA(DiskOf(vfs).c_str());
	g_sk.rest = 0;
	const size_t orders = BucketCount(game);
	if (!StageCopyBefore(vfs, game, target, orders) && !StreamWrite(vfs.c_str(), game, 0, orders, true)) {
		LogW("spectator", "could not save the replay to go back");
		return false;
	}
	g_sk.reloading = true;
	g_sk.wasBroadcast = broadcast;
	g_sk.reloadAt = GetTickCount();
	g_sk.reloadClock = At<unsigned>(game, kGameTick);
	g_sk.origEnd = At<unsigned>(game, kReplayEnd);
	g_sk.reloadTarget = target;
	g_sk.loads = GameReplayLoads();
	g_sk.hasCam = GetCamera(g_sk.camX, g_sk.camY);
	g_sk.ffActive = false;
	g_sk.moved = false;
	WorldZoomKeepOver(true);
	LogI("spectator", "going from tick %u to %u", g_sk.reloadClock, target);
	RequestReplayLoad(vfs, rules);
	return true;
}

void SetJumping(bool on)
{
	// The ticks of a jump are run all at once, with all their sounds.
	if (g_busy.exchange(on) != on) AudioSetCoverMute(on || g_v.covering);
}

// The bar stays where it was left from now on, before the match gets there.
void AskSeek(int64_t target)
{
	g_seekReq = target;
	g_effMs = static_cast<unsigned>(std::clamp<int64_t>(target, 0, 0x7ffffffe));
	SetJumping(true);
}

void PlayTo(unsigned target)
{
	g_sk.ffActive = true;
	g_sk.ffTarget = target;
}

// Goes to a moment the quickest way: with the ticks up to it, or from the copy before it, of this computer or of the host (`host`).
void GoTo(uint8_t *game, unsigned target, bool broadcast, bool host)
{
	const unsigned cur = At<unsigned>(game, kGameTick);
	uint32_t at = 0, has = 0;
	bool ready = false;
	const bool any = g_watchShelf.Newest(target, at, has, ready);
	const seekplan::Way way = seekplan::Choose(g_costs, cur, target, any, at, host);
	g_sk.wanted = g_sk.toAsk = g_sk.ffActive = false;
	g_sk.askedAt = 0;
	LogD("spectator", "jump from tick %u to %u: %s (copy at %u; a load %.0f ms, a second %.1f ms, the host's copy %.0f ms)", cur, target,
		way == seekplan::Way::Play ? "played" : way == seekplan::Way::Load ? "from a copy" : "from a copy of the host", at, g_costs.load, g_costs.second, g_costs.ask);
	if (way == seekplan::Way::Ask) {
		g_sk.reloadTarget = target;
		g_sk.wanted = g_sk.toAsk = true;
		g_sk.askedAt = GetTickCount() | 1;
		return;
	}
	if (way == seekplan::Way::Load && StartReload(game, target, broadcast)) return;
	if (target >= cur) PlayTo(target);
}

void AskForCopy()
{
	const DWORD now = GetTickCount();
	if (now - g_askSentAt < kCopyAgainMs + 200) return;
	std::string ask;
	uint32_t at = 0, buckets = 0;
	bool ready = false;
	Put32(ask, g_sk.reloadTarget);
	// The host sends nothing when it has none closer than this one.
	Put32(ask, g_watchShelf.Newest(g_sk.reloadTarget, at, buckets, ready) ? at : 0);
	g_sk.toAsk = false;
	g_sk.askedAt = now | 1;
	g_askSentAt = now;
	g_sk.received = SpectatorCopy();
	Send(g_v.host, kSpAskCopy, ask);
}

void SeekPoll(uint8_t *game, bool broadcast)
{
	unsigned &cur = At<unsigned>(game, kGameTick);
	int64_t req = g_seekReq.exchange(-1);
	if (g_sk.reloading) {
		const bool fresh = *reinterpret_cast<int *>(addr::kReplayRequest) == 0 && GameReplayLoads() != g_sk.loads;
		if (req >= 0) {
			g_sk.reloadTarget = static_cast<unsigned>(std::min<int64_t>(req, 0x7ffffffe));
			g_sk.moved = true;
		}
		if (!fresh) {
			if (GetTickCount() - g_sk.reloadAt > 30000) {
				g_sk.reloading = false;
				WorldZoomKeepOver(false);
				LogW("spectator", "the replay did not load again");
			}
			g_effMs = g_sk.reloadTarget;
			SetJumping(g_sk.reloading);
			return;
		}
		g_sk.reloading = false;
		WorldZoomKeepOver(false);
		broadcast = g_sk.wasBroadcast;
		AppendRest(game);
		if (broadcast) {
			ViewerReattach(game);
			if (g_v.phase != kViewing) {
				SetJumping(false);
				return;
			}
		}
		else if (g_sk.origEnd) At<unsigned>(game, kReplayEnd) = g_sk.origEnd;
		// Its first picture is still to be drawn.
		const DWORD kFirstPictureMs = 300;
		seekplan::Learn(g_costs.load, GetTickCount() - g_sk.reloadAt + kFirstPictureMs, 300, 10000);
		if (g_ctl.uiHidden) ApplyGameUi(true);
		if (g_sk.hasCam) SetCamera(g_sk.camX, g_sk.camY);
		PlayTo(g_sk.reloadTarget);
		// The bar was moved meanwhile: this copy may be past the new moment, or far before it.
		req = std::exchange(g_sk.moved, false) ? static_cast<int64_t>(g_sk.reloadTarget) : -1;
		LogI("spectator", "replay loaded again at tick %u; advancing to tick %u", cur, g_sk.reloadTarget);
	}
	const unsigned limit = broadcast ? (g_v.ended ? g_v.endTick : g_v.limit) : At<unsigned>(game, kReplayEnd);
	g_curMs = cur;
	g_totalMs = broadcast && !g_v.ended ? LiveTotal(limit, cur) : std::max(limit, cur);
	const bool host = broadcast && !g_v.ended && !g_v.silent;
	if (req >= 0) {
		unsigned t = static_cast<unsigned>(std::min<int64_t>(req, 0x7ffffffe));
		if (limit && t > limit) t = limit;
		if (broadcast) {
			g_v.timeshift = !(t + Gentle() >= limit);
			if (g_v.timeshift) g_ctl.atLive = false;
		}
		GoTo(game, t, broadcast, host);
	}
	if (g_sk.wanted) {
		const bool late = static_cast<int>(GetTickCount() - g_sk.askedAt) > static_cast<int>(kAskCopyMs);
		if (!g_sk.askedAt || late || !host) GoTo(game, g_sk.reloadTarget, broadcast, false);
		else if (g_sk.toAsk) AskForCopy();
	}
	g_effMs = g_sk.reloading || g_sk.wanted ? g_sk.reloadTarget : g_sk.ffActive ? g_sk.ffTarget : cur;
	SetJumping(g_sk.reloading || g_sk.wanted || g_sk.ffActive);
}

// How long the ticks of a jump may hold the game's thread. The bar and the camera are drawn by another one and stay smooth; what the player
// presses waits for this one, so with something pressed it stops soon. Under the loading curtain nothing is seen: the match had better come out at the end of the jump.
const double kJumpMs = 200, kJumpUnderCurtainMs = 1000, kJumpPressedMs = 40;

bool SeekStep(void *timer, void *edx, unsigned target, uint8_t *game)
{
	SeekPoll(game, g_v.phase == kViewing && game == g_v.game);
	if (g_sk.reloading) return true;
	if (g_sk.wanted) {
		const int back = static_cast<int>(At<unsigned>(game, kGameTick) - target);
		At<int>(timer, kWindowFrom) += back;
		At<int>(timer, kWindowTo) += back;
		return true;
	}
	if (!g_sk.ffActive) return false;
	const bool broadcast = g_v.phase == kViewing && game == g_v.game;
	unsigned &cur = At<unsigned>(game, kGameTick);
	const unsigned limit = broadcast ? (g_v.ended ? g_v.endTick : g_v.limit) : At<unsigned>(game, kReplayEnd);
	unsigned goal = g_sk.ffTarget;
	if (goal > limit && limit) goal = limit;
	const double most = LoadCurtainUp() ? kJumpUnderCurtainMs : kJumpMs;
	const unsigned from = cur;
	LARGE_INTEGER f, a, b;
	QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&a);
	double ms = 0;
	while (cur < goal) {
		const unsigned before = cur;
		g_watchShelf.Tick(cur, MatchShelf::kUnseen);
		RunMatchTicks(g_origRunTicks, timer, std::min(goal, cur + kCatchUpStep));
		QueryPerformanceCounter(&b);
		ms = (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart;
		if (cur == before || ms > most || (ms > kJumpPressedMs && HIWORD(GetQueueStatus(QS_INPUT)))) break;
	}
	if (cur - from >= 1000) seekplan::Learn(g_costs.second, ms * 1000 / (cur - from), 1, 500);
	const int back = static_cast<int>(cur - target);
	At<int>(timer, kWindowFrom) += back;
	At<int>(timer, kWindowTo) += back;
	g_curMs = cur;
	if (cur >= goal) {
		g_sk.ffActive = false;
		SetJumping(false);
		if (broadcast) g_v.flow = kFlowWaiting;
		if (g_sk.hasCam) {
			SetCamera(g_sk.camX, g_sk.camY);
			g_sk.hasCam = false;
		}
		LogD("spectator", "jump done at tick %u", cur);
	}
	return true;
}

void EnableReplayMenu(void *dlg)
{
	__try {
		for (int id = 0x1001; id <= 0x100b; id++) {
			void *ctrl = reinterpret_cast<GetChild_t>(Vt(dlg)[0x7c / 4])(dlg, nullptr, id, *reinterpret_cast<const char **>(addr::kClassNameCWindow));
			if (!ctrl) continue;
			const unsigned flags = reinterpret_cast<GetFlags_t>(Vt(ctrl)[0xc / 4])(ctrl, nullptr, 0);
			LogD("spectator", "replay menu: button 0x%x with bits 0x%x%s", id, flags, id == 0x1003 && (flags & 0x200) ? " (it activates)" : "");
			if (id == 0x1003 && (flags & 0x200)) reinterpret_cast<ModFlags_t>(addr::kModifyFlags)(ctrl, nullptr, 0, 0x200, 1);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		LogW("spectator", "replay menu: could not read its buttons");
	}
}

ThisArg_t g_origReplaySerialize = nullptr;

void __fastcall HookReplaySerialize(void *self, void *edx, void *stream)
{
	uint8_t *game = Game();
	const bool writing = stream && reinterpret_cast<int *>(stream)[4] == 0;
	const bool guard = writing && game && self == game + kReplayData && IsDemo();
	const uint32_t keep = guard ? At<uint32_t>(self, 4) : 0;
	g_origReplaySerialize(self, edx, stream);
	if (guard) At<uint32_t>(self, 4) = keep;
}

unsigned __fastcall HookEndMenuShow(void *dlg)
{
	unsigned r = 0;
	{
		CivRaceAsBase local(CivsLocalPlayer());
		r = g_origEndShow(dlg);
	}
	if (IsDemo()) EnableReplayMenu(dlg);
	return r;
}

void ViewerPump(uint8_t *game)
{
	static DWORD last = 0;
	const DWORD now = GetTickCount();
	if (now - last < 40) return;
	last = now;
	if (g_v.phase != kViewing || game != g_v.game || g_sk.reloading) return;
	std::deque<Msg> mine;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		for (auto it = g_queue.begin(); it != g_queue.end();) {
			if (it->peer == g_v.host && (it->type == kSpTicks || it->type == kSpEnd)) {
				mine.push_back(*it);
				it = g_queue.erase(it);
			}
			else {
				++it;
			}
		}
	}
	for (const Msg &m : mine) ViewerHandle(m);
}

// A change of how the game thread rounds, for a desync's report.
void TellRounding(unsigned found)
{
	static unsigned told = SimRounding::kGame, times = 0;
	if (found == told || times >= 20) return;
	told = found;
	times++;
	if (found == SimRounding::kGame) LogI("match", "rounding: the game thread rounds as the game needs again");
	else LogW("match", "rounding: something left the game thread rounding otherwise (%03x and not %03x); the match runs with the game's", found, SimRounding::kGame);
}

void __fastcall HookRunTicks(void *timer, void *edx, unsigned target)
{
	SimRounding rounding;
	TellRounding(rounding.Found());
	uint8_t *game = Game();
	if (game && !IsDemo()) HostShelve(game);
	if (g_v.phase == kLoading && game && IsDemo()) ViewerAdopt(game);
	if (game && IsDemo()) ViewerPump(game);
	if (g_v.phase == kFailed && g_v.quitAsked && game && game == g_v.game) return;
	const bool demo = game && IsDemo();
	if (demo && !g_sk.reloading) g_watchShelf.Tick(At<unsigned>(game, kGameTick));
	g_ctl.active = demo;
	g_ctl.broadcast = demo && g_v.phase == kViewing && game == g_v.game;
	if (demo && SeekStep(timer, edx, target, game)) return;
	if (g_v.phase != kViewing || !game || game != g_v.game || !IsDemo()) {
		if (demo && (g_ctl.paused || g_ctl.speed > 1)) {
			unsigned &now = At<unsigned>(game, kGameTick);
			const unsigned before = now, delta = target > before ? target - before : 0;
			if (!g_ctl.paused) RunMatchTicks(g_origRunTicks, timer, before + delta * static_cast<unsigned>(g_ctl.speed));
			const int back = static_cast<int>(now - target);
			At<int>(timer, kWindowFrom) += back;
			At<int>(timer, kWindowTo) += back;
			return;
		}
		RunTicksInParts(g_origRunTicks, timer, target);
		return;
	}
	unsigned &cur = At<unsigned>(game, kGameTick);
	if (g_v.hostSpeed >= 1 && g_v.hostSpeed <= 100000) At<uint32_t>(game, kGameSpeed) = g_v.hostSpeed;
	if (g_v.ended && cur >= g_v.endTick) {
		if (!g_v.endShown) {
			g_v.endShown = true;
			UiNotice("The game has ended", "The players have left the game or it has finished. You can look back over it with the bar, or leave with Esc.");
		}
		RunMatchTicks(g_origRunTicks, timer, target);
		return;
	}
	const unsigned limit = g_v.ended ? g_v.endTick : g_v.limit;
	const unsigned delta = target > cur ? target - cur : 0;
	unsigned mult = static_cast<unsigned>(std::max(1, g_ctl.speed.load()));
	if (g_ctl.goLive.exchange(false)) {
		g_ctl.paused = false;
		g_ctl.speed = 1;
		g_v.timeshift = false;
		if (limit > cur + Buf()) AskSeek(limit - Buf());
	}
	if (g_v.timeshift && limit <= cur + Gentle()) g_v.timeshift = false;
	if (g_ctl.broadcast && !g_v.timeshift && !g_v.ended && mult > 1 && limit <= cur + Gentle()) {
		g_ctl.speed = 1;
		mult = 1;
	}
	if (g_ctl.paused) {
		g_v.timeshift = true;
		g_ctl.atLive = false;
		const int back = static_cast<int>(cur - target);
		At<int>(timer, kWindowFrom) += back;
		At<int>(timer, kWindowTo) += back;
		return;
	}

	if ((!g_v.timeshift && !g_v.ended && limit > cur + CatchUp()) || (g_v.flow == kFlowCatching && limit > cur + Buf())) {
		if (g_v.flow != kFlowCatching) {
			g_v.catchFrom = cur;
			g_v.catchSince = GetTickCount();
			g_v.flow = kFlowCatching;
			LogD("spectator", "catching up from tick %u to %u", cur, limit);
		}
		LARGE_INTEGER f, a, b;
		QueryPerformanceFrequency(&f);
		QueryPerformanceCounter(&a);
		const unsigned goal = limit - std::min(limit, Buf());
		while (cur < goal) {
			RunMatchTicks(g_origRunTicks, timer, std::min(goal, cur + kCatchUpStep));
			QueryPerformanceCounter(&b);
			if ((b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart > kCatchUpBudget) break;
		}
		if (g_v.covering && goal > g_v.catchFrom) g_progress = static_cast<int>((std::min<unsigned>(goal, cur) - g_v.catchFrom) * 100ULL / (goal - g_v.catchFrom));
		if (cur >= goal) {
			const DWORD ms = GetTickCount() - g_v.catchSince;
			LogI("spectator", "caught up; %u s of game in %.1f s", (cur - g_v.catchFrom) / 1000, ms / 1000.0);
			g_v.flow = kFlowLive;
		}
	}
	else {
		unsigned want = cur + delta * mult;
		if (g_v.flow == kFlowWaiting) {
			if (limit >= cur + Buf() || g_v.ended) g_v.flow = kFlowLive;
			else want = cur;
		}
		if (g_v.flow == kFlowLive) {
			if (want > limit) {
				want = limit;
				if (!g_v.ended) g_v.flow = kFlowWaiting;
			}
		}
		if (want < cur) want = cur;
		RunMatchTicks(g_origRunTicks, timer, want);
	}
	if (g_v.covering) {
		const DWORD now = GetTickCount();
		if (cur > g_v.coverTick) {
			g_v.coverTick = cur;
			g_v.coverMovedAt = now;
		}
		const bool stalled = now - g_v.coverMovedAt > kCoverStallMs || now - g_v.coverSince > kCoverMaxMs;
		if (stalled && g_v.flow != kFlowLive && !g_v.ended) LogW("spectator", "the catch-up stopped advancing; showing the game as it is");
		if (g_v.flow == kFlowLive || g_v.ended || stalled) {
			g_v.covering = false;
			g_covering = false;
			AudioSetCoverMute(false);
			g_progress = -1;
			SetStatus("");
		}
		else if (g_v.flow == kFlowCatching) {
			SetStatus("Catching up with the live game...");
		}
		else {
			g_progress = -1;
			SetStatus("Preparing the live view...");
		}
	}
	g_ctl.atLive = g_v.flow == kFlowLive && mult == 1 && !g_v.ended && !g_v.timeshift && limit <= cur + Gentle() + Buf();
	g_curMs = cur;
	g_totalMs = g_v.ended ? std::max(limit, cur) : LiveTotal(limit, cur);
	const int shift = static_cast<int>(cur - target);
	if (shift) {
		At<int>(timer, kWindowFrom) += shift;
		At<int>(timer, kWindowTo) += shift;
	}
}

}

void SpectatorOnSteamMessage(uint64_t peer, uint8_t type, const std::string &data)
{
	if (type == kSpPov && data.size() > spectatorpov::kBatchBytes) return;
	std::lock_guard<std::mutex> lock(g_mx);
	g_queue.push_back({peer, type, data});
	if (g_queue.size() > 5000) g_queue.pop_front();
}

void SpectatorOnPlayerPov(int number, const std::string &wire)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (g_povQueue.size() < 256) g_povQueue.push_back({number, wire});
}

static bool g_pauseShown = false;

static void SyncPauseVisual()
{
	uint8_t *game = Game();
	const bool want = game && IsDemo() && g_ctl.active && (g_ctl.paused || SpectatorHostPaused());
	void *menu = *reinterpret_cast<void **>(addr::kPausedMenu);
	if (want && !menu) {
		reinterpret_cast<void(__fastcall *)(void *)>(Vt(game)[0x60 / 4])(game);
		g_pauseShown = true;
	}
	else if (!want && g_pauseShown) {
		g_pauseShown = false;
		if (menu && game && !GamePaused(game)) reinterpret_cast<void(__fastcall *)(void *)>(Vt(game)[0x5c / 4])(game);
	}
}

namespace {
// Where the followed player looked at this time of the match: between two cameras close in time it moves from one to the other.
bool FollowedCamera(int player, uint32_t clock, int &x, int &y, int &zoom)
{
	const std::vector<CamSample> &v = g_viewCams[player];
	if (v.empty() || v.front().clock > clock) return false;
	auto it = std::upper_bound(v.begin(), v.end(), clock, [](uint32_t c, const CamSample &s) { return c < s.clock; });
	const CamSample &a = *(it - 1);
	x = a.x;
	y = a.y;
	zoom = static_cast<int>(a.zoom);
	if (it != v.end() && it->clock - a.clock <= 2000 && it->clock > a.clock) {
		const double f = static_cast<double>(clock - a.clock) / (it->clock - a.clock);
		x = a.x + static_cast<int>((it->x - a.x) * f);
		y = a.y + static_cast<int>((it->y - a.y) * f);
		if (a.zoom && it->zoom) zoom = static_cast<int>(std::lround(a.zoom * std::pow(static_cast<double>(it->zoom) / a.zoom, f)));
	}
	return true;
}

std::string PlayerNameAt(uint8_t *game, int player)
{
	return GameStringAt(layout::PlayerAt(reinterpret_cast<const char *>(game), player) + layout::kPlayerName);
}

uint32_t PlayerRgbAt(uint8_t *game, int player)
{
	const unsigned c = *reinterpret_cast<const unsigned *>(layout::PlayerAt(reinterpret_cast<const char *>(game), player) + layout::kPlayerColor);
	const unsigned r = (c >> 10) & 31, g = (c >> 5) & 31, b = c & 31;
	return (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}

// A click on the bar's button: the next player with cameras, then nobody; with the follow paused, it goes on with the same one.
void FollowStep(uint8_t *game)
{
	if (g_follow.player >= 0 && g_follow.paused) {
		g_follow.paused = false;
		g_follow.placed = false;
		return;
	}
	int next = -1;
	for (int i = g_follow.player + 1; i < 16; i++) {
		if (!g_viewCams[i].empty()) {
			next = i;
			break;
		}
	}
	g_follow.player = next;
	g_follow.paused = false;
	g_follow.placed = false;
	g_follow.name = next >= 0 && game ? PlayerNameAt(game, next) : std::string();
	g_follow.rgb = next >= 0 && game ? PlayerRgbAt(game, next) : 0;
	LogI("spectator", next >= 0 ? "following player %d's view" : "no longer following a player's view", next);
}

void FollowTick()
{
	uint8_t *game = Game();
	const bool broadcast = game && IsDemo() && g_ctl.active && g_ctl.broadcast;
	std::lock_guard<std::mutex> lock(g_followMx);
	// A player with the strategic map open (the classic way of playing) is followed from the whole map.
	const bool bigMap = g_follow.hasPov && g_follow.pov.strategicMap;
	g_follow.hasPov = false;
	if (g_sk.reloading && g_sk.wasBroadcast) {
		g_follow.placed = false;
		return;
	}
	if (!broadcast) {
		if (g_follow.player >= 0 || g_followAsk) g_follow = Follow();
		g_followAsk = 0;
		if (!g_watching) {
			for (auto &v : g_viewCams) v.clear();
		}
		return;
	}
	for (int asks = g_followAsk.exchange(0); asks > 0; asks--) FollowStep(game);
	if (g_follow.player < 0 || g_follow.paused || g_sk.reloading) return;
	const uint32_t clock = At<uint32_t>(game, layout::kGameClock);
	int x = 0, y = 0, zoom = 0, cx = 0, cy = 0, cz = 0;
	if (!FollowedCamera(g_follow.player, clock, x, y, zoom) || !GetCamera(cx, cy, &cz)) return;
	const bool wholeMap = g_follow.zoom.WholeMap(bigMap, zoom);
	// The spectator moved the camera: the follow waits until the button is pressed again.
	const bool zoomed = cz && g_follow.lastZoom && std::abs(cz - g_follow.lastZoom) > g_follow.lastZoom / 50 + 1;
	if (g_follow.placed && (zoomed || std::abs(cx - g_follow.lastX) > 48 || std::abs(cy - g_follow.lastY) > 48)) {
		g_follow.paused = true;
		g_follow.zoom = {};
		LogI("spectator", "following player %d's view: paused, the camera was moved", g_follow.player);
		return;
	}
	if (!WorldZoomFollowView(x, y, g_follow.zoom.Camera(bigMap, zoom, cz)) && (std::abs(x - cx) > 2 || std::abs(y - cy) > 2)) SetCamera(x, y);
	GetCamera(g_follow.lastX, g_follow.lastY, &g_follow.lastZoom);
	g_follow.placed = true;
	if (!g_covering && !g_sk.ffActive && static_cast<unsigned>(g_follow.player) < spectatorpov::kPlayers) {
		g_follow.hasPov = g_viewPov[g_follow.player].View(clock, g_follow.pov);
		g_follow.pov.player = g_follow.player;
		g_follow.pov.wholeMap = g_follow.pov.strategicMap || wholeMap;
	}
}
}

bool SpectatorFollowPov(PlayerPovView &out)
{
	std::lock_guard<std::mutex> lock(g_followMx);
	if (!g_follow.hasPov) return false;
	out = g_follow.pov;
	return true;
}

bool SpectatorPovBroadcastActive()
{
	uint64_t host = 0;
	return SteamPovRoom(host) != 0;
}

void SpectatorPublishPov(int player, const PlayerPovFrame &frame)
{
	if (static_cast<unsigned>(player) >= spectatorpov::kPlayers || frame.selection.size() > kPovMaxSelection) return;
	uint64_t host = 0;
	const uint64_t match = SteamPovRoom(host);
	if (!match) return;
	if (host == SteamOwnId()) {
		if (g_h.game && g_h.match == match) g_h.pov[player].Add(frame);
		return;
	}
	std::string wire;
	spectatorpov::Write(wire, match);
	spectatorpov::Write(wire, static_cast<uint8_t>(player));
	spectatorpov::WriteFrame(wire, frame);
	SteamSendPlayerPov(host, match, wire);
}

namespace {
void AcceptPov(const IncomingPov &msg)
{
	size_t pos = 0;
	uint64_t match = 0;
	uint8_t player = 0;
	if (!g_h.game || !spectatorpov::Read(msg.wire, pos, match) || match != g_h.match ||
		!spectatorpov::Read(msg.wire, pos, player) || player >= spectatorpov::kPlayers) return;
	const char *game = reinterpret_cast<const char *>(g_h.game);
	const char *settings = *reinterpret_cast<const char **>(addr::kGameSettings);
	if (!settings || layout::PlayerAt(game, player) == layout::LocalPlayer(game) ||
		Field<void *>(layout::PlayerAt(game, player), layout::kPlayerAi) || Field<int>(layout::SettingsEntry(settings, player), layout::kEntryType) != 0 ||
		RoomNumberOfAddress(*reinterpret_cast<const uint32_t *>(settings + 0xdc8 + 4 * player)) != msg.number) return;
	PlayerPovFrame f;
	const uint32_t now = At<uint32_t>(g_h.game, layout::kGameClock);
	if (spectatorpov::ReadFrame(msg.wire, pos, f) && pos == msg.wire.size() && (f.clock <= now || f.clock - now <= 2000))
		g_h.pov[player].Add(std::move(f));
}
}

void SpectatorNoteCamera(int player, int x, int y, int zoom, uint32_t clock)
{
	if (player < 0 || player >= 16 || !clock) return;
	std::lock_guard<std::mutex> lock(g_camMx);
	const uint32_t now = g_cameraClock;
	if (!g_h.armed || g_h.cams.size() >= kCamsMax || (clock > now && clock - now > 2000)) return;
	CamSample s;
	s.clock = clock;
	s.player = static_cast<uint32_t>(player);
	s.x = x;
	s.y = y;
	s.zoom = zoom > 0 && static_cast<uint32_t>(zoom) <= kMostZoom ? static_cast<uint32_t>(zoom) : 0;
	g_h.cams.push_back(s);
}

void SpectatorGameThreadTick()
{
	static bool inside = false;
	if (inside) return;
	inside = true;
	struct Leave {
		~Leave() { inside = false; }
	} leave;
	std::deque<Msg> msgs;
	std::deque<IncomingPov> pov;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		msgs.swap(g_queue);
		pov.swap(g_povQueue);
	}
	if (Game() && IsDemo() && g_ctl.active) SeekPoll(Game(), (g_v.phase == kViewing && Game() == g_v.game) || (g_sk.reloading && g_sk.wasBroadcast));
	if (!Game() || !IsDemo()) {
		g_ctl.uiHidden = false;
		g_ctl.collapsed = false;
		g_ctl.active = false;
		g_ctl.broadcast = false;
		g_ctl.paused = false;
		g_ctl.atLive = false;
		g_ctl.goLive = false;
		g_ctl.speed = 1;
		g_pauseShown = false;
		if (!g_sk.reloading) {
			g_sk.ffActive = false;
			g_sk.wanted = false;
			SetJumping(false);
			g_seekReq = -1;
		}
	}
	HostDrive(msgs);
	for (const auto &msg : pov) AcceptPov(msg);
	ViewerTick(msgs);
	FollowTick();
	PovFogFollow(Game(), g_ctl.broadcast && !g_sk.reloading ? g_follow.player : -1);
	// The camera goes to the whole map by itself.
	if (PovZoomFollow(Game(), g_follow.hasPov && !WorldZoomCameraOn() ? g_follow.player : -1, g_follow.hasPov && g_follow.pov.wholeMap)) {
		std::lock_guard<std::mutex> lock(g_followMx);
		g_follow.paused = true;
		g_follow.hasPov = false;
	}
	SyncPauseVisual();
}

bool SpectatorControls(SpectatorState &out)
{
	if (!g_ctl.active) return false;
	out.paused = g_ctl.paused;
	out.speed = g_ctl.speed;
	out.broadcast = g_ctl.broadcast;
	out.atLive = g_ctl.atLive;
	out.ended = g_ctl.broadcast && g_v.ended && g_curMs + 500 >= g_v.endTick;
	out.collapsed = g_ctl.collapsed;
	out.uiHidden = g_ctl.uiHidden;
	out.cur = g_curMs;
	out.total = g_totalMs;
	out.target = g_effMs;
	out.busy = g_busy;
	std::lock_guard<std::mutex> lock(g_followMx);
	out.canFollow = out.broadcast;
	out.follow = g_follow.player;
	out.followPaused = g_follow.paused;
	out.followName = g_follow.name;
	out.followRgb = g_follow.rgb;
	return true;
}

void SpectatorBarPos(double &centerX, double &top, int mode)
{
	static double cx = -1, ty = -2;
	if (cx < 0) {
		char text[32] = {};
		GetPrivateProfileStringA("Spectator", "BarX", "0.5", text, sizeof(text), g_ini);
		cx = std::max(0.0, std::min(1.0, atof(text)));
		GetPrivateProfileStringA("Spectator", "BarY", "-1", text, sizeof(text), g_ini);
		ty = atof(text);
	}
	if (mode == 0) {
		centerX = cx;
		top = ty;
		return;
	}
	cx = std::max(0.0, std::min(1.0, centerX));
	// Dragged over the top it stays at the top; only a bar never moved takes the default place (-1).
	ty = std::max(0.0, std::min(1.0, top));
	if (mode == 2) {
		char text[32];
		snprintf(text, sizeof(text), "%.4f", cx);
		WritePrivateProfileStringA("Spectator", "BarX", text, g_ini);
		snprintf(text, sizeof(text), "%.4f", ty);
		WritePrivateProfileStringA("Spectator", "BarY", text, g_ini);
	}
}

void SpectatorSeekFraction(double fraction)
{
	if (!g_ctl.active) return;
	const unsigned total = g_totalMs;
	AskSeek(static_cast<int64_t>(std::max(0.0, std::min(1.0, fraction)) * total));
}

bool AtLiveEdge()
{
	return g_ctl.broadcast && g_v.phase == kViewing && !g_v.ended && !g_v.timeshift && g_v.flow != kFlowCatching &&
		g_v.limit <= g_curMs + Gentle();
}

bool SpeedUp()
{
	if (AtLiveEdge()) {
		UiToast("You are at the live edge: you can only speed up when you are behind");
		return false;
	}
	const int s = g_ctl.speed;
	g_ctl.speed = s >= 8 ? 1 : s * 2;
	g_ctl.paused = false;
	return true;
}

void SpectatorControl(int id)
{
	if (!g_ctl.active) return;
	if (id == 0) {
		g_ctl.paused = !g_ctl.paused;
	}
	else if (id == 1) {
		if (g_ctl.speed >= 8) {
			g_ctl.speed = 1;
			g_ctl.paused = false;
		}
		else {
			SpeedUp();
		}
	}
	else if (id == 2 || id == 3) {
		int64_t base = g_seekReq.load();
		if (base < 0) base = g_effMs;
		AskSeek(id == 2 ? std::max<int64_t>(0, base - 10000) : std::min<int64_t>(base + 10000, std::max<unsigned>(g_totalMs, g_effMs)));
	}
	else if (id == 4 && g_ctl.broadcast) {
		if (g_v.ended && g_curMs + 500 >= g_v.endTick) QuitToMenu();
		else g_ctl.goLive = true;
	}
	else if (id == 5) {
		g_ctl.uiHidden = !g_ctl.uiHidden;
		ApplyGameUi(g_ctl.uiHidden);
	}
	else if (id == 6) {
		g_ctl.collapsed = !g_ctl.collapsed;
	}
	else if (id == 7 && g_ctl.broadcast) {
		g_followAsk++;
	}
	else if (id >= 8 && id <= 11) {
		const int want = 1 << (id - 8);
		if (want > g_ctl.speed && AtLiveEdge()) UiToast("You are at the live edge: you can only speed up when you are behind");
		else g_ctl.speed = want;
	}

}

bool SpectatorHandleKey(unsigned msg, unsigned wp, long)
{
	if (!g_ctl.active || (msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN)) return false;
	if (ControlsModKeyPressed(kModKeySpecPause, wp)) { SpectatorControl(0); return true; }
	if (ControlsModKeyPressed(kModKeySpecFaster, wp)) { if (g_ctl.speed < 8) SpeedUp(); return true; }
	if (ControlsModKeyPressed(kModKeySpecSlower, wp)) { g_ctl.speed = std::max(1, g_ctl.speed / 2); return true; }
	if (ControlsModKeyPressed(kModKeySpecBack, wp)) { SpectatorControl(2); return true; }
	if (ControlsModKeyPressed(kModKeySpecForward, wp)) { SpectatorControl(3); return true; }
	if (g_ctl.broadcast && ControlsModKeyPressed(kModKeySpecLive, wp)) { SpectatorControl(4); return true; }
	if (ControlsModKeyPressed(kModKeySpecUi, wp)) { SpectatorControl(5); return true; }
	if (ControlsModKeyPressed(kModKeySpecBar, wp)) { SpectatorControl(6); return true; }
	if (g_ctl.broadcast && ControlsModKeyPressed(kModKeySpecFollow, wp)) { SpectatorControl(7); return true; }
	return false;
}

bool SpectatorWatching() { return g_watching; }
bool SpectatorJumping() { return g_busy; }
int SpectatorProgress() { return g_progress; }
int SpectatorLagMs()
{
	if (!g_ctl.active || !g_ctl.broadcast || g_v.phase != kViewing || g_v.ended) return -1;
	const unsigned host = g_v.limit, cur = g_curMs;
	return static_cast<int>((host > cur ? host - cur : 0) / HostPace());
}

bool SpectatorHostPaused()
{
	return g_ctl.active && g_ctl.broadcast && g_v.phase == kViewing && !g_v.ended && g_v.hostPaused && g_v.flow == kFlowWaiting;
}

int SpectatorDelaySec()
{
	if (!g_ctl.active || !g_ctl.broadcast || g_v.phase != kViewing) return 0;
	return static_cast<int>(g_v.delayMs / 1000);
}

bool SpectatorWantsWake() { return g_watching && (!g_viewing || g_v.flow == kFlowWaiting); }
bool SpectatorViewing() { return g_viewing; }
bool SpectatorCovering() { return g_covering; }

std::string SpectatorStatusText()
{
	std::lock_guard<std::mutex> lock(g_viewMx);
	return g_status;
}

typedef void(__fastcall *PlaybackTick_t)(void *pump);
PlaybackTick_t g_origPlayback = nullptr;

bool DifferingHashes(const uint32_t *recorded, const uint32_t *now, unsigned &mask)
{
	__try {
		for (int i = 0; i < kBucketHashCount; i++) {
			if (recorded[i] != now[i]) mask |= 1u << i;
		}
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

typedef int(__fastcall *CommandSynced_t)(void *registry, void *edx, void *command);

void DescribeBucket(const uint8_t *bucket, char *out, size_t cap)
{
	out[0] = 0;
	size_t used = 0;
	__try {
		void *registry = *reinterpret_cast<void **>(addr::kCmdRegistry);
		auto synced = reinterpret_cast<CommandSynced_t>((*reinterpret_cast<void ***>(registry))[0x30 / 4]);
		int shown = 0, total = 0;
		for (int queue = 0; queue < 16; queue++) {
			const int *list = reinterpret_cast<const int *>(bucket + 4 + queue * 12);
			const int *head = reinterpret_cast<const int *>(list[0]);
			for (const int *node = reinterpret_cast<const int *>(head[0]); node != head && total < 400; node = reinterpret_cast<const int *>(node[0]), total++) {
				void *command = reinterpret_cast<void *>(node[2]);
				if (shown >= 12) continue;
				const int *definition = reinterpret_cast<const int *>(reinterpret_cast<const int *>(command)[1]);
				const int written = _snprintf_s(out + used, cap - used, _TRUNCATE, "%s[player %d id %u param %d%s]", shown ? " " : "", queue,
					static_cast<unsigned>(definition[2]), reinterpret_cast<const int *>(command)[2], synced(registry, nullptr, command) ? "" : " not synced");
				if (written < 0) break;
				used += static_cast<size_t>(written);
				shown++;
			}
		}
		if (total > shown) _snprintf_s(out + used, cap - used, _TRUNCATE, " ... %d commands in total", total);
		else if (!shown) _snprintf_s(out, cap, _TRUNCATE, "no commands");
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		_snprintf_s(out, cap, _TRUNCATE, "could not read the commands");
	}
}

void __fastcall HookPlaybackTick(void *pump)
{
	uint8_t *game = Game();
	const unsigned before = game ? At<unsigned>(game, kReplayData) : 0;
	g_origPlayback(pump);
	if (!game) return;
	if (game != g_check.game) {
		ReplayCheckSummary();
		g_check = ReplayCheck();
		g_check.game = game;
	}
	const unsigned after = At<unsigned>(game, kReplayData);
	if (after != before + 1) return;
	uint8_t *buckets = At<uint8_t *>(game, kBucketsBegin);
	if (!buckets || before >= BucketCount(game)) return;
	const uint32_t *recorded = reinterpret_cast<const uint32_t *>(buckets + before * kBucketSize + kBucketHashes);
	const uint32_t *now = reinterpret_cast<const uint32_t *>(addr::kSyncHashes);
	unsigned mask = 0;
	if (!DifferingHashes(recorded, now, mask)) return;
	std::string different;
	for (int i = 0; i < kBucketHashCount; i++) {
		if (!(mask & (1u << i))) continue;
		different += (different.empty() ? "" : ", ") + std::string(kHashNames[i]);
		g_check.byHash[i]++;
	}
	if (different.empty()) {
		g_check.matched++;
		return;
	}
	g_check.differed++;
	if ((mask & 1u) && !g_check.positionsReported) {
		g_check.positionsReported = true;
		if (g_check.reported) LogW("spectator", "object positions differ from tick %u (bucket %u)", BucketTickAt(game, before), before);
	}
	if (!g_check.reported) {
		g_check.reported = true;
		LogW("spectator", "the replay no longer matches the game at tick %u (bucket %u, %u buckets matched before): differs in %s", BucketTickAt(game, before), before,
			g_check.matched, different.c_str());
		for (unsigned i = before >= 3 ? before - 3 : 0; i <= before; i++) {
			char text[900];
			DescribeBucket(buckets + i * kBucketSize, text, sizeof(text));
			LogI("spectator", "bucket %u (tick %u): %s", i, BucketTickAt(game, i), text);
		}
	}
}

namespace {
void(__cdecl *g_origQuickLoad)() = nullptr;

// F9 and the button of the bottom bar. The game leaves it out with several humans, but what a spectator watches is a replay to it: their
// last quick save, of another game and often of other mods, took the place of the match.
void __cdecl HookQuickLoad()
{
	if (g_ctl.active && (g_ctl.broadcast || (g_sk.reloading && g_sk.wasBroadcast))) return;
	g_origQuickLoad();
}
}

void InstallSpectator(bool knownExe)
{
	if (!knownExe) return;
	LoadNeededAddVeto([] { return SpectatorWatching() || SpectatorJumping() ? "a spectator" : nullptr; });
	if (!HookFunction(addr::kQuickLoadGame, &HookQuickLoad, &g_origQuickLoad)) LogE("spectator", "the quick load could not be hooked");
	LoadCurtainOnMatchEnd([] {
		if (!g_sk.reloading) g_watchShelf.Clear();
	});
	HookCreate(reinterpret_cast<void *>(addr::kPlaybackRecordedTick), reinterpret_cast<void *>(&HookPlaybackTick), reinterpret_cast<void **>(&g_origPlayback));
	if (g_origPlayback) HookEnable(reinterpret_cast<void *>(addr::kPlaybackRecordedTick));
	GetModuleFileNameA(nullptr, g_ini, MAX_PATH);
	if (char *slash = strrchr(g_ini, '\\')) strcpy_s(slash + 1, MAX_PATH - (slash + 1 - g_ini), "imperivm-mod.ini");
	const bool ok = HookCreate(reinterpret_cast<void *>(addr::kRunTicksUpTo), reinterpret_cast<void *>(&HookRunTicks),
						reinterpret_cast<void **>(&g_origRunTicks)) == MH_OK &&
		HookEnable(reinterpret_cast<void *>(addr::kRunTicksUpTo)) == MH_OK;
	const bool show = HookCreate(reinterpret_cast<void *>(addr::kEndMenuOnShow), reinterpret_cast<void *>(&HookEndMenuShow),
						  reinterpret_cast<void **>(&g_origEndShow)) == MH_OK &&
		HookEnable(reinterpret_cast<void *>(addr::kEndMenuOnShow)) == MH_OK;
	const bool keepEnd = HookCreate(reinterpret_cast<void *>(addr::kReplaySerialize), reinterpret_cast<void *>(&HookReplaySerialize),
							 reinterpret_cast<void **>(&g_origReplaySerialize)) == MH_OK &&
		HookEnable(reinterpret_cast<void *>(addr::kReplaySerialize)) == MH_OK;
	LogAt(ok ? kLogInfo : kLogError, "spectator", "%s (replay menu: %s, the save respects the end: %s)", ok ? "ready" : "NOT available", show ? "yes" : "no",
		keepEnd ? "yes" : "no");
}
