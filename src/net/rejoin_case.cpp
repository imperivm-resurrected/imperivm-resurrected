// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "core/log.h"
#include "core/syncdiag.h"
#include "mods/modoptions.h"
#include "net/nettune.h"
#include "net/steamnet.h"

#include "net/rejoin_internal.h"

// The file of each desync, with what every player's computer did on the turn that split and the one before it. The others' data arrives when it
// arrives, perhaps with the match loaded again already: each piece says of which match it is, and finds its own file.
namespace rejoin_impl {
namespace {
constexpr size_t kCases = 5;
constexpr size_t kPieceBytes = 60 * 1024;
constexpr size_t kReaders = 32;

struct Case {
	uint64_t match = 0;
	std::string head, facts, file;
	// This computer's first.
	std::vector<SyncCasePlayer> players;
};
std::mutex g_mutex;
// The match being played; only its players and those of the ones before are listened to.
uint64_t g_match = 0;
std::deque<Case> g_cases;
std::map<uint64_t, SyncDossierReader> g_readers;

// The oldest files go: only these five are kept.
void Prune()
{
	std::vector<std::string> names;
	WIN32_FIND_DATAA found;
	const std::string dir = DiskPath(kLogDir) + "\\";
	const HANDLE h = FindFirstFileA((dir + "desync-*.txt").c_str(), &found);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names.push_back(found.cFileName);
	} while (FindNextFileA(h, &found));
	FindClose(h);
	// The date goes first in the name.
	std::sort(names.begin(), names.end());
	for (size_t i = 0; i + kCases < names.size(); ++i) DeleteFileA((dir + names[i]).c_str());
}

Case &Open(uint64_t match, int32_t tick)
{
	for (Case &c : g_cases) {
		if (c.match == match) return c;
	}
	if (g_cases.size() >= kCases) g_cases.pop_front();
	Case c;
	c.match = match;
	SYSTEMTIME t;
	GetLocalTime(&t);
	char name[80], line[96];
	sprintf_s(name, "desync-%04u%02u%02u-%02u%02u%02u-%d.txt", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, tick);
	c.file = std::string(kLogDir) + "/" + name;
	sprintf_s(line, "[DESYNC] %04u-%02u-%02u %02u:%02u:%02u, tick %d\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, tick);
	c.head = line;
	c.players.push_back({0, "this computer", {}});
	g_cases.push_back(std::move(c));
	return g_cases.back();
}

void Write(const Case &c)
{
	EnsureLogDir();
	const std::string text = SyncCaseText(c.head + c.facts, c.players);
	const std::string path = DiskPath(c.file);
	FILE *f = _fsopen(path.c_str(), "wb", _SH_DENYWR);
	if (!f) return LogW("match", "desync: could not write %s", c.file.c_str());
	fwrite(text.data(), 1, text.size(), f);
	fclose(f);
	Prune();
}
}

void DesyncCaseMatch(uint64_t match)
{
	std::lock_guard<std::mutex> lock(g_mutex);
	g_match = match;
}

void DesyncCaseMine(uint64_t match, int32_t tick, const std::vector<SyncSnapshot> &snapshots)
{
	// Of the game's thread, like the operations.
	char rules[32];
	sprintf_s(rules, "rules: %x\n", ModRulesActive());
	std::string facts = "network: " + NetTuneDescribe() + "\nsimulation: " + NetSimSignature() + "\n" + rules;
	facts += "\n[TRANSPORT] the game's last lines of its network\n";
	for (const std::string &l : NetTuneRecentLines()) facts += l + "\n";
	SyncDossier mine;
	mine.match = match;
	mine.tick = tick;
	mine.snapshots = snapshots;
	TakeMoves(tick - 1, tick, mine);
	const std::vector<std::string> pieces = SyncDossierEncode(mine, kPieceBytes);
	const std::vector<uint64_t> others = OtherMembers();
	size_t bytes = 0;
	for (const std::string &piece : pieces) {
		bytes += piece.size();
		for (const uint64_t peer : others) SteamRejoinSend(peer, kRjTrace, piece);
	}
	std::lock_guard<std::mutex> lock(g_mutex);
	Case &c = Open(match, tick);
	c.players[0].data = std::move(mine);
	c.facts = facts;
	Write(c);
	LogI("match", "desync: %u operations of ticks %d and %d went to the %u other players (%u bytes); everybody's go to %s", c.players[0].data.opsTotal, tick - 1, tick,
		static_cast<unsigned>(others.size()), static_cast<unsigned>(bytes), c.file.c_str());
}

void DesyncCaseOnPeerMessage(uint64_t peer, const std::string &name, const std::string &data)
{
	const uint64_t match = data.size() <= kPieceBytes ? SyncDossierReader::Match(data) : 0;
	std::lock_guard<std::mutex> lock(g_mutex);
	const bool known = match && (match == g_match || std::any_of(g_cases.begin(), g_cases.end(), [match](const Case &c) { return c.match == match; }));
	if (!known) return LogW("match", "desync: operations from %llu of no match known here; ignored", static_cast<unsigned long long>(peer));
	if (g_readers.size() >= kReaders && !g_readers.count(peer)) g_readers.clear();
	SyncDossier theirs;
	if (!g_readers[peer].Add(data, theirs)) return;
	Case &c = Open(match, theirs.tick);
	const auto at = std::find_if(c.players.begin(), c.players.end(), [peer](const SyncCasePlayer &p) { return p.id == peer; });
	SyncCasePlayer &player = at != c.players.end() ? *at : *c.players.insert(c.players.end(), {peer, name, {}});
	player.data = std::move(theirs);
	Write(c);
	size_t mine = 0, other = 0;
	const SyncDossier &own = c.players[0].data;
	if (!own.opsTotal && own.snapshots.empty()) return;
	int32_t first = 0;
	std::string what;
	if (SyncFirstDifference(own.snapshots, player.data.snapshots, first, what))
		LogE("match", "DESYNC: first difference with %s at tick %d: %s", name.c_str(), first, what.c_str());
	const bool differs = SyncFirstOpDifference(own, player.data, mine, other);
	LogI("match", "desync: %u operations from %s; first one that differs: mine %s, theirs %s (%s)", player.data.opsTotal, name.c_str(),
		!differs ? "-" : mine == kSyncNoOp ? "nothing more" : SyncOpLine(own.ops[mine]).c_str(),
		!differs ? "-" : other == kSyncNoOp ? "nothing more" : SyncOpLine(player.data.ops[other]).c_str(), c.file.c_str());
}
}
