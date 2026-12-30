// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include "net/animavatar.h"
#include "core/gifanim.h"
#include "core/guard.h"
#include "core/json.h"
#include "core/log.h"
#include "core/perfstats.h"
#include "mods/downloads.h"
#include "mods/modpaths.h"
#include "net/steamnet.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

namespace {

// Steam gives the still picture through its library; the moving one, only on its web service, which asks for no key for this.
const char kLookupUrl[] = "https://api.steampowered.com/IPlayerService/GetAnimatedAvatar/v1/?steamid=";
const char kItemsUrl[] = "https://shared.fastly.steamstatic.com/community_assets/images/";
const double kKeepMs = 30 * 60 * 1000;
// After a failure: for that player, and for everybody, so that with no connection there is one try now and then.
const double kRetryMs = 5 * 60 * 1000, kRestMs = 5 * 1000;
// Asked for this recently, it is on screen.
const double kOnShowMs = 500;
// Off the screen for this long, its file leaves the memory; the one on disk stays.
const double kForgetMs = 60 * 1000;
const double kLateMs = 250;
const size_t kMostBytes = 12 * 1024 * 1024, kMostOpenBytes = 48 * 1024 * 1024;
const int kKeepFileDays = 30;

struct Entry {
	double asked = 0, lookedAt = 0, retryAt = 0;
	bool looked = false, broken = false;
	std::string item;
	std::shared_ptr<GifAnim> gif;
	std::shared_ptr<const OnlineAvatar> shown;
	double due = 0;
};

std::mutex g_mx;
std::condition_variable g_fetchWake, g_playWake;
// Never destroyed: the threads go on until the process ends.
std::map<uint64_t, Entry> &g_entries = *new std::map<uint64_t, Entry>;
bool g_started = false;
double g_restUntil = 0;

bool MayAsk(const Entry &e, double now) { return now >= g_restUntil && now >= e.retryAt; }
bool WantsLookup(const Entry &e, double now) { return MayAsk(e, now) && (!e.looked || now - e.lookedAt > kKeepMs); }
bool WantsFile(const Entry &e, double now) { return MayAsk(e, now) && !e.item.empty() && !e.gif && !e.broken; }
bool OnShow(const Entry &e, double now) { return now - e.asked < kOnShowMs; }

std::string CacheDir() { return modpaths::GameDir() + "\\imperivm-resurrected\\_cache\\avatars"; }

// The files not used for a month.
void PruneCache()
{
	FILETIME now;
	GetSystemTimeAsFileTime(&now);
	const uint64_t today = static_cast<uint64_t>(now.dwHighDateTime) << 32 | now.dwLowDateTime, most = kKeepFileDays * 24ull * 3600 * 10000000;
	WIN32_FIND_DATAA fd;
	const HANDLE h = FindFirstFileA((CacheDir() + "\\*.gif*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		const uint64_t used = static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32 | fd.ftLastWriteTime.dwLowDateTime;
		if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && used + most < today) DeleteFileA((CacheDir() + "\\" + fd.cFileName).c_str());
	} while (FindNextFileA(h, &fd));
	FindClose(h);
}

std::string ReadCached(const std::string &path)
{
	std::string out;
	const HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	if (h == INVALID_HANDLE_VALUE) return out;
	const DWORD size = GetFileSize(h, nullptr);
	DWORD got = 0;
	if (size != INVALID_FILE_SIZE && size <= kMostBytes) {
		out.resize(size);
		if (!size || !ReadFile(h, &out[0], size, &got, nullptr) || got != size) out.clear();
	}
	FILETIME now;
	GetSystemTimeAsFileTime(&now);
	SetFileTime(h, nullptr, nullptr, &now);
	CloseHandle(h);
	return out;
}

void WriteCached(const std::string &path, const std::string &bytes)
{
	modpaths::MakeDirs(CacheDir());
	const std::string part = path + ".part";
	FILE *f = nullptr;
	if (fopen_s(&f, part.c_str(), "wb") != 0 || !f) return;
	const bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
	if (fclose(f) != 0 || !ok || !MoveFileExA(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileA(part.c_str());
}

void Rest(uint64_t id, const char *what, const std::string &why)
{
	LogW("avatar", "could not read %s (%s); trying again in a while", what, why.c_str());
	std::lock_guard<std::mutex> lock(g_mx);
	g_restUntil = perf::QpcMs() + kRestMs;
	g_entries[id].retryAt = perf::QpcMs() + kRetryMs;
}

void Lookup(uint64_t id)
{
	Json j;
	const std::string err = DlHttpGetJson(kLookupUrl + std::to_string(id), j);
	const Json *response = err.empty() ? j.Get("response") : nullptr;
	if (!response) return Rest(id, "an animated avatar's name", err.empty() ? "unexpected answer" : err);
	const Json *avatar = response->Get("avatar");
	std::string item = avatar ? avatar->GetString("image_small") : std::string();
	if (!SteamItemGif(item)) item.clear();
	std::lock_guard<std::mutex> lock(g_mx);
	Entry &e = g_entries[id];
	e.looked = true;
	e.lookedAt = perf::QpcMs();
	if (e.item == item) return;
	e.item = item;
	e.gif.reset();
	e.shown.reset();
	e.broken = false;
}

void Load(uint64_t id, const std::string &item)
{
	const std::string path = CacheDir() + "\\" + item.substr(item.rfind('/') + 1);
	auto gif = std::make_shared<GifAnim>();
	if (!gif->Open(ReadCached(path))) {
		std::string bytes;
		const std::string err = DlHttpGet(kItemsUrl + item, &bytes, "");
		if (!err.empty()) return Rest(id, "an animated avatar", err);
		const bool ok = bytes.size() <= kMostBytes && gif->Open(bytes);
		LogI("avatar", "%s: %u KB, %u pictures%s", item.c_str(), static_cast<unsigned>(bytes.size() / 1024), static_cast<unsigned>(gif->Count()), ok ? "" : "; not used");
		if (ok) WriteCached(path, bytes);
		else gif.reset();
	}
	std::lock_guard<std::mutex> lock(g_mx);
	Entry &e = g_entries[id];
	if (e.item != item) return;
	e.broken = !gif;
	e.gif = gif;
	e.due = 0;
	g_playWake.notify_one();
}

void FetchThread()
{
	PruneCache();
	for (;;) {
		uint64_t id = 0;
		std::string item;
		{
			std::unique_lock<std::mutex> lock(g_mx);
			const double now = perf::QpcMs();
			size_t open = 0;
			for (const auto &kv : g_entries) open += kv.second.gif ? kv.second.gif->Bytes() : 0;
			// The names first: they are short, and most players have no moving one.
			for (const auto &kv : g_entries) {
				if (!OnShow(kv.second, now)) continue;
				if (WantsLookup(kv.second, now)) {
					id = kv.first;
					item.clear();
					break;
				}
				if (!id && open < kMostOpenBytes && WantsFile(kv.second, now)) {
					id = kv.first;
					item = kv.second.item;
				}
			}
			if (!id) {
				g_fetchWake.wait(lock);
				continue;
			}
		}
		if (item.empty()) Lookup(id);
		else Load(id, item);
		Sleep(50);
	}
}

// The only one that touches the files once they are open.
void PlayThread()
{
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	for (;;) {
		std::vector<std::pair<uint64_t, std::shared_ptr<GifAnim>>> turn;
		{
			std::unique_lock<std::mutex> lock(g_mx);
			const double now = perf::QpcMs();
			double next = 1e300;
			bool open = false;
			for (auto &kv : g_entries) {
				Entry &e = kv.second;
				if (!e.gif) continue;
				if (now - e.asked > kForgetMs) {
					e.gif.reset();
					e.shown.reset();
					continue;
				}
				open = true;
				if (!OnShow(e, now)) continue;
				if (e.due <= now) turn.push_back({kv.first, e.gif});
				next = std::min(next, e.due);
			}
			if (turn.empty()) {
				if (!open) g_playWake.wait(lock);
				else g_playWake.wait_for(lock, std::chrono::milliseconds(next < 1e300 ? std::max(1, static_cast<int>(next - now)) : static_cast<int>(kForgetMs)));
				continue;
			}
		}
		for (const auto &t : turn) {
			t.second->Next();
			auto a = std::make_shared<OnlineAvatar>();
			a->width = t.second->Width();
			a->height = t.second->Height();
			a->large = true;
			a->bgra = t.second->Picture();
			std::lock_guard<std::mutex> lock(g_mx);
			Entry &e = g_entries[t.first];
			if (e.gif != t.second) continue;
			const double now = perf::QpcMs();
			e.shown = std::move(a);
			e.due = (now - e.due > kLateMs ? now : e.due) + t.second->DelayMs();
		}
	}
}

}

std::shared_ptr<const OnlineAvatar> AnimatedAvatar(uint64_t id)
{
	if (!SteamPersonId(id)) return nullptr;
	const double now = perf::QpcMs();
	std::lock_guard<std::mutex> lock(g_mx);
	Entry &e = g_entries[id];
	const bool back = !OnShow(e, now);
	e.asked = now;
	if (!g_started) {
		g_started = true;
		SafeThread(FetchThread).detach();
		SafeThread(PlayThread).detach();
	}
	if (WantsLookup(e, now) || WantsFile(e, now)) g_fetchWake.notify_one();
	if (back && e.gif) g_playWake.notify_one();
	return e.shown;
}
